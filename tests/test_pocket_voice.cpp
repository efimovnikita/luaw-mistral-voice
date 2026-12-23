#include "core/config.hpp"
#include "core/credentials.hpp"
#include "core/disk_cache.hpp"
#include "core/text_pipeline.hpp"
#include "core/tts_transport.hpp"
#include "core/voice_router.hpp"
#include "dll/pocket_voice.hpp"

#include <nlohmann/json.hpp>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <mutex>
#include <set>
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

void write_text_file(const fs::path &file_path, const std::string &content) {
    fs::create_directories(file_path.parent_path());
    std::ofstream out(file_path, std::ios::binary | std::ios::trunc);
    out << content;
}

void write_config(const fs::path &dir, const std::string &json_text) {
    write_text_file(dir / L"mistral_voice.json", json_text);
}

std::string read_text_file(const fs::path &file_path) {
    std::ifstream in(file_path);
    if (!in) return "";
    return std::string((std::istreambuf_iterator<char>(in)),
                       std::istreambuf_iterator<char>());
}

luaw::PocketVoiceOptions make_isolated_options(const TempDir &tmp,
                                               std::chrono::milliseconds reload_interval = std::chrono::milliseconds(1500)) {
    luaw::PocketVoiceOptions opts;
    opts.storage_env.appdata_dir = tmp.path / L"appdata";
    opts.storage_env.localappdata_dir = tmp.path / L"localappdata";
    opts.key_sources.read_credential = []() { return std::string{}; };
    opts.key_sources.read_process_env = []() { return std::string{}; };
    opts.key_sources.read_hkcu_env = []() { return std::string{}; };
    opts.reload_interval = reload_interval;
    return opts;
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
    const fs::path dll_dir = tmp.path / L"game";
    write_config(dll_dir, R"({
  "api_key": "test-key-123",
  "model": "voxtral-mini-tts-2603",
  "voice_mode": "slots",
  "cache_enabled": true,
  "cache_dir": "cache",
  "clean_pocket_text": true,
  "voices": {
    "george": "gb_oliver_neutral"
  }
})");

    const std::vector<uint8_t> expected_pcm = make_test_pcm_24k_16bit_mono(2400); // 100ms @ 24kHz 16-bit mono
    auto stub = std::make_shared<StubTtsTransport>(expected_pcm);

    luaw::PocketVoice pv(dll_dir, stub, make_isolated_options(tmp));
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

    // Verify .pcm cache file exists in relative cache dir next to portable config
    size_t pcm_files = 0;
    for (const auto &entry : fs::directory_iterator(dll_dir / L"cache")) {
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

void test_config_v2_defaults_and_v1_compat() {
    TempDir tmp("cfg_v1");

    // Defaults must use voxtral-mini-tts-3-1 and schema v2
    luaw::MistralConfig def;
    CHECK(def.schema_version == 2);
    CHECK(def.model == "voxtral-mini-tts-3-1");
    CHECK(def.voice_mode == "callsign_pool");
    CHECK(def.cache_enabled);
    CHECK(def.cache_max_mb == 100);
    CHECK(def.cache_dir.empty());
    CHECK(def.clean_pocket_text);
    CHECK(!def.speech.expressiveness.has_value());
    CHECK(def.speech.pace == "normal");
    CHECK(!def.speech.insert_pauses);
    CHECK(!def.speech.emergency_heuristics);
    CHECK(!def.voice_pools.male.empty());
    CHECK(!def.voice_pools.female.empty());

    // Loading a v1 config without new fields must succeed with safe v2 defaults
    const fs::path v1_path = tmp.path / L"mistral_voice.json";
    write_text_file(v1_path, R"({
  "api_key": "v1-key",
  "cache_enabled": false,
  "cache_dir": "mistral_voice_cache",
  "voices": {
    "george": "custom_george"
  }
})");

    luaw::ApiKeySources empty_sources;
    empty_sources.read_credential = []() { return std::string{}; };
    empty_sources.read_process_env = []() { return std::string{}; };
    empty_sources.read_hkcu_env = []() { return std::string{}; };

    luaw::MistralConfig cfg;
    CHECK(cfg.load_from_file(v1_path, tmp.path, empty_sources));
    CHECK(cfg.api_key == "v1-key");
    CHECK(cfg.model == "voxtral-mini-tts-3-1");
    CHECK(cfg.voice_mode == "callsign_pool");
    CHECK(!cfg.cache_enabled);
    CHECK(cfg.cache_max_mb == 100);
    CHECK(cfg.cache_dir == "mistral_voice_cache");
    CHECK(cfg.voices["george"] == "custom_george");
    CHECK(cfg.voices["jane"] == "gb_jane_neutral");
    CHECK(!cfg.speech.expressiveness.has_value());
    CHECK(cfg.speech.pace == "normal");
    CHECK(!cfg.speech.insert_pauses);
    CHECK(!cfg.speech.emergency_heuristics);
    CHECK(cfg.voice_pools.male.size() == 4);
    CHECK(cfg.voice_pools.female.size() == 2);
}

