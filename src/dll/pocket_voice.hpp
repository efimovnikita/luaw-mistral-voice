#pragma once

#include "core/config.hpp"
#include "core/credentials.hpp"
#include "core/tts_transport.hpp"
#include "core/voice_router.hpp"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace luaw {

enum VoiceStatus : int64_t {
    STATUS_UNKNOWN = 0,
    STATUS_WAITING = 1,
    STATUS_MAKING  = 2,
    STATUS_MADE    = 3,
    STATUS_STOPPED = 4,
    STATUS_FAILED  = 5,
};

struct Job {
    int64_t id = 0;
    std::string voice;
    std::string mistral_voice;
    std::string text;
    std::optional<double> expressiveness;
    VoiceStatus status = STATUS_WAITING;
    std::vector<uint8_t> pcm;
    double made_sec = 0.0;
    int64_t chunks = 1;
};

struct PocketVoiceOptions {
    StorageEnv storage_env;
    ApiKeySources key_sources;
    std::chrono::milliseconds reload_interval{1500};
};

class PocketVoice {
public:
    explicit PocketVoice(std::filesystem::path base_dir = {},
                         std::shared_ptr<ITtsTransport> transport = nullptr,
                         PocketVoiceOptions options = {});
    ~PocketVoice();

    PocketVoice(const PocketVoice &) = delete;
    PocketVoice &operator=(const PocketVoice &) = delete;

    void add_voice(const std::string &name);
    void start();
    bool ready() const;
    bool failed() const;
    std::string error() const;
    double load_seconds() const;
    std::string runtime_version() const;
    void say(int64_t id, const std::string &text, const std::string &voice);
    int64_t status(int64_t id) const;
    std::pair<double, int64_t> about(int64_t id) const;
    std::vector<uint8_t> take(int64_t id);
    void forget(int64_t id);
    void stop();
    void shutdown();

    const std::filesystem::path &base_dir() const { return base_dir_; }
    const std::filesystem::path &log_dir() const { return storage_paths_.log_dir; }
    const StoragePaths &storage_paths() const { return storage_paths_; }

private:
    void cancel_pending_jobs_locked();
    void update_cache_path_locked();
    void maybe_reload_config_locked();
    void worker_loop();

    mutable std::mutex mu_;
    std::condition_variable cv_;
    bool started_ = false;
    bool ready_ = false;
    bool failed_ = false;
    bool shutdown_flag_ = false;
    double load_seconds_ = 0.0;
    std::string error_;
    std::filesystem::path base_dir_;
    PocketVoiceOptions options_;
    StoragePaths storage_paths_;
    std::filesystem::path cache_path_;
    std::shared_ptr<const MistralConfig> cfg_;
    std::chrono::steady_clock::time_point last_reload_check_{};
    std::filesystem::file_time_type last_config_write_time_{};
    bool has_last_config_write_time_ = false;
    std::shared_ptr<ITtsTransport> transport_;
    VoiceRouter voice_router_;
    std::vector<std::string> registered_voices_;
    std::unordered_map<int64_t, std::shared_ptr<Job>> jobs_;
    std::deque<int64_t> queue_;
    std::vector<std::thread> workers_;
    std::thread prune_thread_;
};

} // namespace luaw
