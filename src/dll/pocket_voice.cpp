#include "dll/pocket_voice.hpp"
#include "core/disk_cache.hpp"
#include "core/text_pipeline.hpp"

#include <chrono>

namespace fs = std::filesystem;

namespace luaw {

PocketVoice::PocketVoice(fs::path base_dir,
                         std::shared_ptr<ITtsTransport> transport,
                         PocketVoiceOptions options)
    : base_dir_(base_dir.empty() ? fs::current_path() : std::move(base_dir)),
      options_(std::move(options)),
      storage_paths_(resolve_storage_paths(base_dir_, options_.storage_env)),
      cfg_(std::make_shared<MistralConfig>()),
      transport_(transport ? std::move(transport) : std::make_shared<WinHttpTtsTransport>()) {}

PocketVoice::~PocketVoice() {
    shutdown();
}

void PocketVoice::add_voice(const std::string &name) {
    fs::path log_dir;
    {
        std::lock_guard<std::mutex> lk(mu_);
        registered_voices_.push_back(name);
        log_dir = storage_paths_.log_dir;
    }
    log_line(log_dir, "[VOICE] add_voice: " + name);
}

void PocketVoice::start() {
    auto t0 = std::chrono::steady_clock::now();
    std::lock_guard<std::mutex> lk(mu_);
    if (started_) return;

    storage_paths_ = resolve_storage_paths(base_dir_, options_.storage_env);

    auto loaded = std::make_shared<MistralConfig>();
    bool ok = loaded->load_or_create_at(storage_paths_.config_path,
                                        storage_paths_.log_dir,
                                        options_.key_sources);
    if (!ok) {
        // Keep defaults with resolved fallback key so startup can still proceed if env/credman has a key.
        loaded->api_key = resolve_api_key("", options_.key_sources);
    }
    cfg_ = loaded;

    std::error_code mtime_ec;
    auto mtime = fs::last_write_time(storage_paths_.config_path, mtime_ec);
    if (!mtime_ec) {
        last_config_write_time_ = mtime;
        has_last_config_write_time_ = true;
    } else {
        has_last_config_write_time_ = false;
    }
    last_reload_check_ = std::chrono::steady_clock::now();

    if (cfg_->api_key.empty()) {
        failed_ = true;
        error_ = "MISTRAL_API_KEY is not set (set api_key in mistral_voice.json, Windows Credential Manager, or env var).";
        log_line(storage_paths_.log_dir, "ERROR: " + error_);
        return;
    }

    update_cache_path_locked();

    if (cfg_->cache_enabled && !cache_path_.empty() && cfg_->cache_max_mb > 0) {
        if (prune_thread_.joinable()) {
            prune_thread_.join();
        }
        const fs::path prune_dir = cache_path_;
        const fs::path prune_log_dir = storage_paths_.log_dir;
        const uint64_t max_bytes = static_cast<uint64_t>(cfg_->cache_max_mb) * 1024ULL * 1024ULL;
        prune_thread_ = std::thread([prune_dir, prune_log_dir, max_bytes]() {
            auto res = prune_cache_lru(prune_dir, max_bytes);
            if (res.files_removed > 0) {
                log_line(prune_log_dir,
                         "[CACHE] LRU prune removed " + std::to_string(res.files_removed) +
                         " file(s) (" + std::to_string(res.bytes_removed) +
                         " bytes), remaining " + std::to_string(res.bytes_remaining) + " bytes");
            }
        });
    }

    shutdown_flag_ = false;
    started_ = true;
    ready_ = true;
    failed_ = false;
    load_seconds_ = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();

    // Launch 3 worker threads for concurrent pilot synthesis
    for (int i = 0; i < 3; ++i) {
        workers_.emplace_back([this]() { worker_loop(); });
    }

    log_line(storage_paths_.log_dir,
             "Initialized Mistral Voxtral TTS (model=" + cfg_->model +
             ", mode=" + (storage_paths_.portable_mode ? "portable" : "appdata") +
             ", voice_mode=" + cfg_->voice_mode +
             ", cache=" + (cfg_->cache_enabled ? "on" : "off") + ")");
}

void PocketVoice::update_cache_path_locked() {
    if (cfg_->cache_enabled) {
        cache_path_ = cfg_->resolve_cache_path(storage_paths_);
        std::error_code dir_ec;
        fs::create_directories(cache_path_, dir_ec);
    } else {
        cache_path_.clear();
    }
}

void PocketVoice::maybe_reload_config_locked() {
    auto now = std::chrono::steady_clock::now();
    if (now - last_reload_check_ < options_.reload_interval) {
        return;
    }
    last_reload_check_ = now;

    std::error_code ec;
    auto mtime = fs::last_write_time(storage_paths_.config_path, ec);
    if (ec) {
        return;
    }
    if (has_last_config_write_time_ && mtime == last_config_write_time_) {
        return;
    }

    last_config_write_time_ = mtime;
    has_last_config_write_time_ = true;

    auto next = std::make_shared<MistralConfig>();
    next->voice_mode = cfg_->voice_mode;
    if (!next->load_from_file(storage_paths_.config_path, storage_paths_.log_dir, options_.key_sources)) {
        // Keep previous valid config on parse/IO error; error already logged.
        return;
    }

    cfg_ = next;
    if (voice_router_.sync_pools(cfg_->voice_pools)) {
        log_line(storage_paths_.log_dir, "[RELOAD] voice_pools changed; reset Callsign Binding table");
    }
    update_cache_path_locked();

    log_line(storage_paths_.log_dir,
             "[RELOAD] Reloaded config (model=" + cfg_->model +
             ", voice_mode=" + cfg_->voice_mode +
             ", cache=" + (cfg_->cache_enabled ? "on" : "off") + ")");
}

bool PocketVoice::ready() const {
    std::lock_guard<std::mutex> lk(mu_);
    return ready_;
}

bool PocketVoice::failed() const {
    std::lock_guard<std::mutex> lk(mu_);
    return failed_;
}

std::string PocketVoice::error() const {
    std::lock_guard<std::mutex> lk(mu_);
    return error_;
}

double PocketVoice::load_seconds() const {
    std::lock_guard<std::mutex> lk(mu_);
    return load_seconds_;
}

std::string PocketVoice::runtime_version() const {
    std::lock_guard<std::mutex> lk(mu_);
    return "Mistral Voxtral TTS (" + cfg_->model + ")";
}

void PocketVoice::say(int64_t id, const std::string &text, const std::string &voice) {
    {
        std::lock_guard<std::mutex> lk(mu_);
        maybe_reload_config_locked();
        auto job = std::make_shared<Job>();
        job->id = id;
        job->voice = voice;
        std::string cleaned = cfg_->clean_pocket_text ? clean_pocket_rewrites(text) : text;
        job->mistral_voice = voice_router_.resolve_voice(voice, cleaned, *cfg_);
        job->text = apply_speech_expressiveness(cleaned, cfg_->speech);
        job->expressiveness = cfg_->speech.expressiveness;
        job->status = STATUS_WAITING;
        jobs_[id] = job;
        queue_.push_back(id);
    }
    cv_.notify_one();
}

int64_t PocketVoice::status(int64_t id) const {
    std::lock_guard<std::mutex> lk(mu_);
    auto it = jobs_.find(id);
    if (it == jobs_.end()) return STATUS_UNKNOWN;
    return static_cast<int64_t>(it->second->status);
}

std::pair<double, int64_t> PocketVoice::about(int64_t id) const {
    std::lock_guard<std::mutex> lk(mu_);
    auto it = jobs_.find(id);
    if (it == jobs_.end()) return {0.0, 0};
    return {it->second->made_sec, it->second->chunks};
}

std::vector<uint8_t> PocketVoice::take(int64_t id) {
    std::lock_guard<std::mutex> lk(mu_);
    auto it = jobs_.find(id);
    if (it == jobs_.end() || it->second->status != STATUS_MADE) return {};
    return std::move(it->second->pcm);
}

void PocketVoice::forget(int64_t id) {
    std::lock_guard<std::mutex> lk(mu_);
    auto it = jobs_.find(id);
    if (it != jobs_.end()) {
        it->second->status = STATUS_STOPPED;
        jobs_.erase(it);
    }
}

void PocketVoice::cancel_pending_jobs_locked() {
    queue_.clear();
    for (auto &[id, job] : jobs_) {
        if (job->status == STATUS_WAITING || job->status == STATUS_MAKING) {
            job->status = STATUS_STOPPED;
        }
    }
}

void PocketVoice::stop() {
    fs::path log_dir;
    {
        std::lock_guard<std::mutex> lk(mu_);
        cancel_pending_jobs_locked();
        log_dir = storage_paths_.log_dir;
    }
    log_line(log_dir, "[STOP]  cleared pending jobs (workers kept alive)");
}

void PocketVoice::shutdown() {
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (shutdown_flag_) return;
        shutdown_flag_ = true;
        cancel_pending_jobs_locked();
    }
    cv_.notify_all();
    for (auto &t : workers_) {
        if (t.joinable()) t.join();
    }
    workers_.clear();
    if (prune_thread_.joinable()) {
        prune_thread_.join();
    }
}