void test_storage_paths_appdata_and_portable_mode() {
    TempDir tmp("storage");
    const fs::path dll_dir = tmp.path / L"steam_game";
    const fs::path appdata = tmp.path / L"appdata";
    const fs::path localappdata = tmp.path / L"localappdata";
    fs::create_directories(dll_dir);

    luaw::StorageEnv env{appdata, localappdata};

    // No mistral_voice.json next to DLL -> AppData / LocalAppData mode
    auto p1 = luaw::resolve_storage_paths(dll_dir, env);
    CHECK(!p1.portable_mode);
    CHECK(p1.config_path == appdata / L"luaw-mistral-voice" / L"mistral_voice.json");
    CHECK(p1.log_dir == localappdata / L"luaw-mistral-voice");
    CHECK(p1.default_cache_dir == localappdata / L"luaw-mistral-voice" / L"cache");

    // Placing mistral_voice.json next to DLL activates Portable Mode override
    write_config(dll_dir, "{}");
    auto p2 = luaw::resolve_storage_paths(dll_dir, env);
    CHECK(p2.portable_mode);
    CHECK(p2.config_path == dll_dir / L"mistral_voice.json");
    CHECK(p2.log_dir == localappdata / L"luaw-mistral-voice");
    CHECK(p2.default_cache_dir == localappdata / L"luaw-mistral-voice" / L"cache");

    // Cache dir resolution: empty -> default_cache_dir, relative -> relative to config_dir
    luaw::MistralConfig cfg;
    CHECK(cfg.resolve_cache_path(p1) == p1.default_cache_dir);
    cfg.cache_dir = "custom_cache";
    CHECK(cfg.resolve_cache_path(p2) == dll_dir / L"custom_cache");
}

void test_api_key_priority() {
    luaw::ApiKeySources s;
    s.read_credential = []() { return std::string("cred-key"); };
    s.read_process_env = []() { return std::string("proc-key"); };
    s.read_hkcu_env = []() { return std::string("hkcu-key"); };

    // 1. JSON wins if non-empty
    CHECK(luaw::resolve_api_key("json-key", s) == "json-key");

    // 2. Credential Manager wins when JSON is empty
    CHECK(luaw::resolve_api_key("", s) == "cred-key");
    CHECK(luaw::resolve_api_key("   ", s) == "cred-key");

    // 3. Process env wins when JSON and Credential Manager are empty
    s.read_credential = []() { return std::string(""); };
    CHECK(luaw::resolve_api_key("", s) == "proc-key");

    // 4. HKCU\Environment wins when everything else is empty
    s.read_process_env = []() { return std::string(""); };
    CHECK(luaw::resolve_api_key("", s) == "hkcu-key");

    // 5. Empty when all sources are empty
    s.read_hkcu_env = []() { return std::string(""); };
    CHECK(luaw::resolve_api_key("", s).empty());
}

void test_hot_reload_and_broken_json_and_add_voice_log() {
    TempDir tmp("hotreload");
    const fs::path dll_dir = tmp.path / L"game";
    fs::create_directories(dll_dir);

    auto opts = make_isolated_options(tmp, std::chrono::milliseconds(1500));
    const fs::path cfg_path = opts.storage_env.appdata_dir / L"luaw-mistral-voice" / L"mistral_voice.json";
    const fs::path log_path = opts.storage_env.localappdata_dir / L"luaw-mistral-voice" / L"mistral_voice.log";

    write_text_file(cfg_path, R"({
  "schema_version": 2,
  "api_key": "reload-key",
  "model": "voxtral-mini-tts-3-1",
  "cache_enabled": false,
  "voices": {
    "george": "voice_v1"
  }
})");

    auto stub = std::make_shared<StubTtsTransport>(make_test_pcm_24k_16bit_mono(240));
    luaw::PocketVoice pv(dll_dir, stub, opts);
    pv.add_voice("george");
    pv.add_voice("eve");
    pv.start();

    CHECK(pv.ready());
    CHECK(!pv.storage_paths().portable_mode);
    CHECK(pv.runtime_version().find("voxtral-mini-tts-3-1") != std::string::npos);

    // Verify add_voice() calls were logged to %LOCALAPPDATA%\luaw-mistral-voice\mistral_voice.log
    std::string log_text = read_text_file(log_path);
    CHECK(log_text.find("add_voice: george") != std::string::npos);
    CHECK(log_text.find("add_voice: eve") != std::string::npos);

    // Initial synthesis uses voice_v1
    pv.say(1, "Alpha", "george");
    CHECK(wait_for_terminal(pv, 1));
    CHECK(stub->last_request().voice_id == "voice_v1");

    // Update config and bump mtime, but call say() immediately (throttled < 1.5s) -> still old config
    auto orig_mtime = fs::last_write_time(cfg_path);
    write_text_file(cfg_path, R"({
  "schema_version": 2,
  "api_key": "reload-key",
  "model": "voxtral-mini-tts-custom",
  "cache_enabled": false,
  "voices": {
    "george": "voice_v2"
  }
})");
    fs::last_write_time(cfg_path, orig_mtime + std::chrono::seconds(2));

    pv.say(2, "Bravo", "george");
    CHECK(wait_for_terminal(pv, 2));
    CHECK(stub->last_request().voice_id == "voice_v1");

    // Wait past the 1.5s throttle interval -> hot-reload must pick up voice_v2 & new model
    std::this_thread::sleep_for(std::chrono::milliseconds(1600));
    pv.say(3, "Charlie", "george");
    CHECK(wait_for_terminal(pv, 3));
    CHECK(stub->last_request().voice_id == "voice_v2");
    CHECK(stub->last_request().model == "voxtral-mini-tts-custom");
    CHECK(pv.runtime_version().find("voxtral-mini-tts-custom") != std::string::npos);

    // Write broken JSON and bump mtime -> must preserve previous valid config and log an error
    auto v2_mtime = fs::last_write_time(cfg_path);
    write_text_file(cfg_path, "{ broken json !!!");
    fs::last_write_time(cfg_path, v2_mtime + std::chrono::seconds(2));

    std::this_thread::sleep_for(std::chrono::milliseconds(1600));
    pv.say(4, "Delta", "george");
    CHECK(wait_for_terminal(pv, 4));
    CHECK(stub->last_request().voice_id == "voice_v2");
    CHECK(stub->last_request().model == "voxtral-mini-tts-custom");

    log_text = read_text_file(log_path);
    CHECK(log_text.find("ERROR: failed to parse mistral_voice.json") != std::string::npos);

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

