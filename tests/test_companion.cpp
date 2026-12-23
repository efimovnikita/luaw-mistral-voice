#include "companion/api_routes.hpp"
#include "core/dll_inspector.hpp"
#include "core/steam_locator.hpp"

#include <httplib.h>
#include <nlohmann/json.hpp>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace {

int g_failures = 0;

void check(bool cond, const char *expr, int line) {
    if (!cond) {
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
        ++g_failures;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

struct TempDir {
    fs::path path;
    explicit TempDir(const char *tag) {
        auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = fs::temp_directory_path() /
               (std::string("luaw_comp_test_") + tag + "_" + std::to_string(stamp));
        fs::create_directories(path);
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

void write_text_file(const fs::path &p, const std::string &content) {
    fs::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out << content;
}

luaw::StorageEnv make_isolated_env(const TempDir &tmp) {
    luaw::StorageEnv env;
    env.appdata_dir = tmp.path / L"appdata";
    env.localappdata_dir = tmp.path / L"localappdata";
    fs::create_directories(env.appdata_dir);
    fs::create_directories(env.localappdata_dir);
    return env;
}

void test_steam_locator_vdf_and_acf() {
    TempDir tmp("steam");
    const fs::path lib1 = tmp.path / L"SteamLib1";
    const fs::path lib2 = tmp.path / L"SteamLib2";
    const fs::path game_dir = lib2 / L"steamapps" / L"common" / L"Line Up and Wait";
    fs::create_directories(lib1 / L"steamapps");
    fs::create_directories(game_dir);

    const std::string modern_vdf = R"(
"libraryfolders"
{
    "0"
    {
        "path"      "C:\\Program Files (x86)\\Steam"
        "label"     ""
    }
    "1"
    {
        "path"      "X:\\SteamLibrary"
    }
}
)";
    auto libs = luaw::parse_library_folders_vdf(modern_vdf);
    CHECK(libs.size() == 2);
    CHECK(libs[0] == fs::path(L"C:\\Program Files (x86)\\Steam"));
    CHECK(libs[1] == fs::path(L"X:\\SteamLibrary"));

    const std::string legacy_vdf = R"(
"LibraryFolders"
{
    "TimeNextStatsReport" "123456"
    "1" "D:\\Games\\Steam"
}
)";
    auto legacy_libs = luaw::parse_library_folders_vdf(legacy_vdf);
    CHECK(legacy_libs.size() == 1);
    CHECK(legacy_libs[0] == fs::path(L"D:\\Games\\Steam"));

    const std::string acf = R"(
"AppState"
{
    "appid"         "1234567"
    "name"          "Line Up and Wait"
    "installdir"    "Line Up and Wait"
}
)";
    auto info = luaw::parse_app_manifest_acf(acf);
    CHECK(info.has_value());
    CHECK(info->appid == "1234567");
    CHECK(info->name == "Line Up and Wait");
    CHECK(info->installdir == "Line Up and Wait");

    write_text_file(lib2 / L"steamapps" / L"appmanifest_1234567.acf", acf);
    auto found = luaw::find_game_in_library_folders({lib1, lib2}, "Line Up and Wait");
    CHECK(found.has_value());
    CHECK(*found == game_dir.lexically_normal());
}

void test_csrf_and_index_injection() {
    TempDir tmp("csrf");
    const fs::path game_dir = tmp.path / L"game";
    fs::create_directories(game_dir);

    luaw::CompanionOptions opts;
    opts.storage_env = make_isolated_env(tmp);
    opts.disable_auto_detect = true;
    opts.index_html = "<!doctype html><html><head><!--CSRF_TOKEN_META--></head><body>ok</body></html>";
    opts.auto_exit_timeout = std::chrono::milliseconds(0);

    luaw::CompanionServer server(opts);
    CHECK(server.start());

    httplib::Client cli("127.0.0.1", server.port());
    auto root = cli.Get("/");
    CHECK(root != nullptr);
    CHECK(root->status == 200);
    const std::string expected_meta = "<meta name=\"csrf-token\" content=\"" + server.csrf_token() + "\">";
    CHECK(root->body.find(expected_meta) != std::string::npos);

    // Mutating POSTs without CSRF token must return 403.
    CHECK(cli.Post("/api/install", "", "application/json")->status == 403);
    CHECK(cli.Post("/api/restore", "", "application/json")->status == 403);
    CHECK(cli.Post("/api/game-dir", json{{"game_dir", game_dir.u8string()}}.dump(), "application/json")->status == 403);
    CHECK(cli.Post("/api/shutdown", "", "application/json")->status == 403);

    // Wrong token must also return 403.
    httplib::Headers bad_headers = {{"X-CSRF-Token", "wrong-token"}};
    CHECK(cli.Post("/api/install", bad_headers, "", "application/json")->status == 403);

    server.stop();
}

void test_manual_game_dir_and_full_dll_lifecycle() {
    TempDir tmp("lifecycle");
    const fs::path game_dir = tmp.path / L"game";
    const fs::path payload_dir = tmp.path / L"payload";
    fs::create_directories(game_dir);
    fs::create_directories(payload_dir);

    const fs::path target_dll = game_dir / luaw::kTargetDllName;
    const fs::path backup_dll = game_dir / luaw::kBackupDllName;
    const fs::path payload_dll = payload_dir / luaw::kTargetDllName;

    const fs::path orig_v1 = fs::path(FIXTURE_ORIGINAL_V1);
    const fs::path orig_v2 = fs::path(FIXTURE_ORIGINAL_V2);
    const fs::path mod_v200 = fs::path(FIXTURE_MOD_V200);
    const fs::path mod_v210 = fs::path(FIXTURE_MOD_V210);

    const auto sha_orig_v1 = luaw::compute_file_sha256(orig_v1);
    const auto sha_orig_v2 = luaw::compute_file_sha256(orig_v2);
    const auto sha_mod_v200 = luaw::compute_file_sha256(mod_v200);
    const auto sha_mod_v210 = luaw::compute_file_sha256(mod_v210);
    CHECK(sha_orig_v1.has_value());
    CHECK(sha_orig_v2.has_value());
    CHECK(sha_mod_v200.has_value());
    CHECK(sha_mod_v210.has_value());
    CHECK(*sha_orig_v1 != *sha_orig_v2);
    CHECK(*sha_mod_v200 != *sha_mod_v210);

    // Seed game with Original Pocket TTS v1 and payload with mod v2.0.0.
    fs::copy_file(orig_v1, target_dll, fs::copy_options::overwrite_existing);
    fs::copy_file(mod_v200, payload_dll, fs::copy_options::overwrite_existing);

    luaw::CompanionOptions opts;
    opts.payload_dll = payload_dll;
    opts.storage_env = make_isolated_env(tmp);
    opts.disable_auto_detect = true;
    opts.auto_exit_timeout = std::chrono::milliseconds(0);

    luaw::CompanionServer server(opts);
    CHECK(server.start());

    httplib::Client cli("127.0.0.1", server.port());
    httplib::Headers hdr = {{"X-CSRF-Token", server.csrf_token()}};

    // Before setting game dir -> game_dir_not_found
    {
        auto r = cli.Get("/api/status");
        CHECK(r && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["dll_status"] == "game_dir_not_found");
    }

    // Invalid manual directory -> 400
    {
        auto r = cli.Post("/api/game-dir", hdr,
                          json{{"game_dir", (tmp.path / L"nonexistent").u8string()}}.dump(),
                          "application/json");
        CHECK(r && r->status == 400);
    }

    // Set valid game directory -> original_pocket_tts
    {
        auto r = cli.Post("/api/game-dir", hdr,
                          json{{"game_dir", game_dir.u8string()}}.dump(),
                          "application/json");
        CHECK(r && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == true);
        CHECK(j["game_dir_source"] == "manual");
        CHECK(j["dll_status"] == "original_pocket_tts");
        CHECK(j["dll_status_label"] == "Original Pocket TTS");
        CHECK(j["backup_exists"] == false);
    }

    // 1. Install mod v2.0.0 -> mistral_voice_active, creates .bak from orig v1
    {
        auto r = cli.Post("/api/install", hdr, "", "application/json");
        CHECK(r && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == true);
        CHECK(j["backup_updated"] == true);
        CHECK(j["dll_status"] == "mistral_voice_active");
        CHECK(j["dll_status_label"] == "Mistral Voice Active (v2.0.0)");
        CHECK(luaw::compute_file_sha256(target_dll) == sha_mod_v200);
        CHECK(luaw::compute_file_sha256(backup_dll) == sha_orig_v1);
    }

    // 2. Re-install while mod is active -> NEVER overwrite .bak with mod DLL
    {
        auto r = cli.Post("/api/install", hdr, "", "application/json");
        CHECK(r && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == true);
        CHECK(j["backup_updated"] == false);
        CHECK(luaw::compute_file_sha256(backup_dll) == sha_orig_v1);
    }

    // 3. Swap payload to v2.1.0 -> update_available (and payload_version trimmed to 2.1.0)
    fs::copy_file(mod_v210, payload_dll, fs::copy_options::overwrite_existing);
    {
        auto r = cli.Get("/api/status");
        CHECK(r && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["dll_status"] == "update_available");
        CHECK(j["payload_version"] == "2.1.0");
    }

    // 4. Install update v2.1.0 -> .bak STILL equals orig v1
    {
        auto r = cli.Post("/api/install", hdr, "", "application/json");
        CHECK(r && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == true);
        CHECK(j["backup_updated"] == false);
        CHECK(j["dll_status"] == "mistral_voice_active");
        CHECK(j["dll_status_label"] == "Mistral Voice Active (v2.1.0)");
        CHECK(luaw::compute_file_sha256(target_dll) == sha_mod_v210);
        CHECK(luaw::compute_file_sha256(backup_dll) == sha_orig_v1);
    }

    // 4b. Downgraded payload (v2.0.0) while installed mod is newer (v2.1.0) stays Active
    fs::copy_file(mod_v200, payload_dll, fs::copy_options::overwrite_existing);
    {
        auto r = cli.Get("/api/status");
        CHECK(r && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["dll_status"] == "mistral_voice_active");
        CHECK(j["installed_version"] == "2.1.0");
        CHECK(j["payload_version"] == "2.0.0");
    }
    fs::copy_file(mod_v210, payload_dll, fs::copy_options::overwrite_existing);

    // 5. Restore -> restored_from_bak, target equals orig v1
    {
        auto r = cli.Post("/api/restore", hdr, "", "application/json");
        CHECK(r && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == true);
        CHECK(j["dll_status"] == "restored_from_bak");
        CHECK(j["dll_status_label"] == "Restored from .bak");
        CHECK(luaw::compute_file_sha256(target_dll) == sha_orig_v1);
    }

    // 6. Steam patch simulation: overwrite target with orig v2 -> overwritten_by_steam
    fs::copy_file(orig_v2, target_dll, fs::copy_options::overwrite_existing);
    {
        auto r = cli.Get("/api/status");
        CHECK(r && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["dll_status"] == "overwritten_by_steam");
        CHECK(j["dll_status_label"] == "Overwritten by Steam (Re-apply needed)");
    }

    // 7. Re-apply after Steam patch -> .bak updated to orig v2, target is mod v2.1.0
    {
        auto r = cli.Post("/api/install", hdr, "", "application/json");
        CHECK(r && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == true);
        CHECK(j["backup_updated"] == true);
        CHECK(j["dll_status"] == "mistral_voice_active");
        CHECK(luaw::compute_file_sha256(target_dll) == sha_mod_v210);
        CHECK(luaw::compute_file_sha256(backup_dll) == sha_orig_v2);
    }

    // 8. Restore now brings back the FRESH Steam original v2
    {
        auto r = cli.Post("/api/restore", hdr, "", "application/json");
        CHECK(r && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == true);
        CHECK(j["dll_status"] == "restored_from_bak");
        CHECK(luaw::compute_file_sha256(target_dll) == sha_orig_v2);
    }

    server.stop();
}

void test_auto_exit_after_last_client_disconnects() {
    TempDir tmp("autoexit");
    std::atomic<bool> exited{false};

    luaw::CompanionOptions opts;
    opts.storage_env = make_isolated_env(tmp);
    opts.disable_auto_detect = true;
    opts.auto_exit_timeout = std::chrono::milliseconds(250);
    opts.on_exit = [&exited]() { exited.store(true); };

    luaw::CompanionServer server(opts);
    CHECK(server.start());

    httplib::Client cli("127.0.0.1", server.port());
    cli.set_read_timeout(2, 0);

    // Connect to the real SSE stream used by index.html, receive initial event, then disconnect.
    std::string received;
    auto sse_res = cli.Get("/api/events", [&received](const char *data, size_t len) {
        received.append(data, len);
        return false; // Simulate closing the browser tab right after receiving the first event.
    });
    (void)sse_res;
    CHECK(received.find("event: connected") != std::string::npos);

    // Wait up to 2 seconds for auto-exit watchdog to shut down the server.
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (!exited.load() && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
    CHECK(exited.load());
    server.wait_for_exit();
    CHECK(!server.is_running());
}

void test_explicit_shutdown() {
    TempDir tmp("shutdown");
    luaw::CompanionOptions opts;
    opts.storage_env = make_isolated_env(tmp);
    opts.disable_auto_detect = true;
    opts.auto_exit_timeout = std::chrono::seconds(30);

    luaw::CompanionServer server(opts);
    CHECK(server.start());

    httplib::Client cli("127.0.0.1", server.port());
    httplib::Headers hdr = {{"X-CSRF-Token", server.csrf_token()}};

    auto r = cli.Post("/api/shutdown", hdr, "", "application/json");
    CHECK(r && r->status == 200);

    server.wait_for_exit();
    CHECK(!server.is_running());
}

void test_config_api_key_credential_manager_and_model() {
    TempDir tmp("config");
    const fs::path game_dir = tmp.path / L"game";
    fs::create_directories(game_dir);

    std::string fake_cred = "sk-secret-cred-9876";
    luaw::CompanionOptions opts;
    opts.game_dir = game_dir;
    opts.storage_env = make_isolated_env(tmp);
    opts.disable_auto_detect = true;
    opts.auto_exit_timeout = std::chrono::seconds(30);
    opts.api_key_sources.read_credential = [&fake_cred]() { return fake_cred; };
    opts.api_key_sources.read_process_env = []() { return std::string(); };
    opts.api_key_sources.read_hkcu_env = []() { return std::string(); };
    opts.write_credential = [&fake_cred](const std::string &k) { fake_cred = k; return true; };
    opts.delete_credential = [&fake_cred]() { fake_cred.clear(); return true; };

    luaw::CompanionServer server(opts);
    CHECK(server.start());

    httplib::Client cli("127.0.0.1", server.port());
    httplib::Headers hdr = {{"X-CSRF-Token", server.csrf_token()}};

    // GET /api/config must NOT expose plaintext key from Credential Manager.
    {
        auto r = cli.Get("/api/config");
        CHECK(r && r->status == 200);
        CHECK(r->body.find("sk-secret-cred-9876") == std::string::npos);
        auto j = json::parse(r->body);
        CHECK(j["api_key_present"] == true);
        CHECK(j["api_key_source"] == "credential_manager");
        CHECK(j["api_key_storage"] == "credential_manager");
        CHECK(j["api_key_masked"] == "••••9876");
        CHECK(j["model"] == "voxtral-mini-tts-3-1");
        CHECK(!j.contains("api_key"));
    }

    // POST /api/config without CSRF must fail with 403.
    {
        auto r = cli.Post("/api/config", json{{"model", "custom-model"}}.dump(), "application/json");
        CHECK(r && r->status == 403);
    }

    // Save new key to Credential Manager + custom model.
    const fs::path cfg_path = luaw::resolve_storage_paths(game_dir, opts.storage_env).config_path;
    {
        json body = {
            {"model", "custom-tts-model"},
            {"api_key", "sk-new-cred-key-1234"},
            {"api_key_storage", "credential_manager"},
        };
        auto r = cli.Post("/api/config", hdr, body.dump(), "application/json");
        CHECK(r && r->status == 200);
        CHECK(r->body.find("sk-new-cred-key-1234") == std::string::npos);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == true);
        CHECK(j["model"] == "custom-tts-model");
        CHECK(j["api_key_source"] == "credential_manager");
        CHECK(j["api_key_storage"] == "credential_manager");
        CHECK(j["api_key_masked"] == "••••1234");
        CHECK(fake_cred == "sk-new-cred-key-1234");

        // Verify mistral_voice.json was written atomically with empty api_key and updated model.
        std::ifstream in(cfg_path);
        CHECK(in.good());
        auto disk_json = json::parse(in);
        CHECK(disk_json["api_key"] == "");
        CHECK(disk_json["model"] == "custom-tts-model");
    }

    // Switch storage to Portable JSON (migrates key out of Credential Manager).
    {
        json body = {
            {"model", "voxtral-mini-tts-3-1"},
            {"api_key_storage", "json"},
        };
        auto r = cli.Post("/api/config", hdr, body.dump(), "application/json");
        CHECK(r && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == true);
        CHECK(j["api_key_source"] == "json");
        CHECK(j["api_key_storage"] == "json");
        CHECK(fake_cred.empty());

        std::ifstream in(cfg_path);
        auto disk_json = json::parse(in);
        CHECK(disk_json["api_key"] == "sk-new-cred-key-1234");
        CHECK(disk_json["model"] == "voxtral-mini-tts-3-1");
    }

    // Clear API key removes from both JSON and Credential Manager.
    {
        json body = {{"clear_api_key", true}};
        auto r = cli.Post("/api/config", hdr, body.dump(), "application/json");
        CHECK(r && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == true);
        CHECK(j["api_key_present"] == false);
        CHECK(j["api_key_source"] == "none");
        CHECK(fake_cred.empty());

        std::ifstream in(cfg_path);
        auto disk_json = json::parse(in);
        CHECK(disk_json["api_key"] == "");
    }

    server.stop();
}

void test_connection_endpoint_with_mock_mistral() {
    TempDir tmp("testconn");
    const fs::path game_dir = tmp.path / L"game";
    fs::create_directories(game_dir);

    // Local mock Mistral API server.
    httplib::Server mock_mistral;
    mock_mistral.Get("/v1/audio/voices", [](const httplib::Request &req, httplib::Response &res) {
        const std::string auth = req.get_header_value("Authorization");
        if (auth == "Bearer sk-valid-mock-key-9999") {
            res.status = 200;
            res.set_content(R"({"voices":[]})", "application/json");
        } else {
            res.status = 401;
            res.set_content(R"({"detail":"Unauthorized"})", "application/json");
        }
    });
    const int mock_port = mock_mistral.bind_to_any_port("127.0.0.1");
    CHECK(mock_port > 0);
    std::thread mock_thread([&mock_mistral]() { mock_mistral.listen_after_bind(); });

    std::string fake_cred = "sk-valid-mock-key-9999";
    luaw::CompanionOptions opts;
    opts.game_dir = game_dir;
    opts.storage_env = make_isolated_env(tmp);
    opts.disable_auto_detect = true;
    opts.auto_exit_timeout = std::chrono::seconds(30);
    opts.api_key_sources.read_credential = [&fake_cred]() { return fake_cred; };
    opts.api_key_sources.read_process_env = []() { return std::string(); };
    opts.api_key_sources.read_hkcu_env = []() { return std::string(); };
    opts.write_credential = [&fake_cred](const std::string &k) { fake_cred = k; return true; };
    opts.delete_credential = [&fake_cred]() { fake_cred.clear(); return true; };
    opts.mistral_endpoint.host = "127.0.0.1";
    opts.mistral_endpoint.port = static_cast<uint16_t>(mock_port);
    opts.mistral_endpoint.use_tls = false;
    opts.mistral_endpoint.voices_path = "/v1/audio/voices";

    luaw::CompanionServer server(opts);
    CHECK(server.start());

    httplib::Client cli("127.0.0.1", server.port());
    cli.set_read_timeout(10, 0);
    httplib::Headers hdr = {{"X-CSRF-Token", server.csrf_token()}};

    // 1. Valid stored key -> HTTP 200 OK.
    {
        auto r = cli.Post("/api/test-connection", hdr, "{}", "application/json");
        CHECK(r && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == true);
        CHECK(j["http_status"] == 200);
        CHECK(j["network_error"] == false);
    }

    // 2. Override invalid key -> HTTP 401.
    {
        auto r = cli.Post("/api/test-connection", hdr, json{{"api_key", "sk-bad-key"}}.dump(), "application/json");
        CHECK(r && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == false);
        CHECK(j["http_status"] == 401);
        CHECK(j["network_error"] == false);
    }

    // Stop mock server to simulate network failure / unreachable endpoint.
    mock_mistral.stop();
    if (mock_thread.joinable()) mock_thread.join();

    // 3. Network error -> proxy_info + Proxifier hint mentioning "Line Up and Wait.exe".
    {
        auto r = cli.Post("/api/test-connection", hdr, "{}", "application/json");
        CHECK(r && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == false);
        CHECK(j["network_error"] == true);
        CHECK(j.contains("proxy_info") && j["proxy_info"].is_object());
        CHECK(!j["proxy_info"]["summary"].get<std::string>().empty());
        const std::string hint = j["proxifier_hint"].get<std::string>();
        CHECK(hint.find("Line Up and Wait.exe") != std::string::npos);
    }

    server.stop();
}

void test_voices_preview_and_config_pools_expressiveness() {
    TempDir tmp("voices");
    const fs::path game_dir = tmp.path / L"game";
    fs::create_directories(game_dir);

    auto make_test_wav = []() {
        std::string wav;
        wav.reserve(48);
        wav.append("RIFF", 4);
        uint32_t riff_size = 40;
        wav.append(reinterpret_cast<const char *>(&riff_size), 4);
        wav.append("WAVE", 4);
        wav.append("fmt ", 4);
        uint32_t fmt_size = 16;
        uint16_t audio_fmt = 1, channels = 1, block_align = 2, bits = 16;
        uint32_t sample_rate = 24000, byte_rate = 48000;
        wav.append(reinterpret_cast<const char *>(&fmt_size), 4);
        wav.append(reinterpret_cast<const char *>(&audio_fmt), 2);
        wav.append(reinterpret_cast<const char *>(&channels), 2);
        wav.append(reinterpret_cast<const char *>(&sample_rate), 4);
        wav.append(reinterpret_cast<const char *>(&byte_rate), 4);
        wav.append(reinterpret_cast<const char *>(&block_align), 2);
        wav.append(reinterpret_cast<const char *>(&bits), 2);
        wav.append("data", 4);
        uint32_t data_size = 4;
        wav.append(reinterpret_cast<const char *>(&data_size), 4);
        wav.append("\x01\x00\x02\x00", 4);
        return wav;
    };
    const std::string mock_wav = make_test_wav();

    std::string last_speech_body;
    std::string last_speech_auth;
    std::mutex mock_mu;

    httplib::Server mock_mistral;
    mock_mistral.Get("/v1/audio/voices", [](const httplib::Request &req, httplib::Response &res) {
        if (req.get_header_value("Authorization") != "Bearer sk-voices-mock-key-4321") {
            res.status = 401;
            res.set_content(R"({"detail":"Unauthorized"})", "application/json");
            return;
        }
        int offset = 0;
        if (req.has_param("offset")) {
            offset = std::stoi(req.get_param_value("offset"));
        }
        json all_items = json::array({
            {
                {"id", "01a14675-dc30-778a-8d01-b5dead5a522a"},
                {"slug", "gb_oliver_neutral"},
                {"name", "Oliver"},
                {"gender", "male"},
                {"languages", json::array({"en-GB"})},
                {"is_custom", false},
            },
            {
                {"id", "custom_atc_pilot_7"},
                {"name", "My Custom Pilot"},
                {"gender", "female"},
                {"languages", json::array({"en-US"})},
                {"is_custom", true},
                {"accent", "American"},
            },
            {
                {"id", "01a0f6db-3084-701a-b61c-b6b755947e7f"},
                {"slug", "gb_jane_neutral"},
                {"name", "Jane"},
                {"gender", "female"},
                {"languages", json::array({"en-GB"})},
                {"is_custom", false},
            },
        });
        // Simulate server-side page size of 2 to verify multi-page fetching.
        json page_items = json::array();
        for (size_t i = static_cast<size_t>(std::max(0, offset));
             i < all_items.size() && page_items.size() < 2; ++i) {
            page_items.push_back(all_items[i]);
        }
        json payload = {
            {"items", std::move(page_items)},
            {"total", static_cast<int>(all_items.size())},
            {"page_size", 2},
        };
        res.status = 200;
        res.set_content(payload.dump(), "application/json");
    });

    mock_mistral.Post("/v1/audio/speech", [&](const httplib::Request &req, httplib::Response &res) {
        {
            std::lock_guard<std::mutex> lk(mock_mu);
            last_speech_auth = req.get_header_value("Authorization");
            last_speech_body = req.body;
        }
        if (req.get_header_value("Authorization") != "Bearer sk-voices-mock-key-4321") {
            res.status = 401;
            res.set_content(R"({"detail":"Unauthorized"})", "application/json");
            return;
        }
        res.status = 200;
        res.set_content(mock_wav, "audio/wav");
    });

    const int mock_port = mock_mistral.bind_to_any_port("127.0.0.1");
    CHECK(mock_port > 0);
    std::thread mock_thread([&mock_mistral]() { mock_mistral.listen_after_bind(); });

    std::string fake_cred = "sk-voices-mock-key-4321";
    luaw::CompanionOptions opts;
    opts.game_dir = game_dir;
    opts.storage_env = make_isolated_env(tmp);
    opts.disable_auto_detect = true;
    opts.auto_exit_timeout = std::chrono::seconds(30);
    opts.api_key_sources.read_credential = [&fake_cred]() { return fake_cred; };
    opts.api_key_sources.read_process_env = []() { return std::string(); };
    opts.api_key_sources.read_hkcu_env = []() { return std::string(); };
    opts.write_credential = [&fake_cred](const std::string &k) { fake_cred = k; return true; };
    opts.delete_credential = [&fake_cred]() { fake_cred.clear(); return true; };
    opts.mistral_endpoint.host = "127.0.0.1";
    opts.mistral_endpoint.port = static_cast<uint16_t>(mock_port);
    opts.mistral_endpoint.use_tls = false;
    opts.mistral_endpoint.voices_path = "/v1/audio/voices";
    opts.mistral_endpoint.speech_path = "/v1/audio/speech";

    luaw::CompanionServer server(opts);
    CHECK(server.start());

    httplib::Client cli("127.0.0.1", server.port());
    cli.set_read_timeout(10, 0);
    httplib::Headers hdr = {{"X-CSRF-Token", server.csrf_token()}};

    // 1. GET /api/voices paginates all pages and preserves both id and slug without exposing API key.
    {
        auto r = cli.Get("/api/voices");
        CHECK(r && r->status == 200);
        CHECK(r->body.find("sk-voices-mock-key-4321") == std::string::npos);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == true);
        CHECK(j["voices"].is_array());
        CHECK(j["voices"].size() == 3);
        CHECK(j["voices"][0]["id"] == "01a14675-dc30-778a-8d01-b5dead5a522a");
        CHECK(j["voices"][0]["slug"] == "gb_oliver_neutral");
        CHECK(j["voices"][0]["type"] == "preset");
        CHECK(j["voices"][0]["gender"] == "male");
        CHECK(j["voices"][1]["id"] == "custom_atc_pilot_7");
        CHECK(j["voices"][1]["slug"] == "");
        CHECK(j["voices"][1]["type"] == "custom");
        CHECK(j["voices"][1]["gender"] == "female");
        CHECK(j["voices"][1]["accent"] == "American");
        CHECK(j["voices"][2]["slug"] == "gb_jane_neutral");
        CHECK(j["voices"][2]["name"] == "Jane");
    }

    // 2. POST /api/preview requires CSRF.
    {
        auto r = cli.Post("/api/preview", json{{"voice_id", "gb_oliver_neutral"}, {"text", "Roger"}}.dump(),
                          "application/json");
        CHECK(r && r->status == 403);
    }

    // 3. POST /api/preview validates non-empty voice_id.
    {
        auto r = cli.Post("/api/preview", hdr, json{{"voice_id", ""}}.dump(), "application/json");
        CHECK(r && r->status == 400);
    }

    // 4. POST /api/preview returns audio/wav and forwards model/voice/text/expressiveness server-side.
    {
        json body = {
            {"voice_id", "custom_atc_pilot_7"},
            {"text", "United 412, cleared for takeoff runway 27 Left."},
            {"expressiveness", 2.5},
        };
        auto r = cli.Post("/api/preview", hdr, body.dump(), "application/json");
        CHECK(r && r->status == 200);
        CHECK(r->get_header_value("Content-Type").find("audio/wav") != std::string::npos);
        CHECK(r->body == mock_wav);

        std::lock_guard<std::mutex> lk(mock_mu);
        CHECK(last_speech_auth == "Bearer sk-voices-mock-key-4321");
        auto req_j = json::parse(last_speech_body);
        CHECK(req_j["voice_id"] == "custom_atc_pilot_7");
        CHECK(req_j["input"] == "United 412, cleared for takeoff runway 27 Left.");
        CHECK(req_j["response_format"] == "wav");
        CHECK(req_j["expressiveness"] == 2.5);
    }

    // 5. POST /api/config saves voice_mode, all 6 Game Slots, male/female pools, clean_pocket_text, and speech settings.
    const fs::path cfg_path = luaw::resolve_storage_paths(game_dir, opts.storage_env).config_path;
    {
        json body = {
            {"voice_mode", "slots"},
            {"clean_pocket_text", false},
            {"speech", {
                {"expressiveness", 3.2},
                {"pace", "fast"},
                {"insert_pauses", true},
                {"emergency_heuristics", true},
            }},
            {"voices", {
                {"george", "v_george"},
                {"michael", "v_michael"},
                {"bill_boerst", "v_bill"},
                {"eve", "v_eve"},
                {"mary", "v_mary"},
                {"jane", "v_jane"},
            }},
            {"voice_pools", {
                {"male", json::array({"gb_oliver_neutral", "en_paul_neutral", "gb_oliver_neutral"})},
                {"female", json::array({"custom_atc_pilot_7", "gb_jane_neutral"})},
            }},
        };
        auto r = cli.Post("/api/config", hdr, body.dump(), "application/json");
        CHECK(r && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == true);
        CHECK(j["voice_mode"] == "slots");
        CHECK(j["clean_pocket_text"] == false);
        CHECK(j["speech"]["expressiveness"] == 3.2);
        CHECK(j["speech"]["pace"] == "fast");
        CHECK(j["speech"]["insert_pauses"] == true);
        CHECK(j["speech"]["emergency_heuristics"] == true);
        CHECK(j["voices"]["george"] == "v_george");
        CHECK(j["voices"]["jane"] == "v_jane");
        CHECK(j["voice_pools"]["male"].size() == 2); // deduplicated
        CHECK(j["voice_pools"]["female"].size() == 2);

        // Verify valid mistral_voice.json v2 on disk (ready for DLL hot-reload).
        std::ifstream in(cfg_path);
        CHECK(in.good());
        auto disk_j = json::parse(in);
        CHECK(disk_j["schema_version"] == 2);
        CHECK(disk_j["voice_mode"] == "slots");
        CHECK(disk_j["clean_pocket_text"] == false);
        CHECK(disk_j["speech"]["pace"] == "fast");
        CHECK(disk_j["speech"]["insert_pauses"] == true);
        CHECK(disk_j["speech"]["emergency_heuristics"] == true);
        CHECK(disk_j["speech"]["expressiveness"] == 3.2);
        CHECK(disk_j["voices"]["bill_boerst"] == "v_bill");
        CHECK(disk_j["voice_pools"]["female"][0] == "custom_atc_pilot_7");
    }

    // 6. Invalid voice_mode or pace returns 400.
    {
        auto r1 = cli.Post("/api/config", hdr, json{{"voice_mode", "bogus"}}.dump(), "application/json");
        CHECK(r1 && r1->status == 400);
        auto r2 = cli.Post("/api/config", hdr, json{{"speech", {{"pace", "turbo"}}}}.dump(), "application/json");
        CHECK(r2 && r2->status == 400);
    }

    // 7. Invalid expressiveness on /api/preview returns 400.
    {
        auto r = cli.Post("/api/preview", hdr,
                          json{{"voice_id", "gb_oliver_neutral"}, {"expressiveness", "loud"}}.dump(),
                          "application/json");
        CHECK(r && r->status == 400);
    }

    // 8. Empty Game Slot on /api/config returns 400 instead of silently ignoring.
    {
        auto r = cli.Post("/api/config", hdr,
                          json{{"voices", {{"george", ""}}}}.dump(),
                          "application/json");
        CHECK(r && r->status == 400);
    }

    // 9. /api/preview applies configured text pipeline (pace=fast from step 5).
    {
        auto r = cli.Post("/api/preview", hdr,
                          json{{"voice_id", "gb_oliver_neutral"}, {"text", "United 412, hold short."}}.dump(),
                          "application/json");
        CHECK(r && r->status == 200);
        std::lock_guard<std::mutex> lk(mock_mu);
        auto req_j = json::parse(last_speech_body);
        CHECK(req_j["input"].get<std::string>().find("[pace=fast]") != std::string::npos);
    }

    // 9b. /api/preview honors unsaved model and speech overrides from the Test button.
    {
        json body = {
            {"model", "voxtral-custom-test-model"},
            {"voice_id", "gb_oliver_neutral"},
            {"text", "United 412, radio check."},
            {"speech", {
                {"pace", "slow"},
                {"expressiveness", 1.8},
            }},
        };
        auto r = cli.Post("/api/preview", hdr, body.dump(), "application/json");
        CHECK(r && r->status == 200);
        std::lock_guard<std::mutex> lk(mock_mu);
        auto req_j = json::parse(last_speech_body);
        CHECK(req_j["model"] == "voxtral-custom-test-model");
        CHECK(req_j["input"].get<std::string>().find("[pace=slow]") != std::string::npos);
        CHECK(req_j["expressiveness"] == 1.8);
    }

    // 10. Reset expressiveness back to null.
    {
        auto r = cli.Post("/api/config", hdr,
                          json{{"speech", {{"expressiveness", nullptr}}}}.dump(),
                          "application/json");
        CHECK(r && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["speech"]["expressiveness"].is_null());
    }

    mock_mistral.stop();
    if (mock_thread.joinable()) mock_thread.join();
    server.stop();
}

