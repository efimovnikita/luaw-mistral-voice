#pragma once

#include "core/config.hpp"
#include "core/credentials.hpp"
#include "core/tts_transport.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace httplib {
struct Request;
struct Response;
class Server;
}

namespace luaw {

struct CompanionOptions {
    // Explicit game directory override. If empty, loads saved manual dir or auto-detects via Steam.
    std::filesystem::path game_dir;
    // Path to payload/libluawvoice.windows.template_release.x86_64.dll.
    std::filesystem::path payload_dll;
    // Override %APPDATA% / %LOCALAPPDATA% for tests.
    StorageEnv storage_env;
    // Override API key resolution sources (for isolated tests without touching real Credential Manager).
    ApiKeySources api_key_sources;
    // Override Credential Manager write/delete operations (if empty, calls real Win32 CredWriteW/CredDeleteW).
    std::function<bool(const std::string &)> write_credential;
    std::function<bool()> delete_credential;
    // Override Mistral API endpoint (for mock HTTP server tests).
    MistralEndpoint mistral_endpoint;
    // Optional fixed CSRF token (if empty, a cryptographically random hex token is generated).
    std::string csrf_token;
    // Auto-exit grace period after the last client disconnects.
    std::chrono::milliseconds auto_exit_timeout{7000};
    // Optional override HTML for GET /.
    std::string index_html;
    // Disable Steam registry auto-detection (useful in isolated tests).
    bool disable_auto_detect = false;
    // Optional callback invoked when the server exits.
    std::function<void()> on_exit;
};

class CompanionServer {
public:
    explicit CompanionServer(CompanionOptions options);
    ~CompanionServer();

    CompanionServer(const CompanionServer &) = delete;
    CompanionServer &operator=(const CompanionServer &) = delete;

    // Bind strictly to 127.0.0.1 on an ephemeral port and start listening in background threads.
    bool start();

    // Wait until the server stops (via auto-exit watchdog, /api/shutdown, or stop()).
    void wait_for_exit();

    // Request graceful stop and join background threads.
    void stop();

    bool is_running() const { return running_.load(std::memory_order_relaxed); }
    int port() const { return port_.load(std::memory_order_relaxed); }
    std::string url() const;
    const std::string &csrf_token() const { return csrf_token_; }

private:
    void setup_routes();
    void load_persisted_state();
    void save_persisted_state() const;
    std::filesystem::path state_file_path() const;
    std::filesystem::path current_game_dir(std::string &source_out) const;
    void record_activity();
    bool check_csrf(const std::string &header_value) const;
    bool require_csrf(const httplib::Request &req, httplib::Response &res) const;
    std::string build_status_json() const;
    std::string build_config_json() const;
    bool write_cred_key(const std::string &api_key) const;
    bool delete_cred_key() const;

    CompanionOptions options_;
    std::string csrf_token_;
    std::unique_ptr<httplib::Server> server_;

    mutable std::mutex state_mu_;
    std::filesystem::path manual_game_dir_;
    std::filesystem::path auto_game_dir_;

    std::atomic<int> port_{0};
    std::atomic<bool> running_{false};
    std::atomic<bool> stop_requested_{false};
    std::atomic<int64_t> shutdown_at_ns_{0};
    std::atomic<bool> ever_connected_{false};
    std::atomic<int> active_clients_{0};
    std::atomic<int64_t> last_activity_ns_{0};

    std::mutex exit_mu_;
    std::condition_variable exit_cv_;
    bool exited_ = false;

    std::thread listen_thread_;
    std::thread watchdog_thread_;
};

// Generate a random 128-bit hex token for CSRF/session protection.
std::string generate_csrf_token();

} // namespace luaw
