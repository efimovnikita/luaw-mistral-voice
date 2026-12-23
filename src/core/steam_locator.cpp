#include "core/steam_locator.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace luaw {

namespace fs = std::filesystem;

namespace {

std::string to_lower_ascii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

std::string unescape_vdf_string(const std::string &raw) {
    std::string out;
    out.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] == '\\' && i + 1 < raw.size()) {
            char next = raw[i + 1];
            if (next == '\\' || next == '"') {
                out.push_back(next);
                ++i;
                continue;
            }
        }
        out.push_back(raw[i]);
    }
    return out;
}

// Extract consecutive key/value quoted string pairs on each line of a VDF/ACF file.
std::vector<std::pair<std::string, std::string>> extract_vdf_kv_pairs(const std::string &content) {
    std::vector<std::pair<std::string, std::string>> pairs;
    std::istringstream iss(content);
    std::string line;
    while (std::getline(iss, line)) {
        std::vector<std::string> tokens;
        size_t pos = 0;
        while (pos < line.size()) {
            while (pos < line.size() && std::isspace(static_cast<unsigned char>(line[pos]))) {
                ++pos;
            }
            if (pos >= line.size() || line[pos] != '"') {
                break;
            }
            ++pos; // skip opening quote
            std::string raw;
            while (pos < line.size()) {
                if (line[pos] == '\\' && pos + 1 < line.size()) {
                    raw.push_back(line[pos]);
                    raw.push_back(line[pos + 1]);
                    pos += 2;
                    continue;
                }
                if (line[pos] == '"') {
                    ++pos; // skip closing quote
                    break;
                }
                raw.push_back(line[pos]);
                ++pos;
            }
            tokens.push_back(unescape_vdf_string(raw));
            if (tokens.size() == 2) {
                break;
            }
        }
        if (tokens.size() == 2) {
            pairs.emplace_back(std::move(tokens[0]), std::move(tokens[1]));
        }
    }
    return pairs;
}

std::string read_file_utf8(const fs::path &p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) return "";
    return std::string((std::istreambuf_iterator<char>(in)),
                       std::istreambuf_iterator<char>());
}

std::optional<std::wstring> read_reg_string(HKEY root, const wchar_t *subkey, const wchar_t *value_name) {
    HKEY hkey = nullptr;
    if (RegOpenKeyExW(root, subkey, 0, KEY_READ, &hkey) != ERROR_SUCCESS) {
        return std::nullopt;
    }
    DWORD type = 0;
    DWORD bytes = 0;
    LONG rc = RegQueryValueExW(hkey, value_name, nullptr, &type, nullptr, &bytes);
    if (rc != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ) || bytes < sizeof(wchar_t)) {
        RegCloseKey(hkey);
        return std::nullopt;
    }
    std::wstring buf(bytes / sizeof(wchar_t), L'\0');
    rc = RegQueryValueExW(hkey, value_name, nullptr, &type,
                          reinterpret_cast<LPBYTE>(buf.data()), &bytes);
    RegCloseKey(hkey);
    if (rc != ERROR_SUCCESS) {
        return std::nullopt;
    }
    while (!buf.empty() && buf.back() == L'\0') {
        buf.pop_back();
    }
    if (buf.empty()) return std::nullopt;
    return buf;
}

bool is_numeric_string(const std::string &s) {
    if (s.empty()) return false;
    return std::all_of(s.begin(), s.end(), [](unsigned char c) {
        return std::isdigit(c) != 0;
    });
}

void add_unique_path(std::vector<fs::path> &out, const fs::path &p) {
    if (p.empty()) return;
    std::error_code ec;
    fs::path norm = p.lexically_normal();
    for (const auto &existing : out) {
        if (to_lower_ascii(existing.u8string()) == to_lower_ascii(norm.u8string())) {
            return;
        }
    }
    out.push_back(std::move(norm));
}

} // namespace

std::vector<fs::path> parse_library_folders_vdf(const std::string &content) {
    std::vector<fs::path> paths;
    const auto pairs = extract_vdf_kv_pairs(content);
    for (const auto &[k, v] : pairs) {
        std::string kl = to_lower_ascii(k);
        // Modern Steam format uses "path" inside numbered blocks; legacy uses numeric keys directly.
        if (kl == "path" && !v.empty()) {
            add_unique_path(paths, fs::u8path(v));
        } else if (is_numeric_string(k) && v.find(":\\") != std::string::npos) {
            add_unique_path(paths, fs::u8path(v));
        } else if (is_numeric_string(k) && v.find(":/") != std::string::npos) {
            add_unique_path(paths, fs::u8path(v));
        }
    }
    return paths;
}