void PocketVoice::worker_loop() {
    while (true) {
        std::shared_ptr<Job> job;
        std::shared_ptr<const MistralConfig> cfg;
        fs::path cache_path;
        fs::path log_dir;
        bool should_exit = false;
        {
            std::unique_lock<std::mutex> lk(mu_);
            cv_.wait(lk, [this]() { return shutdown_flag_ || !queue_.empty(); });
            if (shutdown_flag_) return;
            int64_t id = queue_.front();
            queue_.pop_front();
            auto it = jobs_.find(id);
            if (it == jobs_.end() || it->second->status == STATUS_STOPPED) continue;
            job = it->second;
            job->status = STATUS_MAKING;
            cfg = cfg_;
            cache_path = cache_path_;
            log_dir = storage_paths_.log_dir;
        }

        auto t0 = std::chrono::steady_clock::now();

        // Use Mistral voice_id resolved when the job was queued
        const std::string &mistral_voice = job->mistral_voice;

        std::vector<uint8_t> pcm;
        bool ok = false;
        bool from_cache = false;
        fs::path cache_file;

        if (cfg->cache_enabled && !cache_path.empty()) {
            std::string key = build_cache_key(cfg->model, mistral_voice, job->expressiveness, job->text);
            cache_file = cache_path / (fnv1a_hex(key) + ".pcm");
            if (read_cache_pcm(cache_file, pcm)) {
                touch_cache_file(cache_file);
                ok = true;
                from_cache = true;
            }
        }

        std::string err;
        if (!ok) {
            TtsRequest req{cfg->api_key, cfg->model, mistral_voice, job->text, job->expressiveness};
            for (int attempt = 0; attempt < 2 && !ok; ++attempt) {
                {
                    std::lock_guard<std::mutex> lk(mu_);
                    should_exit = shutdown_flag_;
                }
                if (should_exit) break;
                if (attempt > 0) std::this_thread::sleep_for(std::chrono::milliseconds(500));
                ok = transport_->synthesize(req, pcm, err);
            }
            if (ok && cfg->cache_enabled && !cache_file.empty()) {
                write_cache_pcm(cache_file, pcm);
            }
        }

        double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();

        size_t pcm_bytes = 0;
        {
            std::lock_guard<std::mutex> lk(mu_);
            if (job->status == STATUS_STOPPED) continue;
            job->made_sec = elapsed;
            if (ok && !pcm.empty()) {
                pcm_bytes = pcm.size();
                job->pcm = std::move(pcm);
                job->status = STATUS_MADE;
            } else {
                job->status = STATUS_FAILED;
            }
        }

        if (ok) {
            double dur_sec = static_cast<double>(pcm_bytes) / (24000.0 * 2.0);
            log_line(log_dir, (from_cache ? "[CACHE] " : "[API]   ") + job->voice + "->" + mistral_voice +
                     " (" + std::to_string(dur_sec).substr(0, 4) + "s in " +
                     std::to_string(elapsed).substr(0, 4) + "s): " + job->text);
        } else {
            log_line(log_dir, "[FAIL]  " + job->voice + "->" + mistral_voice + ": " + err);
        }
    }
}

} // namespace luaw
