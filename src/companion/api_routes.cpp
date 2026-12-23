#include "companion/api_routes.hpp"

#include "core/credentials.hpp"
#include "core/dll_inspector.hpp"
#include "core/steam_locator.hpp"

#include <httplib.h>
#include <nlohmann/json.hpp>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <random>

namespace luaw {

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace {

int64_t steady_now_ns() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

std::string inject_csrf_meta(const std::string &html, const std::string &token) {
    const std::string meta = "<meta name=\"csrf-token\" content=\"" + token + "\">";
    const std::string placeholder = "<!--CSRF_TOKEN_META-->";
    auto pos = html.find(placeholder);
    if (pos != std::string::npos) {
        std::string out = html;
        out.replace(pos, placeholder.size(), meta);
        return out;
    }
    auto head_pos = html.find("</head>");
    if (head_pos != std::string::npos) {
        std::string out = html;
        out.insert(head_pos, "    " + meta + "\n");
        return out;
    }
    return meta + "\n" + html;
}

struct CacheStats {
    size_t files = 0;
    uint64_t bytes = 0;
};

CacheStats compute_cache_stats(const fs::path &cache_dir) {
    CacheStats stats;
    std::error_code ec;
    if (cache_dir.empty() || !fs::exists(cache_dir, ec) || !fs::is_directory(cache_dir, ec)) {
        return stats;
    }
    for (const auto &entry : fs::directory_iterator(cache_dir, ec)) {
        if (ec) break;
        if (!entry.is_regular_file(ec)) continue;
        if (entry.path().extension() == ".pcm") {
            ++stats.files;
            auto sz = entry.file_size(ec);
            if (!ec) {
                stats.bytes += static_cast<uint64_t>(sz);
            }
        }
    }
    return stats;
}

json inspection_to_json(const DllInspectionResult &ins) {
    return json{
        {"dll_status", ins.status_code},
        {"dll_status_label", ins.status_label},
        {"installed_version", ins.installed_version},
        {"installed_product_name", ins.installed_product_name},
        {"installed_sha256", ins.installed_sha256},
        {"payload_version", ins.payload_version},
        {"payload_sha256", ins.payload_sha256},
        {"payload_available", ins.payload_available},
        {"backup_exists", ins.backup_exists},
    };
}

} // namespace

std::string generate_csrf_token() {
    std::array<unsigned char, 16> bytes{};
    if (BCryptGenRandom(nullptr, bytes.data(), static_cast<ULONG>(bytes.size()),
                        BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) {
        std::random_device rd;
        for (auto &b : bytes) {
            b = static_cast<unsigned char>(rd() & 0xFF);
        }
    }
    static constexpr char kHex[] = "0123456789abcdef";
    std::string hex;
    hex.reserve(bytes.size() * 2);
    for (unsigned char b : bytes) {
        hex.push_back(kHex[(b >> 4) & 0x0F]);
        hex.push_back(kHex[b & 0x0F]);
    }
    return hex;
}

CompanionServer::CompanionServer(CompanionOptions options)
    : options_(std::move(options)),
      csrf_token_(options_.csrf_token.empty() ? generate_csrf_token() : options_.csrf_token),
      server_(std::make_unique<httplib::Server>()) {
    if (!options_.game_dir.empty()) {
        manual_game_dir_ = options_.game_dir;
    } else {
        load_persisted_state();
        if (!options_.disable_auto_detect) {
            if (auto detected = auto_detect_luaw_game_dir()) {
                auto_game_dir_ = *detected;
            }
        }
    }
    last_activity_ns_.store(steady_now_ns(), std::memory_order_relaxed);
    setup_routes();
}

CompanionServer::~CompanionServer() {
    stop();
}

std::string CompanionServer::url() const {
    return "http://127.0.0.1:" + std::to_string(port_.load(std::memory_order_relaxed)) + "/";
}

fs::path CompanionServer::state_file_path() const {
    auto paths = resolve_storage_paths({}, options_.storage_env);
    return paths.data_dir / L"companion_state.json";
}

void CompanionServer::load_persisted_state() {
    const fs::path sf = state_file_path();
    std::error_code ec;
    if (!fs::exists(sf, ec)) return;
    std::ifstream in(sf, std::ios::binary);
    if (!in) return;
    try {
        json j = json::parse(in);
        if (j.contains("game_dir") && j["game_dir"].is_string()) {
            const std::string gd = j["game_dir"].get<std::string>();
            if (!gd.empty()) {
                manual_game_dir_ = fs::u8path(gd);
            }
        }
    } catch (...) {
        // Ignore malformed state file.
    }
}

void CompanionServer::save_persisted_state() const {
    fs::path dir_to_save;
    {
        std::lock_guard<std::mutex> lk(state_mu_);
        dir_to_save = manual_game_dir_;
    }
    const fs::path sf = state_file_path();
    std::error_code ec;
    fs::create_directories(sf.parent_path(), ec);
    json j = json{
        {"game_dir", dir_to_save.u8string()},
    };
    std::ofstream out(sf, std::ios::binary | std::ios::trunc);
    if (out) {
        out << j.dump(2);
    }
}

fs::path CompanionServer::current_game_dir(std::string &source_out) const {
    std::lock_guard<std::mutex> lk(state_mu_);
    if (!manual_game_dir_.empty()) {
        source_out = "manual";
        return manual_game_dir_;
    }
    if (!auto_game_dir_.empty()) {
        source_out = "auto";
        return auto_game_dir_;
    }
    source_out = "none";
    return {};
}

void CompanionServer::record_activity() {
    last_activity_ns_.store(steady_now_ns(), std::memory_order_relaxed);
}

bool CompanionServer::check_csrf(const std::string &header_value) const {
    if (header_value.size() != csrf_token_.size()) return false;
    unsigned char diff = 0;
    for (size_t i = 0; i < csrf_token_.size(); ++i) {
        diff |= static_cast<unsigned char>(header_value[i] ^ csrf_token_[i]);
    }
    return diff == 0;
}

std::string CompanionServer::build_status_json() const {
    std::string source;
    const fs::path gd = current_game_dir(source);
    const DllInspectionResult ins = inspect_dll_status(gd, options_.payload_dll);

    const StoragePaths paths = resolve_storage_paths(gd, options_.storage_env);
    MistralConfig cfg;
    cfg.load_from_file(paths.config_path, paths.log_dir);
    const fs::path cache_dir = cfg.resolve_cache_path(paths);
    const CacheStats cstats = compute_cache_stats(cache_dir);

    json out = inspection_to_json(ins);
    out["game_dir"] = gd.u8string();
    out["game_dir_source"] = source;
    out["portable_mode"] = paths.portable_mode;
    out["config_path"] = paths.config_path.u8string();
    out["api_key_present"] = !cfg.api_key.empty();
    out["cache_dir"] = cache_dir.u8string();
    out["cache_files"] = cstats.files;
    out["cache_bytes"] = cstats.bytes;
    out["cache_max_mb"] = cfg.cache_max_mb;
    return out.dump();
}

void CompanionServer::setup_routes() {
    server_->Get("/", [this](const httplib::Request &, httplib::Response &res) {
        record_activity();
        const std::string html = inject_csrf_meta(
            options_.index_html.empty() ? "<!doctype html><html><head></head><body>LUAW Mistral Voice</body></html>"
                                        : options_.index_html,
            csrf_token_);
        res.set_content(html, "text/html; charset=utf-8");
    });

    server_->Get("/api/status", [this](const httplib::Request &, httplib::Response &res) {
        record_activity();
        res.set_header("Cache-Control", "no-store");
        res.set_content(build_status_json(), "application/json; charset=utf-8");
    });

    server_->Post("/api/game-dir", [this](const httplib::Request &req, httplib::Response &res) {
        record_activity();
        if (!check_csrf(req.get_header_value("X-CSRF-Token"))) {
            res.status = 403;
            res.set_content(json{{"ok", false}, {"error", "Invalid or missing CSRF token."}}.dump(),
                            "application/json; charset=utf-8");
            return;
        }
        try {
            json body = json::parse(req.body);
            if (!body.contains("game_dir") || !body["game_dir"].is_string()) {
                res.status = 400;
                res.set_content(json{{"ok", false}, {"error", "Missing 'game_dir' string."}}.dump(),
                                "application/json; charset=utf-8");
                return;
            }
            const std::string raw_dir = body["game_dir"].get<std::string>();
            const fs::path candidate = fs::u8path(raw_dir).lexically_normal();
            std::error_code ec;
            if (raw_dir.empty() || !fs::exists(candidate, ec) || !fs::is_directory(candidate, ec)) {
                res.status = 400;
                res.set_content(json{{"ok", false}, {"error", "Directory does not exist."}}.dump(),
                                "application/json; charset=utf-8");
                return;
            }
            {
                std::lock_guard<std::mutex> lk(state_mu_);
                manual_game_dir_ = candidate;
            }
            save_persisted_state();
            json out = json::parse(build_status_json());
            out["ok"] = true;
            res.set_content(out.dump(), "application/json; charset=utf-8");
        } catch (const std::exception &e) {
            res.status = 400;
            res.set_content(json{{"ok", false}, {"error", e.what()}}.dump(),
                            "application/json; charset=utf-8");
        }
    });

    server_->Post("/api/install", [this](const httplib::Request &req, httplib::Response &res) {
        record_activity();
        if (!check_csrf(req.get_header_value("X-CSRF-Token"))) {
            res.status = 403;
            res.set_content(json{{"ok", false}, {"error", "Invalid or missing CSRF token."}}.dump(),
                            "application/json; charset=utf-8");
            return;
        }
        std::string source;
        const fs::path gd = current_game_dir(source);
        const DllActionResult act = install_or_reapply_dll(gd, options_.payload_dll);
        json out = inspection_to_json(act.inspection);
        out["ok"] = act.ok;
        out["backup_updated"] = act.backup_updated;
        out["message"] = act.message;
        out["game_dir"] = gd.u8string();
        out["game_dir_source"] = source;
        res.status = act.ok ? 200 : 400;
        res.set_content(out.dump(), "application/json; charset=utf-8");
    });

    server_->Post("/api/restore", [this](const httplib::Request &req, httplib::Response &res) {
        record_activity();
        if (!check_csrf(req.get_header_value("X-CSRF-Token"))) {
            res.status = 403;
            res.set_content(json{{"ok", false}, {"error", "Invalid or missing CSRF token."}}.dump(),
                            "application/json; charset=utf-8");
            return;
        }
        std::string source;
        const fs::path gd = current_game_dir(source);
        const DllActionResult act = restore_original_dll(gd, options_.payload_dll);
        json out = inspection_to_json(act.inspection);
        out["ok"] = act.ok;
        out["message"] = act.message;
        out["game_dir"] = gd.u8string();
        out["game_dir_source"] = source;
        res.status = act.ok ? 200 : 400;
        res.set_content(out.dump(), "application/json; charset=utf-8");
    });

    server_->Get("/api/events", [this](const httplib::Request &, httplib::Response &res) {
        res.set_header("Cache-Control", "no-store");
        res.set_header("Connection", "keep-alive");

        struct ClientCounter {
            std::atomic<int> &active;
            explicit ClientCounter(std::atomic<int> &a) : active(a) {
                active.fetch_add(1, std::memory_order_relaxed);
            }
            ~ClientCounter() {
                active.fetch_sub(1, std::memory_order_relaxed);
            }
        };

        auto counter = std::make_shared<ClientCounter>(active_clients_);
        ever_connected_.store(true, std::memory_order_relaxed);
        record_activity();

        res.set_chunked_content_provider(
            "text/event-stream; charset=utf-8",
            [this, counter](size_t offset, httplib::DataSink &sink) {
                if (stop_requested_.load(std::memory_order_relaxed)) {
                    return false;
                }
                if (offset == 0) {
                    const std::string init = "event: connected\ndata: ok\n\n";
                    if (!sink.write(init.data(), init.size())) {
                        return false;
                    }
                    record_activity();
                    return true;
                }
                // Sleep briefly in small slices so shutdown is responsive.
                for (int i = 0; i < 10; ++i) {
                    if (stop_requested_.load(std::memory_order_relaxed)) {
                        return false;
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
                }
                const std::string ping = ": ping\n\n";
                if (!sink.write(ping.data(), ping.size())) {
                    return false;
                }
                record_activity();
                return true;
            },
            [this, counter](bool) {
                record_activity();
            });
    });

    server_->Post("/api/heartbeat", [this](const httplib::Request &req, httplib::Response &res) {
        if (!check_csrf(req.get_header_value("X-CSRF-Token"))) {
            res.status = 403;
            res.set_content(json{{"ok", false}, {"error", "Invalid or missing CSRF token."}}.dump(),
                            "application/json; charset=utf-8");
            return;
        }
        ever_connected_.store(true, std::memory_order_relaxed);
        record_activity();
        res.set_content(json{{"ok", true}}.dump(), "application/json; charset=utf-8");
    });

    server_->Post("/api/shutdown", [this](const httplib::Request &req, httplib::Response &res) {
        if (!check_csrf(req.get_header_value("X-CSRF-Token"))) {
            res.status = 403;
            res.set_content(json{{"ok", false}, {"error", "Invalid or missing CSRF token."}}.dump(),
                            "application/json; charset=utf-8");
            return;
        }
        res.set_content(json{{"ok", true}}.dump(), "application/json; charset=utf-8");
        stop_requested_.store(true, std::memory_order_relaxed);
        std::thread([this]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(40));
            server_->stop();
        }).detach();
    });
}

bool CompanionServer::start() {
    if (running_.load(std::memory_order_relaxed)) return true;

    int bound_port = server_->bind_to_any_port("127.0.0.1");
    if (bound_port <= 0) {
        return false;
    }

    port_.store(bound_port, std::memory_order_relaxed);
    stop_requested_.store(false, std::memory_order_relaxed);
    running_.store(true, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lk(exit_mu_);
        exited_ = false;
    }

    listen_thread_ = std::thread([this]() {
        server_->listen_after_bind();
        running_.store(false, std::memory_order_relaxed);
        stop_requested_.store(true, std::memory_order_relaxed);
        if (options_.on_exit) {
            options_.on_exit();
        }
        {
            std::lock_guard<std::mutex> lk(exit_mu_);
            exited_ = true;
        }
        exit_cv_.notify_all();
    });

    if (options_.auto_exit_timeout.count() > 0) {
        watchdog_thread_ = std::thread([this]() {
            const int64_t timeout_ns =
                std::chrono::duration_cast<std::chrono::nanoseconds>(options_.auto_exit_timeout)
                    .count();
            while (!stop_requested_.load(std::memory_order_relaxed) &&
                   running_.load(std::memory_order_relaxed)) {
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
                if (ever_connected_.load(std::memory_order_relaxed) &&
                    active_clients_.load(std::memory_order_relaxed) == 0) {
                    const int64_t elapsed =
                        steady_now_ns() - last_activity_ns_.load(std::memory_order_relaxed);
                    if (elapsed >= timeout_ns) {
                        stop_requested_.store(true, std::memory_order_relaxed);
                        server_->stop();
                        break;
                    }
                }
            }
        });
    }

    return true;
}

void CompanionServer::wait_for_exit() {
    std::unique_lock<std::mutex> lk(exit_mu_);
    exit_cv_.wait(lk, [this]() { return exited_; });
    if (listen_thread_.joinable()) listen_thread_.join();
    if (watchdog_thread_.joinable()) watchdog_thread_.join();
}

void CompanionServer::stop() {
    stop_requested_.store(true, std::memory_order_relaxed);
    if (server_) {
        server_->stop();
    }
    if (listen_thread_.joinable()) {
        listen_thread_.join();
    }
    if (watchdog_thread_.joinable()) {
        watchdog_thread_.join();
    }
    running_.store(false, std::memory_order_relaxed);
}

} // namespace luaw
