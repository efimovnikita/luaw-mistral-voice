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
    std::wstring buf(MAX_PATH, L'\0');
    for (;;) {
        DWORD len = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (len == 0) return {};
        if (len < buf.size()) {
            buf.resize(len);
            return fs::path(buf).parent_path();
        }
        if (buf.size() >= 32768) return {};
        buf.resize(buf.size() * 2);
    }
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

int wait_for_port_file(const fs::path &p, int max_wait_ms = 2000) {
    int waited = 0;
    while (waited <= max_wait_ms) {
        int port = read_port_file(p);
        if (port > 0) return port;
        Sleep(50);
        waited += 50;
    }
    return 0;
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
        int existing_port = wait_for_port_file(port_file);
        if (existing_port > 0) {
            open_url_in_browser("http://127.0.0.1:" + std::to_string(existing_port) + "/");
        }
        if (mutex) CloseHandle(mutex);
        return 0;
    }

    // Clear any stale port file before starting so concurrent launches wait for the new port.
    std::error_code ec;
    fs::remove(port_file, ec);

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

    fs::remove(port_file, ec);
    if (mutex) CloseHandle(mutex);
    return 0;
}