void test_cache_clear_config_and_logs() {
    TempDir tmp("cache_logs");
    const fs::path game_dir = tmp.path / "game";
    fs::create_directories(game_dir);

    std::string fake_cred = "sk-secret-active-key-987654";
    std::string fake_env_key = "customNonSkShadowedSecret42";
    luaw::CompanionOptions opts;
    opts.game_dir = game_dir;
    opts.storage_env = make_isolated_env(tmp);
    opts.disable_auto_detect = true;
    opts.auto_exit_timeout = std::chrono::seconds(30);
    opts.api_key_sources.read_credential = [&fake_cred]() { return fake_cred; };
    opts.api_key_sources.read_process_env = [&fake_env_key]() { return fake_env_key; };
    opts.api_key_sources.read_hkcu_env = []() { return std::string(); };
    opts.write_credential = [&fake_cred](const std::string &k) { fake_cred = k; return true; };
    opts.delete_credential = [&fake_cred]() { fake_cred.clear(); return true; };

    const luaw::StoragePaths paths = luaw::resolve_storage_paths(game_dir, opts.storage_env);
    fs::create_directories(paths.default_cache_dir);
    fs::create_directories(paths.log_dir);

    auto write_file = [](const fs::path &p, const std::string &data) {
        std::ofstream out(p, std::ios::binary | std::ios::trunc);
        out << data;
    };

    // Seed cache with two .pcm files and one non-.pcm file.
    write_file(paths.default_cache_dir / "a.pcm", std::string(120, 'A'));
    write_file(paths.default_cache_dir / "b.pcm", std::string(280, 'B'));
    write_file(paths.default_cache_dir / "keep.txt", "do not delete");

    luaw::CompanionServer server(opts);
    CHECK(server.start());

    httplib::Client cli("127.0.0.1", server.port());
    cli.set_read_timeout(10, 0);
    httplib::Headers hdr = {{"X-CSRF-Token", server.csrf_token()}};

    // 1. GET /api/status reports cache path, file count, bytes, max MB, and enabled flag.
    {
        auto r = cli.Get("/api/status");
        CHECK(r && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["cache_files"] == 2);
        CHECK(j["cache_bytes"] == 400);
        CHECK(j["cache_max_mb"] == 100);
        CHECK(j["cache_enabled"] == true);
        CHECK(!j["cache_dir"].get<std::string>().empty());
    }

    // 2. POST /api/config updates cache_enabled & cache_max_mb and rejects invalid values.
    {
        auto bad1 = cli.Post("/api/config", hdr, json{{"cache_enabled", "yes"}}.dump(), "application/json");
        CHECK(bad1 && bad1->status == 400);
        auto bad2 = cli.Post("/api/config", hdr, json{{"cache_max_mb", -5}}.dump(), "application/json");
        CHECK(bad2 && bad2->status == 400);
        auto bad3 = cli.Post("/api/config", hdr, json{{"cache_max_mb", "100"}}.dump(), "application/json");
        CHECK(bad3 && bad3->status == 400);

        auto ok = cli.Post("/api/config", hdr,
                           json{{"cache_enabled", false}, {"cache_max_mb", 250}}.dump(),
                           "application/json");
        CHECK(ok && ok->status == 200);
        auto j = json::parse(ok->body);
        CHECK(j["cache_enabled"] == false);
        CHECK(j["cache_max_mb"] == 250);

        auto st = cli.Get("/api/status");
        CHECK(st && st->status == 200);
        auto sj = json::parse(st->body);
        CHECK(sj["cache_enabled"] == false);
        CHECK(sj["cache_max_mb"] == 250);
    }

    // 3. POST /api/cache/clear requires CSRF.
    {
        auto r = cli.Post("/api/cache/clear", "{}", "application/json");
        CHECK(r && r->status == 403);
        CHECK(fs::exists(paths.default_cache_dir / "a.pcm"));
    }

    // 4. POST /api/cache/clear removes .pcm files, keeps non-.pcm files, and returns updated stats.
    {
        auto r = cli.Post("/api/cache/clear", hdr, "{}", "application/json");
        CHECK(r && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == true);
        CHECK(j["files_removed"] == 2);
        CHECK(j["bytes_removed"] == 400);
        CHECK(j["cache_files"] == 0);
        CHECK(j["cache_bytes"] == 0);
        CHECK(!fs::exists(paths.default_cache_dir / "a.pcm"));
        CHECK(!fs::exists(paths.default_cache_dir / "b.pcm"));
        CHECK(fs::exists(paths.default_cache_dir / "keep.txt"));
    }

    // 5. GET /api/logs when file does not exist returns empty cleanly.
    const fs::path log_file = paths.log_dir / "mistral_voice.log";
    {
        std::error_code ec;
        fs::remove(log_file, ec);
        auto r = cli.Get("/api/logs");
        CHECK(r && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == true);
        CHECK(j["exists"] == false);
        CHECK(j["lines"].is_array());
        CHECK(j["lines"].empty());
    }

    // 6. GET /api/logs?lines=4 returns only last 4 lines and redacts all secrets.
    {
        write_file(log_file,
                   "line 1 old entry\n"
                   "line 2 old entry\n"
                   "line 3 key=" + fake_cred + " shadowed=" + fake_env_key + "\n"
                   "line 4 Authorization: Bearer sk-another-secret-token-1111\n"
                   "line 5 payload={\"api_key\": \"sk-json-secret-2222\"}\n"
                   "line 6 env MISTRAL_API_KEY=sk-env-secret-3333 ok\n");

        auto r = cli.Get("/api/logs?lines=4");
        CHECK(r && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == true);
        CHECK(j["exists"] == true);
        CHECK(j["total_lines"] == 6);
        CHECK(j["returned_lines"] == 4);
        CHECK(j["lines"].size() == 4);

        const std::string text = j["text"].get<std::string>();
        CHECK(text.find("line 1") == std::string::npos);
        CHECK(text.find("line 2") == std::string::npos);
        CHECK(text.find("line 3") != std::string::npos);
        CHECK(text.find("line 6") != std::string::npos);
        CHECK(text.find(fake_cred) == std::string::npos);
        CHECK(text.find(fake_env_key) == std::string::npos);
        CHECK(text.find("sk-another-secret-token-1111") == std::string::npos);
        CHECK(text.find("sk-json-secret-2222") == std::string::npos);
        CHECK(text.find("sk-env-secret-3333") == std::string::npos);
        CHECK(text.find("REDACTED") != std::string::npos);
    }

    server.stop();
}