void test_extract_callsign_and_normalization() {
    CHECK(luaw::extract_callsign("United 412, cleared to land runway 27L") == "united 412");
    CHECK(luaw::extract_callsign("Lufthansa 804 Heavy cleared for takeoff") == "lufthansa 804 heavy");
    CHECK(luaw::extract_callsign("Speedbird 12A, line up and wait") == "speedbird 12a");
    CHECK(luaw::extract_callsign("November 4 2 8 Bravo, ready for departure") == "november 4 2 8 bravo");
    CHECK(luaw::extract_callsign("Skyhawk 72A taxi to holding point Alpha") == "skyhawk 72a");
    CHECK(luaw::extract_callsign("Cessna 182, contact tower 118.1") == "cessna 182");
    CHECK(luaw::extract_callsign("Cleared to land runway 27L, United 412.") == "united 412");
    CHECK(luaw::extract_callsign("Hold short of runway 24L Lufthansa 804 Heavy") == "lufthansa 804 heavy");
    CHECK(luaw::extract_callsign("UNITED   412") == "united 412");
    CHECK(luaw::extract_callsign("Air France 123, climb and maintain 5000") == "air france 123");
    CHECK(luaw::extract_callsign("Hold short of runway 24L Air France 123") == "air france 123");
    CHECK(luaw::extract_callsign("November 428 Bravo, taxi to runway 27L") == "november 428 bravo");
    CHECK(luaw::extract_callsign("N 428 Bravo, ready for departure") == "n 428 bravo");

    // Phrases without callsigns must return empty
    CHECK(luaw::extract_callsign("Roger") == "");
    CHECK(luaw::extract_callsign("Unable") == "");
    CHECK(luaw::extract_callsign("Wilco") == "");
    CHECK(luaw::extract_callsign("Say again") == "");
    CHECK(luaw::extract_callsign("Holding short of runway 27L") == "");
    CHECK(luaw::extract_callsign("Information Alpha, wind 270 at 8, visibility 10, altimeter 2992, landing runway 27L") == "");
    CHECK(luaw::extract_callsign("Climb and maintain flight level 240, squawk 1200") == "");
}

