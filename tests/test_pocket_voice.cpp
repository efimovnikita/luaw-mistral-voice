#include "dll/pocket_voice.hpp"
#include "core/disk_cache.hpp"
#include "core/tts_transport.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace {

int g_failures = 0;

void check(bool cond, const char *expr, int line) {
    if (!cond) {
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
        ++g_failures;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

std::vector<uint8_t> make_test_pcm_24k_16bit_mono(size_t sample_count) {
    std::vector<uint8_t> pcm(sample_count * 2);
    for (size_t i = 0; i < sample_count; ++i) {
        int16_t s = static_cast<int16_t>((static_cast<int>(i % 200) - 100) * 100);
        pcm[i * 2] = static_cast<uint8_t>(s & 0xFF);
        pcm[i * 2 + 1] = static_cast<uint8_t>((s >> 8) & 0xFF);
    }
    return pcm;
}

class StubTtsTransport final : public luaw::ITtsTransport {
public:
    explicit StubTtsTransport(std::vector<uint8_t> pcm) : pcm_(std::move(pcm)) {}

    bool synthesize(const luaw::TtsRequest &req,
                    std::vector<uint8_t> &pcm_out,
                    std::string &err_out) override {
        calls_.fetch_add(1, std::memory_order_relaxed);
        {
            std::lock_guard<std::mutex> lk(mu_);
            last_req_ = req;
        }
        if (should_fail_.load(std::memory_order_relaxed)) {
            err_out = "stub failure";
            return false;
        }
        pcm_out = pcm_;
        return true;
    }

    int call_count() const { return calls_.load(std::memory_order_relaxed); }

    luaw::TtsRequest last_request() const {
        std::lock_guard<std::mutex> lk(mu_);
        return last_req_;
    }

    void set_fail(bool v) { should_fail_.store(v, std::memory_order_relaxed); }

private:
    std::vector<uint8_t> pcm_;
    std::atomic<int> calls_{0};
    std::atomic<bool> should_fail_{false};
    mutable std::mutex mu_;
    luaw::TtsRequest last_req_;
};

struct TempDir {
    fs::path path;
    explicit TempDir(const char *tag) {
        auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = fs::temp_directory_path() / (std::string("luaw_test_") + tag + "_" + std::to_string(stamp));
        fs::create_directories(path);
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

void write_config(const fs::path &dir, const std::string &json_text) {
    std::ofstream out(dir / L"mistral_voice.json");
    out << json_text;
}

bool wait_for_terminal(luaw::PocketVoice &pv, int64_t id, int timeout_ms = 5000) {
    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    while (std::chrono::steady_clock::now() < deadline) {
        int64_t st = pv.status(id);
        if (st == luaw::STATUS_MADE || st == luaw::STATUS_FAILED || st == luaw::STATUS_STOPPED) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}

void test_say_synthesizes_and_caches_pcm() {
    TempDir tmp("say_cache");
    write_config(tmp.path, R"({
  "api_key": "test-key-123",
  "model": "voxtral-mini-tts-2603",
  "cache_enabled": true,
  "cache_dir": "cache",
  "clean_pocket_text": true,
  "voices": {
    "george": "gb_oliver_neutral"
  }
})");

    const std::vector<uint8_t> expected_pcm = make_test_pcm_24k_16bit_mono(2400); // 100ms @ 24kHz 16-bit mono
    auto stub = std::make_shared<StubTtsTransport>(expected_pcm);

    luaw::PocketVoice pv(tmp.path, stub);
    pv.add_voice("george");
    pv.start();

    CHECK(pv.ready());
    CHECK(!pv.failed());
    CHECK(pv.error().empty());

    // First call: cache miss -> calls ITtsTransport, rewrites Pocket TTS phonetic hack, writes cache file
    pv.say(1, "Luft-hansa 804 cleared for takeoff", "george");
    CHECK(wait_for_terminal(pv, 1));
    CHECK(pv.status(1) == luaw::STATUS_MADE);

    auto about1 = pv.about(1);
    CHECK(about1.first >= 0.0);
    CHECK(about1.second == 1);

    std::vector<uint8_t> pcm1 = pv.take(1);
    CHECK(pcm1.size() == expected_pcm.size());
    CHECK(pcm1 == expected_pcm);
    CHECK(stub->call_count() == 1);

    auto req = stub->last_request();
    CHECK(req.api_key == "test-key-123");
    CHECK(req.model == "voxtral-mini-tts-2603");
    CHECK(req.voice_id == "gb_oliver_neutral");
    CHECK(req.text == "Lufthansa 804 cleared for takeoff");

    // Verify .pcm cache file exists in temp cache dir
    size_t pcm_files = 0;
    for (const auto &entry : fs::directory_iterator(tmp.path / L"cache")) {
        if (entry.path().extension() == ".pcm") {
            ++pcm_files;
            CHECK(entry.file_size() == expected_pcm.size());
        }
    }
    CHECK(pcm_files == 1);

    // Second call with identical phrase: cache hit -> MUST NOT call transport again
    pv.say(2, "Luft-hansa 804 cleared for takeoff", "george");
    CHECK(wait_for_terminal(pv, 2));
    CHECK(pv.status(2) == luaw::STATUS_MADE);

    std::vector<uint8_t> pcm2 = pv.take(2);
    CHECK(pcm2 == expected_pcm);
    CHECK(stub->call_count() == 1);

    // Forget removes the job
    pv.forget(1);
    CHECK(pv.status(1) == luaw::STATUS_UNKNOWN);

    // Unknown id returns empty PCM
    CHECK(pv.take(999).empty());
    CHECK(pv.status(999) == luaw::STATUS_UNKNOWN);

    // Stop keeps workers alive
    pv.stop();
    pv.say(3, "Roger", "george");
    CHECK(wait_for_terminal(pv, 3));
    CHECK(pv.status(3) == luaw::STATUS_MADE);
    CHECK(pv.take(3) == expected_pcm);

    pv.shutdown();
}

void test_extract_wav_pcm_parses_standard_header() {
    const std::vector<uint8_t> samples = make_test_pcm_24k_16bit_mono(128);
    const uint32_t data_sz = static_cast<uint32_t>(samples.size());
    const uint32_t riff_sz = 36 + data_sz;
    const uint32_t fmt_sz = 16;
    const uint16_t audio_fmt = 1; // PCM
    const uint16_t channels = 1;  // mono
    const uint32_t sample_rate = 24000;
    const uint32_t byte_rate = sample_rate * channels * 2;
    const uint16_t block_align = channels * 2;
    const uint16_t bits_per_sample = 16;

    std::vector<uint8_t> wav;
    auto append = [&](const void *p, size_t n) {
        const auto *b = static_cast<const uint8_t *>(p);
        wav.insert(wav.end(), b, b + n);
    };
    append("RIFF", 4);
    append(&riff_sz, 4);
    append("WAVE", 4);
    append("fmt ", 4);
    append(&fmt_sz, 4);
    append(&audio_fmt, 2);
    append(&channels, 2);
    append(&sample_rate, 4);
    append(&byte_rate, 4);
    append(&block_align, 2);
    append(&bits_per_sample, 2);
    append("data", 4);
    append(&data_sz, 4);
    append(samples.data(), samples.size());

    std::vector<uint8_t> pcm_out;
    CHECK(luaw::extract_wav_pcm(wav, pcm_out));
    CHECK(pcm_out == samples);
}

void test_cache_key_is_deterministic_128bit_hex() {
    std::string h1 = luaw::fnv1a_hex("model|voice|hello");
    std::string h2 = luaw::fnv1a_hex("model|voice|hello");
    std::string h3 = luaw::fnv1a_hex("model|voice|world");
    CHECK(h1.size() == 32);
    CHECK(h1 == h2);
    CHECK(h1 != h3);
}

} // namespace

int main() {
    test_cache_key_is_deterministic_128bit_hex();
    test_extract_wav_pcm_parses_standard_header();
    test_say_synthesizes_and_caches_pcm();

    if (g_failures == 0) {
        std::cout << "All PocketVoice tests passed.\n";
        return 0;
    }
    std::cerr << g_failures << " assertion(s) failed.\n";
    return 1;
}