void test_ui_layout_and_model_override_preserved() {
    TempDir tmp("ui_layout");
    const fs::path game_dir = tmp.path / L"game";
    fs::create_directories(game_dir);

    std::ifstream html_in(COMPANION_INDEX_HTML_PATH, std::ios::binary);
    CHECK(html_in.good());
    const std::string raw_html((std::istreambuf_iterator<char>(html_in)),
                               std::istreambuf_iterator<char>());
    CHECK(!raw_html.empty());

    std::string fake_cred;
    luaw::CompanionOptions opts;
    opts.game_dir = game_dir;
    opts.storage_env = make_isolated_env(tmp);
    opts.disable_auto_detect = true;
    opts.index_html = raw_html;
    opts.auto_exit_timeout = std::chrono::seconds(30);
    opts.api_key_sources.read_credential = [&fake_cred]() { return fake_cred; };
    opts.api_key_sources.read_process_env = []() { return std::string(); };
    opts.api_key_sources.read_hkcu_env = []() { return std::string(); };
    opts.write_credential = [&fake_cred](const std::string &k) { fake_cred = k; return true; };
    opts.delete_credential = [&fake_cred]() { fake_cred.clear(); return true; };

    luaw::CompanionServer server(opts);
    CHECK(server.start());

    httplib::Client cli("127.0.0.1", server.port());
    httplib::Headers hdr = {{"X-CSRF-Token", server.csrf_token()}};

    auto root = cli.Get("/");
    CHECK(root && root->status == 200);
    const std::string &html = root->body;

    // 1. Header has no subtitle; Runtime Storage & Status is immediately after header, before Game Installation.
    const auto header_end = html.find("</header>");
    const auto runtime_pos = html.find("Runtime Storage &amp; Status");
    const auto game_install_pos = html.find("Game Installation");
    CHECK(header_end != std::string::npos);
    CHECK(html.find("Zero-Resident Companion App") == std::string::npos);
    CHECK(runtime_pos != std::string::npos);
    CHECK(game_install_pos != std::string::npos);
    CHECK(header_end < runtime_pos && runtime_pos < game_install_pos);

    // 2. Mistral API Key card has no model selector/input and no Show/Hide button, keeps expected buttons.
    CHECK(html.find("<h2>Mistral API Key</h2>") != std::string::npos);
    CHECK(html.find("Mistral API Key &amp; Model") == std::string::npos);
    CHECK(html.find("modelSelect") == std::string::npos);
    CHECK(html.find("modelInput") == std::string::npos);
    CHECK(html.find("toggleKeyBtn") == std::string::npos);
    CHECK(html.find("Save API Key") != std::string::npos);
    CHECK(html.find("Save API &amp; Model") == std::string::npos);
    CHECK(html.find("Test Connection") != std::string::npos);
    CHECK(html.find("Clear Key") != std::string::npos);

    // 3. Cache Management has no Control Synthesis Test block and no raw JSON key jargon.
    CHECK(html.find("<h2>Cache Management</h2>") != std::string::npos);
    CHECK(html.find("Control Synthesis Test") == std::string::npos);
    CHECK(html.find("testAudio") == std::string::npos);
    CHECK(html.find("runTestSynthBtn") == std::string::npos);
    CHECK(html.find("Enable audio cache") != std::string::npos);
    CHECK(html.find("Cache size limit (MB, 0 = unlimited):") != std::string::npos);
    CHECK(html.find("<code>cache_enabled</code>") == std::string::npos);
    CHECK(html.find("<code>cache_max_mb</code>") == std::string::npos);

    // 4. Logs summary shows only "Logs" without log filename.
    CHECK(html.find("<summary><span>Logs</span></summary>") != std::string::npos);
    CHECK(html.find("Logs &mdash;") == std::string::npos);

    // 5. Footer is completely removed.
    CHECK(html.find("<footer>") == std::string::npos);
    CHECK(html.find("Localhost only (127.0.0.1)") == std::string::npos);

    // 6. Voice Assignment Mode and 6 Game Slots are completely removed from UI.
    CHECK(html.find("Voice Assignment Mode") == std::string::npos);
    CHECK(html.find("name=\"voiceMode\"") == std::string::npos);
    CHECK(html.find("6 Game Slots") == std::string::npos);
    CHECK(html.find("slot_george") == std::string::npos);
    CHECK(html.find("slot_michael") == std::string::npos);
    CHECK(html.find("slot_bill_boerst") == std::string::npos);
    CHECK(html.find("slot_eve") == std::string::npos);
    CHECK(html.find("slot_mary") == std::string::npos);
    CHECK(html.find("slot_jane") == std::string::npos);
    CHECK(html.find("Voice Mode, Game Slots &amp; Pools") == std::string::npos);

    // 7. Voice Catalog & Pools has no separate chips block, no GUID row, and no manual Voice ID inputs.
    const auto catalog_pos = html.find("<h2>Mistral Voice Catalog &amp; Pools</h2>");
    const auto speech_pos = html.find("<h2>Speech Pacing &amp; Expressiveness</h2>");
    const auto cache_pos = html.find("<h2>Cache Management</h2>");
    CHECK(catalog_pos != std::string::npos);
    CHECK(speech_pos != std::string::npos);
    CHECK(cache_pos != std::string::npos);
    CHECK(catalog_pos < speech_pos && speech_pos < cache_pos);

    CHECK(html.find("id=\"poolSummary\"") != std::string::npos);
    CHECK(html.find("id=\"unavailableBar\"") != std::string::npos);
    CHECK(html.find("placeholder=\"Search voices...\"") != std::string::npos);
    CHECK(html.find("malePoolChips") == std::string::npos);
    CHECK(html.find("femalePoolChips") == std::string::npos);
    CHECK(html.find("poolsToast") == std::string::npos);
    CHECK(html.find("class=\"voice-id\"") == std::string::npos);
    CHECK(html.find("addMalePoolInput") == std::string::npos);
    CHECK(html.find("addMalePoolBtn") == std::string::npos);
    CHECK(html.find("addFemalePoolInput") == std::string::npos);
    CHECK(html.find("addFemalePoolBtn") == std::string::npos);
    CHECK(html.find("Add voice ID to male pool") == std::string::npos);
    CHECK(html.find("Add voice ID to female pool") == std::string::npos);
    CHECK(html.find("Refresh Voices") != std::string::npos);

    // 8. Speech Pacing & Expressiveness has no clean_pocket_text checkbox and uses user-friendly labels.
    CHECK(html.find("cleanPocketTextChk") == std::string::npos);
    CHECK(html.find("id=\"insertPausesChk\"") != std::string::npos);
    CHECK(html.find("id=\"emergencyHeuristicsChk\"") != std::string::npos);
    CHECK(html.find("<code>emergency_heuristics</code>") == std::string::npos);
    CHECK(html.find("<code>[pause]</code>") == std::string::npos);
    CHECK(html.find("hot-reload ready") == std::string::npos);
    CHECK(html.find("id=\"paceSelect\"") != std::string::npos);
    CHECK(html.find("id=\"exprEnabledChk\"") != std::string::npos);
    CHECK(html.find("id=\"exprRange\"") != std::string::npos);
    CHECK(html.find("id=\"exprNumber\"") != std::string::npos);
    CHECK(html.find("Save Speech Settings") != std::string::npos);
    CHECK(html.find("saveSpeechSettingsBtn") != std::string::npos);
    CHECK(html.find("saveVoiceSettingsBtn") == std::string::npos);

    // 9. Saving API key without 'model' preserves manual model override in mistral_voice.json.
    const fs::path cfg_path = luaw::resolve_storage_paths(game_dir, opts.storage_env).config_path;
    write_text_file(cfg_path, R"({"schema_version":2,"model":"dev-override-model","api_key":""})");
    {
        auto r = cli.Post("/api/config", hdr,
                          json{{"api_key", "sk-preserve-test-1234"}, {"api_key_storage", "credential_manager"}}.dump(),
                          "application/json");
        CHECK(r && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == true);
        CHECK(j["model"] == "dev-override-model");
        CHECK(fake_cred == "sk-preserve-test-1234");
    }

    // 10. Updating only voice_pools preserves legacy voice_mode="slots", voices, and clean_pocket_text=true.
    write_text_file(cfg_path, R"({"schema_version":2,"model":"voxtral-mini-tts-3-1","voice_mode":"slots","clean_pocket_text":true,"voices":{"george":"v_g","michael":"v_m","bill_boerst":"v_b","eve":"v_e","mary":"v_ma","jane":"v_j"},"voice_pools":{"male":["a"],"female":["b"]}})");
    {
        auto r = cli.Post("/api/config", hdr,
                          json{{"voice_pools", {{"male", json::array({"gb_oliver_neutral", "en_paul_neutral"})}, {"female", json::array({"gb_jane_neutral"})}}}}.dump(),
                          "application/json");
        CHECK(r && r->status == 200);
        auto j = json::parse(r->body);
        CHECK(j["ok"] == true);
        CHECK(j["voice_mode"] == "slots");
        CHECK(j["clean_pocket_text"] == true);
        CHECK(j["voices"]["george"] == "v_g");
        CHECK(j["voice_pools"]["male"].size() == 2);
        CHECK(j["voice_pools"]["female"].size() == 1);
    }

    server.stop();
}

} // namespace

int main() {
    test_steam_locator_vdf_and_acf();
    test_csrf_and_index_injection();
    test_manual_game_dir_and_full_dll_lifecycle();
    test_auto_exit_after_last_client_disconnects();
    test_explicit_shutdown();
    test_config_api_key_credential_manager_and_model();
    test_connection_endpoint_with_mock_mistral();
    test_voices_preview_and_config_pools_expressiveness();
    test_cache_clear_config_and_logs();
    test_ui_layout_and_model_override_preserved();

    if (g_failures > 0) {
        std::cerr << g_failures << " test check(s) failed.\n";
        return 1;
    }
    std::cout << "All companion tests passed!\n";
    return 0;
}
