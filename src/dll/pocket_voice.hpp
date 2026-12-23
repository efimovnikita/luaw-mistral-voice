#pragma once

#include "core/config.hpp"
#include "core/tts_transport.hpp"

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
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
    std::string text;
    VoiceStatus status = STATUS_WAITING;
    std::vector<uint8_t> pcm;
    double made_sec = 0.0;
    int64_t chunks = 1;
};

class PocketVoice {
public:
    explicit PocketVoice(std::filesystem::path base_dir = {},
                         std::shared_ptr<ITtsTransport> transport = nullptr);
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

private:
    void cancel_pending_jobs_locked();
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
    std::filesystem::path cache_path_;
    MistralConfig cfg_;
    std::shared_ptr<ITtsTransport> transport_;
    std::vector<std::string> registered_voices_;
    std::unordered_map<int64_t, std::shared_ptr<Job>> jobs_;
    std::deque<int64_t> queue_;
    std::vector<std::thread> workers_;
};

} // namespace luaw
