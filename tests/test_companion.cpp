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

} // namespace

int main() {
    test_steam_locator_vdf_and_acf();
    test_csrf_and_index_injection();
    test_manual_game_dir_and_full_dll_lifecycle();
    test_auto_exit_after_last_client_disconnects();
    test_explicit_shutdown();

    if (g_failures > 0) {
        std::cerr << g_failures << " test check(s) failed.\n";
        return 1;
    }
    std::cout << "All companion tests passed!\n";
    return 0;
}