void test_voice_router_gender_shuffle_bag_and_fallbacks() {
    CHECK(luaw::slot_gender("george") == luaw::VoiceGender::Male);
    CHECK(luaw::slot_gender("michael") == luaw::VoiceGender::Male);
    CHECK(luaw::slot_gender("bill_boerst") == luaw::VoiceGender::Male);
    CHECK(luaw::slot_gender("eve") == luaw::VoiceGender::Female);
    CHECK(luaw::slot_gender("mary") == luaw::VoiceGender::Female);
    CHECK(luaw::slot_gender("jane") == luaw::VoiceGender::Female);
    CHECK(luaw::slot_gender("unknown_slot") == luaw::VoiceGender::Male);

    CHECK(luaw::is_valid_voice_mode("callsign_pool"));
    CHECK(luaw::is_valid_voice_mode("slots"));
    CHECK(!luaw::is_valid_voice_mode("invalid"));

    luaw::MistralConfig cfg;
    cfg.voice_mode = "callsign_pool";
    cfg.voice_pools.male = {"m1", "m2", "m3"};
    cfg.voice_pools.female = {"f1", "f2"};
    cfg.voices["george"] = "slot_male";
    cfg.voices["eve"] = "slot_female";

    luaw::VoiceRouter router(42);

    // Sticky callsign binding + no repeats within a single deck cycle
    std::string u1 = router.resolve_voice("george", "United 412, ready", cfg);
    std::string u2 = router.resolve_voice("michael", "UNITED 412, line up and wait", cfg);
    std::string l1 = router.resolve_voice("george", "Lufthansa 804 Heavy, cleared", cfg);
    std::string s1 = router.resolve_voice("bill_boerst", "Speedbird 12A, roger", cfg);

    CHECK(u1 == u2);
    CHECK(std::set<std::string>({u1, l1, s1}).size() == 3);
    CHECK(std::set<std::string>({"m1", "m2", "m3"}).count(u1) == 1);

    // Exhausting the male deck reshuffles and continues without errors
    std::string n1 = router.resolve_voice("george", "November 4 2 8 Bravo, taxi", cfg);
    CHECK(std::set<std::string>({"m1", "m2", "m3"}).count(n1) == 1);

    // Female pool is independent
    std::string f_a = router.resolve_voice("eve", "Delta 101, cleared", cfg);
    std::string f_b = router.resolve_voice("jane", "Skyhawk 72A, taxi", cfg);
    CHECK(f_a != f_b);
    CHECK(std::set<std::string>({"f1", "f2"}).count(f_a) == 1);
    CHECK(std::set<std::string>({"f1", "f2"}).count(f_b) == 1);

    // Phrase without callsign falls back to voices[slot]
    CHECK(router.resolve_voice("george", "Roger", cfg) == "slot_male");
    CHECK(router.resolve_voice("eve", "Unable", cfg) == "slot_female");

    // Slots mode preserves exact 1-to-1 slot mapping even when a callsign is present
    cfg.voice_mode = "slots";
    CHECK(router.resolve_voice("george", "United 412, ready", cfg) == "slot_male");
    CHECK(router.resolve_voice("eve", "Delta 101, cleared", cfg) == "slot_female");

    // Empty female pool falls back to non-empty male pool
    cfg.voice_mode = "callsign_pool";
    cfg.voice_pools.female.clear();
    router.reset();
    std::string fb_male = router.resolve_voice("eve", "Delta 202, cleared", cfg);
    CHECK(std::set<std::string>({"m1", "m2", "m3"}).count(fb_male) == 1);

    // Both pools empty falls back to voices[slot]
    cfg.voice_pools.male.clear();
    router.reset();
    CHECK(router.resolve_voice("george", "United 412, ready", cfg) == "slot_male");
    CHECK(router.resolve_voice("eve", "Delta 202, cleared", cfg) == "slot_female");
}

void test_pocket_voice_callsign_pool_and_hot_reload_reset() {
    TempDir tmp("callsign_pool");
    const fs::path dll_dir = tmp.path / L"game";
    fs::create_directories(dll_dir);

    auto opts = make_isolated_options(tmp, std::chrono::milliseconds(1500));
    const fs::path cfg_path = opts.storage_env.appdata_dir / L"luaw-mistral-voice" / L"mistral_voice.json";

    write_text_file(cfg_path, R"({
  "schema_version": 2,
  "api_key": "pool-key",
  "model": "voxtral-mini-tts-3-1",
  "voice_mode": "callsign_pool",
  "cache_enabled": false,
  "voices": {
    "george": "slot_george"
  },
  "voice_pools": {
    "male": ["pool_m1", "pool_m2"],
    "female": ["pool_f1"]
  }
})");

    auto stub = std::make_shared<StubTtsTransport>(make_test_pcm_24k_16bit_mono(240));
    luaw::PocketVoice pv(dll_dir, stub, opts);
    pv.start();
    CHECK(pv.ready());

    // First callsign gets one of the pool voices; second callsign gets the other
    pv.say(1, "United 412, ready", "george");
    CHECK(wait_for_terminal(pv, 1));
    std::string v_united_1 = stub->last_request().voice_id;
    CHECK(v_united_1 == "pool_m1" || v_united_1 == "pool_m2");

    pv.say(2, "Lufthansa 804 Heavy, cleared", "george");
    CHECK(wait_for_terminal(pv, 2));
    std::string v_lufthansa = stub->last_request().voice_id;
    CHECK(v_lufthansa == "pool_m1" || v_lufthansa == "pool_m2");
    CHECK(v_lufthansa != v_united_1);

    // Repeating United 412 stays sticky
    pv.say(3, "United 412, line up and wait", "george");
    CHECK(wait_for_terminal(pv, 3));
    CHECK(stub->last_request().voice_id == v_united_1);

    // Phrase without callsign falls back to voices[slot]
    pv.say(4, "Roger", "george");
    CHECK(wait_for_terminal(pv, 4));
    CHECK(stub->last_request().voice_id == "slot_george");

    // Hot-reload with modified voice_pools must reset Callsign Binding
    auto orig_mtime = fs::last_write_time(cfg_path);
    write_text_file(cfg_path, R"({
  "schema_version": 2,
  "api_key": "pool-key",
  "model": "voxtral-mini-tts-3-1",
  "voice_mode": "callsign_pool",
  "cache_enabled": false,
  "voices": {
    "george": "slot_george"
  },
  "voice_pools": {
    "male": ["pool_m3"],
    "female": ["pool_f1"]
  }
})");
    fs::last_write_time(cfg_path, orig_mtime + std::chrono::seconds(2));

    std::this_thread::sleep_for(std::chrono::milliseconds(1600));
    pv.say(5, "United 412, taxi", "george");
    CHECK(wait_for_terminal(pv, 5));
    CHECK(stub->last_request().voice_id == "pool_m3");

    // Hot-reload switching to slots mode, then invalid voice_mode must keep "slots"
    auto m3_mtime = fs::last_write_time(cfg_path);
    write_text_file(cfg_path, R"({
  "schema_version": 2,
  "api_key": "pool-key",
  "model": "voxtral-mini-tts-3-1",
  "voice_mode": "slots",
  "cache_enabled": false,
  "voices": {
    "george": "slot_george"
  },
  "voice_pools": {
    "male": ["pool_m3"],
    "female": ["pool_f1"]
  }
})");
    fs::last_write_time(cfg_path, m3_mtime + std::chrono::seconds(2));
    std::this_thread::sleep_for(std::chrono::milliseconds(1600));
    pv.say(6, "United 412, cleared", "george");
    CHECK(wait_for_terminal(pv, 6));
    CHECK(stub->last_request().voice_id == "slot_george");

    auto slots_mtime = fs::last_write_time(cfg_path);
    write_text_file(cfg_path, R"({
  "schema_version": 2,
  "api_key": "pool-key",
  "model": "voxtral-mini-tts-3-1",
  "voice_mode": "invalid_mode",
  "cache_enabled": false,
  "voices": {
    "george": "slot_george"
  },
  "voice_pools": {
    "male": ["pool_m3"],
    "female": ["pool_f1"]
  }
})");
    fs::last_write_time(cfg_path, slots_mtime + std::chrono::seconds(2));
    std::this_thread::sleep_for(std::chrono::milliseconds(1600));
    pv.say(7, "United 412, line up and wait", "george");
    CHECK(wait_for_terminal(pv, 7));
    CHECK(stub->last_request().voice_id == "slot_george");

    pv.shutdown();
}

