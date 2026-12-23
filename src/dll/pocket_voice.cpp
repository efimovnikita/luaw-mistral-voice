#include "dll/pocket_voice.hpp"
#include "core/disk_cache.hpp"
#include "core/text_pipeline.hpp"

#include <chrono>

namespace fs = std::filesystem;

namespace luaw {

PocketVoice::PocketVoice(fs::path base_dir, std::shared_ptr<ITtsTransport> transport)
    : base_dir_(base_dir.empty() ? fs::current_path() : std::move(base_dir)),
      transport_(transport ? std::move(transport) : std::make_shared<WinHttpTtsTransport>()) {}

PocketVoice::~PocketVoice() {
    shutdown();
}

void PocketVoice::add_voice(const std::string &name) {
    std::lock_guard<std::mutex> lk(mu_);
    registered_voices_.push_back(name);
}

void PocketVoice::start() {
    auto t0 = std::chrono::steady_clock::now();
    std::lock_guard<std::mutex> lk(mu_);
    if (started_) return;

    cfg_.load_or_create(base_dir_);

    if (cfg_.api_key.empty()) {
        failed_ = true;
        error_ = "MISTRAL_API_KEY is not set (set env var or api_key in mistral_voice.json).";
        log_line(base_dir_, "ERROR: " + error_);
        return;
    }

    if (cfg_.cache_enabled) {
        cache_path_ = base_dir_ / fs::u8path(cfg_.cache_dir);
        std::error_code ec;
        fs::create_directories(cache_path_, ec);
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

    log_line(base_dir_, "Initialized Mistral Voxtral TTS (model=" + cfg_.model +
                        ", cache=" + (cfg_.cache_enabled ? "on" : "off") + ")");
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
    return "Mistral Voxtral TTS (" + cfg_.model + ")";
}

void PocketVoice::say(int64_t id, const std::string &text, const std::string &voice) {
    {
        std::lock_guard<std::mutex> lk(mu_);
        auto job = std::make_shared<Job>();
        job->id = id;
        job->voice = voice;
        job->text = cfg_.clean_pocket_text ? clean_pocket_rewrites(text) : text;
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

void PocketVoice::stop() {
    std::lock_guard<std::mutex> lk(mu_);
    queue_.clear();
    for (auto &[id, job] : jobs_) {
        if (job->status == STATUS_WAITING || job->status == STATUS_MAKING) {
            job->status = STATUS_STOPPED;
        }
    }
    log_line(base_dir_, "[STOP]  cleared pending jobs (workers kept alive)");
}

void PocketVoice::shutdown() {
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (shutdown_flag_) return;
        shutdown_flag_ = true;
        queue_.clear();
        for (auto &[id, job] : jobs_) {
            if (job->status == STATUS_WAITING || job->status == STATUS_MAKING) {
                job->status = STATUS_STOPPED;
            }
        }
    }
    cv_.notify_all();
    for (auto &t : workers_) {
        if (t.joinable()) t.join();
    }
    workers_.clear();
}

void PocketVoice::worker_loop() {
    while (true) {
        std::shared_ptr<Job> job;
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
        }

        auto t0 = std::chrono::steady_clock::now();

        // Resolve Mistral voice_id
        std::string mistral_voice = "en_paul_neutral";
        auto vit = cfg_.voices.find(job->voice);
        if (vit != cfg_.voices.end() && !vit->second.empty()) {
            mistral_voice = vit->second;
        }

        std::vector<uint8_t> pcm;
        bool ok = false;
        bool from_cache = false;
        fs::path cache_file;

        if (cfg_.cache_enabled) {
            std::string key = cfg_.model + "|" + mistral_voice + "|" + job->text;
            cache_file = cache_path_ / (fnv1a_hex(key) + ".pcm");
            if (read_cache_pcm(cache_file, pcm)) {
                ok = true;
                from_cache = true;
            }
        }

        std::string err;
        if (!ok) {
            TtsRequest req{cfg_.api_key, cfg_.model, mistral_voice, job->text};
            for (int attempt = 0; attempt < 2 && !ok; ++attempt) {
                {
                    std::lock_guard<std::mutex> lk(mu_);
                    should_exit = shutdown_flag_;
                }
                if (should_exit) break;
                if (attempt > 0) std::this_thread::sleep_for(std::chrono::milliseconds(500));
                ok = transport_->synthesize(req, pcm, err);
            }
            if (ok && cfg_.cache_enabled && !cache_file.empty()) {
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
            log_line(base_dir_, (from_cache ? "[CACHE] " : "[API]   ") + job->voice + "->" + mistral_voice +
                     " (" + std::to_string(dur_sec).substr(0, 4) + "s in " +
                     std::to_string(elapsed).substr(0, 4) + "s): " + job->text);
        } else {
            log_line(base_dir_, "[FAIL]  " + job->voice + "->" + mistral_voice + ": " + err);
        }
    }
}

} // namespace luaw
