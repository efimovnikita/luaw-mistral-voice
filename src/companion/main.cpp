#include "companion/api_routes.hpp"
#include "core/config.hpp"
#include "core/steam_locator.hpp"
#include "embedded_index.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;

namespace {

constexpr const wchar_t *kSingleInstanceMutexName = L"Local\\LUAW_Mistral_Voice_Companion";

fs::path get_exe_dir() {
    wchar_t buf[MAX_PATH] = {};
    DWORD len = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) return {};
    return fs::path(buf).parent_path();
}

fs::path get_port_file_path() {
    auto paths = luaw::resolve_storage_paths({});
    return paths.data_dir / L"ui.port";
}

int read_port_file(const fs::path &p) {
    std::ifstream in(p);
    if (!in) return 0;
    int port = 0;
    in >> port;
    if (port <= 0 || port > 65535) return 0;
    return port;
}

void write_port_file(const fs::path &p, int port) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::ofstream out(p, std::ios::trunc);
    if (out) {
        out << port;
    }
}

void open_url_in_browser(const std::string &url) {
    int needed = MultiByteToWideChar(CP_UTF8, 0, url.c_str(), -1, nullptr, 0);
    if (needed <= 1) return;
    std::wstring wurl(static_cast<size_t>(needed - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, url.c_str(), -1, wurl.data(), needed);
    ShellExecuteW(nullptr, L"open", wurl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    HANDLE mutex = CreateMutexW(nullptr, TRUE, kSingleInstanceMutexName);
    const DWORD last_err = GetLastError();
    const fs::path port_file = get_port_file_path();

    if (last_err == ERROR_ALREADY_EXISTS) {
        int existing_port = read_port_file(port_file);
        if (existing_port > 0) {
            open_url_in_browser("http://127.0.0.1:" + std::to_string(existing_port) + "/");
        }
        if (mutex) CloseHandle(mutex);
        return 0;
    }

    const fs::path exe_dir = get_exe_dir();
    luaw::CompanionOptions opts;
    opts.payload_dll = exe_dir / L"payload" / luaw::kTargetDllName;
    opts.index_html = luaw::kEmbeddedIndexHtml;
    opts.auto_exit_timeout = std::chrono::seconds(7);

    luaw::CompanionServer server(std::move(opts));
    if (!server.start()) {
        MessageBoxW(nullptr,
                    L"Failed to start local HTTP server on 127.0.0.1.",
                    L"LUAW Mistral Voice",
                    MB_ICONERROR | MB_OK);
        if (mutex) CloseHandle(mutex);
        return 1;
    }

    write_port_file(port_file, server.port());
    open_url_in_browser(server.url());

    server.wait_for_exit();

    std::error_code ec;
    fs::remove(port_file, ec);
    if (mutex) CloseHandle(mutex);
    return 0;
}