void test_config_rejects_invalid_voice_mode() {
    TempDir tmp("invalid_mode");
    const fs::path cfg_path = tmp.path / L"mistral_voice.json";
    write_text_file(cfg_path, R"({
  "api_key": "k",
  "voice_mode": "bogus_mode"
})");

    luaw::ApiKeySources empty_sources;
    empty_sources.read_credential = []() { return std::string{}; };
    empty_sources.read_process_env = []() { return std::string{}; };
    empty_sources.read_hkcu_env = []() { return std::string{}; };

    luaw::MistralConfig cfg;
    CHECK(cfg.load_from_file(cfg_path, tmp.path, empty_sources));
    CHECK(cfg.voice_mode == "callsign_pool");
}

void test_speech_config_validation_and_clamping() {
    TempDir tmp("speech_cfg");
    luaw::ApiKeySources empty_sources;
    empty_sources.read_credential = []() { return std::string{}; };
    empty_sources.read_process_env = []() { return std::string{}; };
    empty_sources.read_hkcu_env = []() { return std::string{}; };

    // Valid values
    const fs::path p1 = tmp.path / L"c1.json";
    write_text_file(p1, R"({
  "api_key": "k",
  "speech": {
    "expressiveness": 2.5,
    "pace": "slow",
    "insert_pauses": true,
    "emergency_heuristics": true
  }
})");
    luaw::MistralConfig cfg;
    CHECK(cfg.load_from_file(p1, tmp.path, empty_sources));
    CHECK(cfg.speech.expressiveness.has_value());
    CHECK(*cfg.speech.expressiveness == 2.5);
    CHECK(cfg.speech.pace == "slow");
    CHECK(cfg.speech.insert_pauses);
    CHECK(cfg.speech.emergency_heuristics);

    // Out-of-range expressiveness is clamped; invalid pace preserves previous valid value ("slow")
    const fs::path p2 = tmp.path / L"c2.json";
    write_text_file(p2, R"({
  "api_key": "k",
  "speech": {
    "expressiveness": 9.5,
    "pace": "turbo"
  }
})");
    CHECK(cfg.load_from_file(p2, tmp.path, empty_sources));
    CHECK(cfg.speech.expressiveness.has_value());
    CHECK(*cfg.speech.expressiveness == 4.0);
    CHECK(cfg.speech.pace == "slow");

    // Below 1.0 clamps to 1.0
    const fs::path p3 = tmp.path / L"c3.json";
    write_text_file(p3, R"({
  "api_key": "k",
  "speech": {
    "expressiveness": 0.25,
    "pace": "fast"
  }
})");
    CHECK(cfg.load_from_file(p3, tmp.path, empty_sources));
    CHECK(cfg.speech.expressiveness.has_value());
    CHECK(*cfg.speech.expressiveness == 1.0);
    CHECK(cfg.speech.pace == "fast");

    // Explicit null resets expressiveness
    const fs::path p4 = tmp.path / L"c4.json";
    write_text_file(p4, R"({
  "api_key": "k",
  "speech": {
    "expressiveness": null
  }
})");
    CHECK(cfg.load_from_file(p4, tmp.path, empty_sources));
    CHECK(!cfg.speech.expressiveness.has_value());
}