std::optional<SteamAppInfo> parse_app_manifest_acf(const std::string &content) {
    SteamAppInfo info;
    const auto pairs = extract_vdf_kv_pairs(content);
    for (const auto &[k, v] : pairs) {
        std::string kl = to_lower_ascii(k);
        if (kl == "appid") {
            info.appid = v;
        } else if (kl == "name") {
            info.name = v;
        } else if (kl == "installdir") {
            info.installdir = v;
        }
    }
    if (info.installdir.empty() || info.name.empty()) {
        return std::nullopt;
    }
    return info;
}

std::optional<fs::path> find_game_in_library_folders(
    const std::vector<fs::path> &library_roots,
    const std::string &target_name) {
    const std::string needle = to_lower_ascii(target_name);
    for (const auto &lib_root : library_roots) {
        const fs::path steamapps = lib_root / L"steamapps";
        std::error_code ec;
        if (!fs::exists(steamapps, ec) || !fs::is_directory(steamapps, ec)) {
            continue;
        }
        for (const auto &entry : fs::directory_iterator(steamapps, ec)) {
            if (ec) break;
            std::error_code entry_ec;
            if (!entry.is_regular_file(entry_ec) || entry_ec) continue;
            const std::string fname = to_lower_ascii(entry.path().filename().u8string());
            if (fname.rfind("appmanifest_", 0) != 0 || fname.size() < 5 ||
                fname.substr(fname.size() - 4) != ".acf") {
                continue;
            }
            auto info = parse_app_manifest_acf(read_file_utf8(entry.path()));
            if (!info) continue;
            const std::string app_name_lower = to_lower_ascii(info->name);
            if (app_name_lower == needle || app_name_lower.find(needle) != std::string::npos) {
                fs::path game_dir = steamapps / L"common" / fs::u8path(info->installdir);
                if (fs::exists(game_dir, entry_ec) && fs::is_directory(game_dir, entry_ec)) {
                    return game_dir.lexically_normal();
                }
            }
        }
    }
    return std::nullopt;
}

std::optional<fs::path> detect_steam_install_dir() {
    if (auto p = read_reg_string(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath")) {
        return fs::path(*p).lexically_normal();
    }
    if (auto p = read_reg_string(HKEY_LOCAL_MACHINE,
                                 L"SOFTWARE\\WOW6432Node\\Valve\\Steam",
                                 L"InstallPath")) {
        return fs::path(*p).lexically_normal();
    }
    if (auto p = read_reg_string(HKEY_LOCAL_MACHINE,
                                 L"SOFTWARE\\Valve\\Steam",
                                 L"InstallPath")) {
        return fs::path(*p).lexically_normal();
    }
    return std::nullopt;
}

std::optional<fs::path> auto_detect_luaw_game_dir(const std::string &target_name) {
    auto steam_dir = detect_steam_install_dir();
    if (!steam_dir) {
        return std::nullopt;
    }

    std::vector<fs::path> libs;
    add_unique_path(libs, *steam_dir);

    std::error_code ec;
    const fs::path vdf_path = *steam_dir / L"steamapps" / L"libraryfolders.vdf";
    if (fs::exists(vdf_path, ec)) {
        auto parsed = parse_library_folders_vdf(read_file_utf8(vdf_path));
        for (const auto &p : parsed) {
            add_unique_path(libs, p);
        }
    }

    // Fallback location Steam sometimes uses
    const fs::path alt_vdf = *steam_dir / L"config" / L"libraryfolders.vdf";
    if (fs::exists(alt_vdf, ec)) {
        auto parsed = parse_library_folders_vdf(read_file_utf8(alt_vdf));
        for (const auto &p : parsed) {
            add_unique_path(libs, p);
        }
    }

    return find_game_in_library_folders(libs, target_name);
}

bool is_valid_game_dir(const fs::path &dir) {
    if (dir.empty()) return false;
    std::error_code ec;
    return fs::exists(dir, ec) && fs::is_directory(dir, ec) &&
           fs::exists(dir / kTargetDllName, ec) && fs::is_regular_file(dir / kTargetDllName, ec);
}

} // namespace luaw