void test_text_pipeline_defaults_and_options() {
    // Defaults: clean_pocket_rewrites only, no extra tags
    luaw::SpeechConfig def;
    CHECK(luaw::apply_text_pipeline("Luft-hansa 804, un-able to comply", true, def) ==
          "Lufthansa 804, unable to comply");
    CHECK(luaw::apply_text_pipeline("Mayday, going around", true, def) ==
          "Mayday, going around");

    // insert_pauses after leading callsign (no comma) and after comma separators
    luaw::SpeechConfig pauses;
    pauses.insert_pauses = true;
    CHECK(luaw::apply_text_pipeline("Lufthansa 804 Heavy cleared for takeoff", true, pauses) ==
          "Lufthansa 804 Heavy [pause] cleared for takeoff");
    CHECK(luaw::apply_text_pipeline("United 412, cleared to land runway 27L, contact tower 118.1", true, pauses) ==
          "United 412, [pause] cleared to land runway 27L, [pause] contact tower 118.1");
    CHECK(luaw::apply_text_pipeline("Line up and wait; traffic on final", true, pauses) ==
          "Line up and wait; [pause] traffic on final");
    CHECK(luaw::apply_text_pipeline("United 412, [pause] cleared to land", true, pauses) ==
          "United 412, [pause] cleared to land");
    CHECK(luaw::apply_text_pipeline("Roger,", true, pauses) == "Roger,");

    // pace tags
    luaw::SpeechConfig fast;
    fast.pace = "fast";
    CHECK(luaw::apply_text_pipeline("Roger", true, fast) == "[pace=fast] Roger");

    luaw::SpeechConfig slow;
    slow.pace = "slow";
    CHECK(luaw::apply_text_pipeline("Roger", true, slow) == "[pace=slow] Roger");

    // emergency_heuristics
    luaw::SpeechConfig emerg;
    emerg.emergency_heuristics = true;
    CHECK(luaw::apply_text_pipeline("Going around runway 27L", true, emerg) ==
          "[pace=fast] Going around runway 27L");
    CHECK(luaw::apply_text_pipeline("MAYDAY MAYDAY engine failure", true, emerg) ==
          "[pace=fast] MAYDAY MAYDAY engine failure");
    CHECK(luaw::apply_text_pipeline("Pan-Pan, requesting priority", true, emerg) ==
          "[pace=fast] Pan-Pan, requesting priority");
    CHECK(luaw::apply_text_pipeline("Un-able to accept runway 27L", true, emerg) ==
          "[pace=fast] Unable to accept runway 27L");
    CHECK(luaw::apply_text_pipeline("Roger, taxi to gate", true, emerg) ==
          "Roger, taxi to gate");
    CHECK(!luaw::contains_emergency_keyword("Check sustainability report"));

    // No duplicate [pace=fast] when pace is already fast
    emerg.pace = "fast";
    CHECK(luaw::apply_text_pipeline("Mayday, unable", true, emerg) ==
          "[pace=fast] Mayday, unable");

    // Combined insert_pauses + emergency_heuristics
    emerg.pace = "normal";
    emerg.insert_pauses = true;
    CHECK(luaw::apply_text_pipeline("United 412, going around", true, emerg) ==
          "[pace=fast] United 412, [pause] going around");
}

void test_build_speech_request_json() {
    using nlohmann::json;

    luaw::TtsRequest req{"k", "voxtral-mini-tts-3-1", "gb_oliver_neutral", "Hello", std::nullopt};
    json j1 = json::parse(luaw::build_speech_request_json(req));
    CHECK(j1["model"] == "voxtral-mini-tts-3-1");
    CHECK(j1["input"] == "Hello");
    CHECK(j1["voice_id"] == "gb_oliver_neutral");
    CHECK(j1["response_format"] == "wav");
    CHECK(j1.find("expressiveness") == j1.end());

    req.expressiveness = 2.75;
    json j2 = json::parse(luaw::build_speech_request_json(req));
    CHECK(j2.contains("expressiveness"));
    CHECK(j2["expressiveness"].get<double>() == 2.75);

    req.expressiveness = 9.0;
    json j3 = json::parse(luaw::build_speech_request_json(req));
    CHECK(j3["expressiveness"].get<double>() == 4.0);

    req.expressiveness = 0.1;
    json j4 = json::parse(luaw::build_speech_request_json(req));
    CHECK(j4["expressiveness"].get<double>() == 1.0);

    req.expressiveness = std::numeric_limits<double>::quiet_NaN();
    json j5 = json::parse(luaw::build_speech_request_json(req));
    CHECK(!j5.contains("expressiveness"));

    req.expressiveness = std::numeric_limits<double>::infinity();
    json j6 = json::parse(luaw::build_speech_request_json(req));
    CHECK(!j6.contains("expressiveness"));
}

void test_cache_key_includes_all_synthesis_params() {
    std::string k_base = luaw::build_cache_key("m1", "v1", std::nullopt, "hello");
    std::string k_model = luaw::build_cache_key("m2", "v1", std::nullopt, "hello");
    std::string k_voice = luaw::build_cache_key("m1", "v2", std::nullopt, "hello");
    std::string k_expr1 = luaw::build_cache_key("m1", "v1", 1.5, "hello");
    std::string k_expr2 = luaw::build_cache_key("m1", "v1", 3.0, "hello");
    std::string k_expr_fine1 = luaw::build_cache_key("m1", "v1", 1.501, "hello");
    std::string k_expr_fine2 = luaw::build_cache_key("m1", "v1", 1.504, "hello");
    std::string k_expr_nan = luaw::build_cache_key("m1", "v1", std::numeric_limits<double>::quiet_NaN(), "hello");
    std::string k_expr_inf = luaw::build_cache_key("m1", "v1", std::numeric_limits<double>::infinity(), "hello");
    std::string k_text = luaw::build_cache_key("m1", "v1", std::nullopt, "world");

    CHECK(luaw::fnv1a_hex(k_base) != luaw::fnv1a_hex(k_model));
    CHECK(luaw::fnv1a_hex(k_base) != luaw::fnv1a_hex(k_voice));
    CHECK(luaw::fnv1a_hex(k_base) != luaw::fnv1a_hex(k_expr1));
    CHECK(luaw::fnv1a_hex(k_expr1) != luaw::fnv1a_hex(k_expr2));
    CHECK(luaw::fnv1a_hex(k_expr_fine1) != luaw::fnv1a_hex(k_expr_fine2));
    CHECK(luaw::fnv1a_hex(k_base) != luaw::fnv1a_hex(k_text));
    CHECK(k_expr1 == "m1|v1|1.5|hello");
    CHECK(k_expr_nan == k_base);
    CHECK(k_expr_inf == k_base);
    CHECK(k_base == "m1|v1||hello");
}

void test_disk_cache_lru_pruning() {
    TempDir tmp("lru_prune");
    const fs::path cache_dir = tmp.path / L"cache";
    fs::create_directories(cache_dir);

    auto make_file = [&](const char *name, size_t bytes, std::chrono::seconds age) {
        fs::path p = cache_dir / name;
        std::vector<uint8_t> data(bytes, 0x42);
        std::ofstream out(p, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char *>(data.data()), static_cast<std::streamsize>(data.size()));
        out.close();
        fs::last_write_time(p, fs::file_time_type::clock::now() - age);
        return p;
    };

    fs::path oldest = make_file("oldest.pcm", 300, std::chrono::seconds(40));
    fs::path mid    = make_file("mid.pcm",    300, std::chrono::seconds(20));
    fs::path newest = make_file("newest.pcm", 400, std::chrono::seconds(5));
    fs::path keep_other = make_file("note.txt", 500, std::chrono::seconds(100));

    // max_bytes == 0 disables pruning
    auto r0 = luaw::prune_cache_lru(cache_dir, 0);
    CHECK(r0.files_removed == 0);
    CHECK(fs::exists(oldest));

    // Total .pcm = 1000 bytes; max_bytes = 1200 -> under quota, no deletion
    auto r1 = luaw::prune_cache_lru(cache_dir, 1200);
    CHECK(r1.files_removed == 0);
    CHECK(r1.bytes_remaining == 1000);
    CHECK(fs::exists(oldest));

    // max_bytes = 900 -> target ~85% = 765 bytes; deletes oldest (300) -> 700 bytes remaining
    auto r2 = luaw::prune_cache_lru(cache_dir, 900);
    CHECK(r2.files_removed == 1);
    CHECK(r2.bytes_removed == 300);
    CHECK(r2.bytes_remaining == 700);
    CHECK(!fs::exists(oldest));
    CHECK(fs::exists(mid));
    CHECK(fs::exists(newest));
    CHECK(fs::exists(keep_other));
}

void test_pocket_voice_expressiveness_cache_touch_and_startup_prune() {
    TempDir tmp("pv_expr_lru");
    const fs::path dll_dir = tmp.path / L"game";
    fs::create_directories(dll_dir);

    auto opts = make_isolated_options(tmp, std::chrono::milliseconds(1500));
    const fs::path cfg_path = opts.storage_env.appdata_dir / L"luaw-mistral-voice" / L"mistral_voice.json";
    const fs::path cache_dir = opts.storage_env.localappdata_dir / L"luaw-mistral-voice" / L"cache";
    fs::create_directories(cache_dir);

    // Pre-populate 1.5 MiB of .pcm files (3 x 512 KiB) with cache_max_mb = 1 (target ~85% = 870 KiB)
    const size_t chunk_sz = 512 * 1024;
    auto write_big = [&](const char *name, std::chrono::seconds age) {
        fs::path p = cache_dir / name;
        std::vector<uint8_t> buf(chunk_sz, 0x11);
        std::ofstream out(p, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char *>(buf.data()), static_cast<std::streamsize>(buf.size()));
        out.close();
        fs::last_write_time(p, fs::file_time_type::clock::now() - age);
        return p;
    };
    fs::path old1 = write_big("old1.pcm", std::chrono::seconds(60));
    fs::path old2 = write_big("old2.pcm", std::chrono::seconds(30));
    fs::path fresh = write_big("fresh.pcm", std::chrono::seconds(5));

    write_text_file(cfg_path, R"({
  "schema_version": 2,
  "api_key": "expr-key",
  "model": "voxtral-mini-tts-3-1",
  "voice_mode": "callsign_pool",
  "cache_enabled": true,
  "cache_max_mb": 1,
  "clean_pocket_text": true,
  "speech": {
    "expressiveness": 2.5,
    "pace": "normal",
    "insert_pauses": true,
    "emergency_heuristics": true
  },
  "voices": {
    "george": "slot_george"
  },
  "voice_pools": {
    "male": ["pool_m1"],
    "female": ["pool_f1"]
  }
})");

    auto stub = std::make_shared<StubTtsTransport>(make_test_pcm_24k_16bit_mono(240));
    luaw::PocketVoice pv(dll_dir, stub, opts);
    pv.start();
    CHECK(pv.ready());

    // Callsign extraction must work before [pace=fast] tag is prepended
    pv.say(1, "United 412, going around", "george");
    CHECK(wait_for_terminal(pv, 1));
    CHECK(stub->call_count() == 1);
    auto r1 = stub->last_request();
    CHECK(r1.voice_id == "pool_m1");
    CHECK(r1.text == "[pace=fast] United 412, [pause] going around");
    CHECK(r1.expressiveness.has_value());
    CHECK(*r1.expressiveness == 2.5);

    // Backdate the newly written cache file, then hit cache and verify mtime is updated
    fs::path key_file = cache_dir / (luaw::fnv1a_hex(luaw::build_cache_key(
        "voxtral-mini-tts-3-1", "pool_m1", 2.5, "[pace=fast] United 412, [pause] going around")) + ".pcm");
    CHECK(fs::exists(key_file));
    auto backdated = fs::file_time_type::clock::now() - std::chrono::hours(1);
    fs::last_write_time(key_file, backdated);

    pv.say(2, "United 412, going around", "george");
    CHECK(wait_for_terminal(pv, 2));
    CHECK(stub->call_count() == 1);
    CHECK(fs::last_write_time(key_file) > backdated);

    // Hot-reload expressiveness -> cache miss with new cache key
    auto orig_mtime = fs::last_write_time(cfg_path);
    write_text_file(cfg_path, R"({
  "schema_version": 2,
  "api_key": "expr-key",
  "model": "voxtral-mini-tts-3-1",
  "voice_mode": "callsign_pool",
  "cache_enabled": true,
  "cache_max_mb": 1,
  "clean_pocket_text": true,
  "speech": {
    "expressiveness": 3.5,
    "pace": "normal",
    "insert_pauses": true,
    "emergency_heuristics": true
  },
  "voices": {
    "george": "slot_george"
  },
  "voice_pools": {
    "male": ["pool_m1"],
    "female": ["pool_f1"]
  }
})");
    fs::last_write_time(cfg_path, orig_mtime + std::chrono::seconds(2));
    std::this_thread::sleep_for(std::chrono::milliseconds(1600));

    pv.say(3, "United 412, going around", "george");
    CHECK(wait_for_terminal(pv, 3));
    CHECK(stub->call_count() == 2);
    CHECK(stub->last_request().expressiveness.has_value());
    CHECK(*stub->last_request().expressiveness == 3.5);

    // shutdown() joins the background prune thread -> old1 & old2 must have been pruned
    pv.shutdown();
    CHECK(!fs::exists(old1));
    CHECK(!fs::exists(old2));
    CHECK(fs::exists(fresh));

    // With cache_max_mb == 0, PocketVoice::start() must not prune existing .pcm files
    TempDir tmp_nolimit("pv_cache_nolimit");
    const fs::path dll_dir2 = tmp_nolimit.path / L"game";
    fs::create_directories(dll_dir2);
    auto opts2 = make_isolated_options(tmp_nolimit);
    const fs::path cfg2 = opts2.storage_env.appdata_dir / L"luaw-mistral-voice" / L"mistral_voice.json";
    const fs::path cache2 = opts2.storage_env.localappdata_dir / L"luaw-mistral-voice" / L"cache";
    fs::create_directories(cache2);
    const fs::path keep_old = cache2 / "old_keep.pcm";
    {
        std::vector<uint8_t> buf(chunk_sz, 0x22);
        std::ofstream out(keep_old, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char *>(buf.data()), static_cast<std::streamsize>(buf.size()));
    }
    fs::last_write_time(keep_old, fs::file_time_type::clock::now() - std::chrono::hours(24));
    write_text_file(cfg2, R"({
  "schema_version": 2,
  "api_key": "expr-key",
  "cache_enabled": true,
  "cache_max_mb": 0
})");
    luaw::PocketVoice pv2(dll_dir2, stub, opts2);
    pv2.start();
    CHECK(pv2.ready());
    pv2.shutdown();
    CHECK(fs::exists(keep_old));
}

} // namespace

int main() {
    test_cache_key_is_deterministic_128bit_hex();
    test_extract_wav_pcm_parses_standard_header();
    test_config_v2_defaults_and_v1_compat();
    test_config_rejects_invalid_voice_mode();
    test_storage_paths_appdata_and_portable_mode();
    test_api_key_priority();
    test_extract_callsign_and_normalization();
    test_voice_router_gender_shuffle_bag_and_fallbacks();
    test_speech_config_validation_and_clamping();
    test_text_pipeline_defaults_and_options();
    test_build_speech_request_json();
    test_cache_key_includes_all_synthesis_params();
    test_disk_cache_lru_pruning();
    test_say_synthesizes_and_caches_pcm();
    test_pocket_voice_callsign_pool_and_hot_reload_reset();
    test_pocket_voice_expressiveness_cache_touch_and_startup_prune();
    test_hot_reload_and_broken_json_and_add_voice_log();

    if (g_failures == 0) {
        std::cout << "All PocketVoice tests passed.\n";
        return 0;
    }
    std::cerr << g_failures << " assertion(s) failed.\n";
    return 1;
}
