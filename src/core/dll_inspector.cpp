#include "core/dll_inspector.hpp"

#include "core/steam_locator.hpp"

#include <array>
#include <cstdio>
#include <fstream>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>

namespace luaw {

namespace fs = std::filesystem;

namespace {

std::string wide_to_utf8(const wchar_t *ws) {
    if (!ws || !*ws) return "";
    int needed = WideCharToMultiByte(CP_UTF8, 0, ws, -1, nullptr, 0, nullptr, nullptr);
    if (needed <= 1) return "";
    std::string out(static_cast<size_t>(needed - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws, -1, out.data(), needed, nullptr, nullptr);
    return out;
}

std::string win32_error_message(DWORD code) {
    wchar_t *buf = nullptr;
    DWORD len = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, code, MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US),
        reinterpret_cast<LPWSTR>(&buf), 0, nullptr);
    if (len == 0 || !buf) {
        return "Win32 error " + std::to_string(code);
    }
    std::string msg = wide_to_utf8(buf);
    LocalFree(buf);
    while (!msg.empty() && (msg.back() == '\r' || msg.back() == '\n' || msg.back() == ' ')) {
        msg.pop_back();
    }
    return msg;
}

std::string query_version_string(const void *ver_data,
                                 WORD lang,
                                 WORD codepage,
                                 const wchar_t *key) {
    wchar_t sub_block[128] = {};
    swprintf_s(sub_block, L"\\StringFileInfo\\%04x%04x\\%s", lang, codepage, key);
    wchar_t *value = nullptr;
    UINT value_len = 0;
    if (!VerQueryValueW(ver_data, sub_block, reinterpret_cast<LPVOID *>(&value), &value_len) ||
        !value || value_len == 0) {
        return "";
    }
    return wide_to_utf8(value);
}

std::string format_version_from_fixed_info(const VS_FIXEDFILEINFO *fi) {
    if (!fi) return "";
    unsigned maj = HIWORD(fi->dwFileVersionMS);
    unsigned min = LOWORD(fi->dwFileVersionMS);
    unsigned pat = HIWORD(fi->dwFileVersionLS);
    unsigned bld = LOWORD(fi->dwFileVersionLS);
    char buf[64] = {};
    if (bld == 0) {
        std::snprintf(buf, sizeof(buf), "%u.%u.%u", maj, min, pat);
    } else {
        std::snprintf(buf, sizeof(buf), "%u.%u.%u.%u", maj, min, pat, bld);
    }
    return buf;
}

std::string trim_trailing_dot_zero(const std::string &v) {
    // Turn "2.0.0.0" into "2.0.0" for cleaner UI display.
    if (v.size() > 2 && v.substr(v.size() - 2) == ".0") {
        // Count dots to ensure we only trim 4th component
        size_t dots = 0;
        for (char c : v) {
            if (c == '.') ++dots;
        }
        if (dots == 3) {
            return v.substr(0, v.size() - 2);
        }
    }
    return v;
}

std::optional<std::array<unsigned, 4>> parse_version_tuple(const std::string &v) {
    if (v.empty()) return std::nullopt;
    std::array<unsigned, 4> parts{0, 0, 0, 0};
    size_t part_idx = 0;
    size_t pos = 0;
    while (pos < v.size() && part_idx < 4) {
        if (v[pos] < '0' || v[pos] > '9') return std::nullopt;
        unsigned val = 0;
        while (pos < v.size() && v[pos] >= '0' && v[pos] <= '9') {
            val = val * 10 + static_cast<unsigned>(v[pos] - '0');
            ++pos;
        }
        parts[part_idx++] = val;
        if (pos == v.size()) break;
        if (v[pos] != '.') return std::nullopt;
        ++pos;
        if (pos == v.size()) return std::nullopt;
    }
    if (part_idx == 0) return std::nullopt;
    return parts;
}

// Returns <0 if a < b, 0 if a == b, >0 if a > b. nullopt if either cannot be parsed.
std::optional<int> compare_versions(const std::string &a, const std::string &b) {
    auto va = parse_version_tuple(a);
    auto vb = parse_version_tuple(b);
    if (!va || !vb) return std::nullopt;
    for (size_t i = 0; i < 4; ++i) {
        if ((*va)[i] < (*vb)[i]) return -1;
        if ((*va)[i] > (*vb)[i]) return 1;
    }
    return 0;
}

} // namespace

std::string dll_status_code(DllStatus status) {
    switch (status) {
        case DllStatus::GameDirNotFound:    return "game_dir_not_found";
        case DllStatus::DllMissing:         return "dll_missing";
        case DllStatus::OriginalPocketTts:  return "original_pocket_tts";
        case DllStatus::MistralVoiceActive: return "mistral_voice_active";
        case DllStatus::UpdateAvailable:    return "update_available";
        case DllStatus::OverwrittenBySteam: return "overwritten_by_steam";
        case DllStatus::RestoredFromBak:    return "restored_from_bak";
    }
    return "unknown";
}

std::string dll_status_label(DllStatus status, const std::string &version) {
    switch (status) {
        case DllStatus::GameDirNotFound:
            return "Game Directory Not Found";
        case DllStatus::DllMissing:
            return "DLL Missing";
        case DllStatus::OriginalPocketTts:
            return "Original Pocket TTS";
        case DllStatus::MistralVoiceActive:
            if (!version.empty()) {
                return "Mistral Voice Active (v" + trim_trailing_dot_zero(version) + ")";
            }
            return "Mistral Voice Active";
        case DllStatus::UpdateAvailable:
            if (!version.empty()) {
                return "Update Available (v" + trim_trailing_dot_zero(version) + ")";
            }
            return "Update Available";
        case DllStatus::OverwrittenBySteam:
            return "Overwritten by Steam (Re-apply needed)";
        case DllStatus::RestoredFromBak:
            return "Restored from .bak";
    }
    return "Unknown";
}

std::optional<std::string> compute_file_sha256(const fs::path &path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;

    BCRYPT_ALG_HANDLE alg = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) {
        return std::nullopt;
    }

    BCRYPT_HASH_HANDLE hash = nullptr;
    DWORD hash_len = 0;
    DWORD cb_data = 0;
    std::optional<std::string> result;

    if (BCryptGetProperty(alg, BCRYPT_HASH_LENGTH, reinterpret_cast<PUCHAR>(&hash_len),
                          sizeof(hash_len), &cb_data, 0) == 0 &&
        BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) == 0) {
        std::array<char, 65536> buf{};
        bool ok = true;
        while (in) {
            in.read(buf.data(), static_cast<std::streamsize>(buf.size()));
            std::streamsize n = in.gcount();
            if (n > 0) {
                if (BCryptHashData(hash, reinterpret_cast<PUCHAR>(buf.data()),
                                   static_cast<ULONG>(n), 0) != 0) {
                    ok = false;
                    break;
                }
            }
        }
        if (ok) {
            std::vector<UCHAR> digest(hash_len);
            if (BCryptFinishHash(hash, digest.data(), hash_len, 0) == 0) {
                static constexpr char kHex[] = "0123456789abcdef";
                std::string hex;
                hex.reserve(digest.size() * 2);
                for (UCHAR b : digest) {
                    hex.push_back(kHex[(b >> 4) & 0x0F]);
                    hex.push_back(kHex[b & 0x0F]);
                }
                result = std::move(hex);
            }
        }
    }

    if (hash) BCryptDestroyHash(hash);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    return result;
}

DllVersionInfo read_dll_version_info(const fs::path &path) {
    DllVersionInfo info;
    DWORD handle = 0;
    DWORD size = GetFileVersionInfoSizeW(path.c_str(), &handle);
    if (size == 0) {
        return info;
    }
    std::vector<BYTE> data(size);
    if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data())) {
        return info;
    }

    info.has_version_info = true;

    struct LangAndCodePage {
        WORD language;
        WORD code_page;
    };
    LangAndCodePage *trans = nullptr;
    UINT trans_bytes = 0;
    if (VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation",
                       reinterpret_cast<LPVOID *>(&trans), &trans_bytes) &&
        trans && trans_bytes >= sizeof(LangAndCodePage)) {
        info.product_name = query_version_string(data.data(), trans[0].language, trans[0].code_page,
                                                 L"ProductName");
        info.file_version = query_version_string(data.data(), trans[0].language, trans[0].code_page,
                                                 L"FileVersion");
    }

    // Fallback to neutral US English block if Translation table lookup yielded empty values.
    if (info.product_name.empty()) {
        info.product_name = query_version_string(data.data(), 0x0409, 0x04b0, L"ProductName");
    }
    if (info.file_version.empty()) {
        info.file_version = query_version_string(data.data(), 0x0409, 0x04b0, L"FileVersion");
    }

    if (info.file_version.empty()) {
        VS_FIXEDFILEINFO *fi = nullptr;
        UINT fi_len = 0;
        if (VerQueryValueW(data.data(), L"\\", reinterpret_cast<LPVOID *>(&fi), &fi_len) &&
            fi && fi_len >= sizeof(VS_FIXEDFILEINFO)) {
            info.file_version = format_version_from_fixed_info(fi);
        }
    }

    return info;
}

bool is_our_mod_dll(const DllVersionInfo &info) {
    return info.has_version_info && info.product_name == kModProductName;
}

DllInspectionResult inspect_dll_status(const fs::path &game_dir, const fs::path &payload_dll) {
    DllInspectionResult res;

    std::error_code ec;
    if (!payload_dll.empty() && fs::exists(payload_dll, ec) && fs::is_regular_file(payload_dll, ec)) {
        res.payload_available = true;
        auto pver = read_dll_version_info(payload_dll);
        res.payload_version = trim_trailing_dot_zero(pver.file_version);
        if (auto psha = compute_file_sha256(payload_dll)) {
            res.payload_sha256 = *psha;
        }
    }

    auto finalize = [&res](DllStatus s) -> DllInspectionResult {
        res.status = s;
        res.status_code = dll_status_code(s);
        std::string ver = (s == DllStatus::UpdateAvailable && !res.payload_version.empty())
                              ? res.payload_version
                              : res.installed_version;
        res.status_label = dll_status_label(s, ver);
        return res;
    };

    if (game_dir.empty() || !fs::exists(game_dir, ec) || !fs::is_directory(game_dir, ec)) {
        return finalize(DllStatus::GameDirNotFound);
    }

    const fs::path target = game_dir / kTargetDllName;
    const fs::path bak = game_dir / kBackupDllName;

    if (fs::exists(bak, ec) && fs::is_regular_file(bak, ec)) {
        res.backup_exists = true;
        if (auto bsha = compute_file_sha256(bak)) {
            res.backup_sha256 = *bsha;
        }
    }

    if (!fs::exists(target, ec) || !fs::is_regular_file(target, ec)) {
        return finalize(DllStatus::DllMissing);
    }

    auto tver = read_dll_version_info(target);
    res.installed_product_name = tver.product_name;
    res.installed_version = trim_trailing_dot_zero(tver.file_version);
    if (auto tsha = compute_file_sha256(target)) {
        res.installed_sha256 = *tsha;
    }

    if (is_our_mod_dll(tver)) {
        if (res.payload_available) {
            if (auto cmp = compare_versions(res.installed_version, res.payload_version)) {
                if (*cmp < 0) {
                    return finalize(DllStatus::UpdateAvailable);
                }
                if (*cmp > 0) {
                    // Installed mod is newer than payload/; keep Active rather than downgrading.
                    return finalize(DllStatus::MistralVoiceActive);
                }
            }
            if (!res.payload_sha256.empty() && !res.installed_sha256.empty() &&
                res.installed_sha256 != res.payload_sha256) {
                return finalize(DllStatus::UpdateAvailable);
            }
        }
        return finalize(DllStatus::MistralVoiceActive);
    }

    if (!res.backup_exists) {
        return finalize(DllStatus::OriginalPocketTts);
    }

    if (!res.installed_sha256.empty() && !res.backup_sha256.empty() &&
        res.installed_sha256 != res.backup_sha256) {
        return finalize(DllStatus::OverwrittenBySteam);
    }

    return finalize(DllStatus::RestoredFromBak);
}

DllActionResult install_or_reapply_dll(const fs::path &game_dir, const fs::path &payload_dll) {
    DllActionResult result;
    std::error_code ec;

    if (payload_dll.empty() || !fs::exists(payload_dll, ec) || !fs::is_regular_file(payload_dll, ec)) {
        result.message = "Payload DLL not found: " + payload_dll.u8string();
        result.inspection = inspect_dll_status(game_dir, payload_dll);
        return result;
    }

    if (game_dir.empty() || !fs::exists(game_dir, ec) || !fs::is_directory(game_dir, ec)) {
        result.message = "Game directory does not exist: " + game_dir.u8string();
        result.inspection = inspect_dll_status(game_dir, payload_dll);
        return result;
    }

    const fs::path target = game_dir / kTargetDllName;
    const fs::path bak = game_dir / kBackupDllName;

    // Backup protection: NEVER overwrite .bak with our mod DLL.
    // Update .bak only if current target exists, is NOT our mod DLL,
    // and (.bak does not exist OR its SHA-256 differs from target).
    if (fs::exists(target, ec) && fs::is_regular_file(target, ec)) {
        const auto target_ver = read_dll_version_info(target);
        if (!is_our_mod_dll(target_ver)) {
            bool need_backup = !fs::exists(bak, ec);
            if (!need_backup) {
                auto target_sha = compute_file_sha256(target);
                auto bak_sha = compute_file_sha256(bak);
                if (!target_sha || !bak_sha || *target_sha != *bak_sha) {
                    need_backup = true;
                }
            }
            if (need_backup) {
                if (!CopyFileW(target.c_str(), bak.c_str(), FALSE)) {
                    DWORD err = GetLastError();
                    result.message = "Failed to create/update backup (.bak): " + win32_error_message(err);
                    result.inspection = inspect_dll_status(game_dir, payload_dll);
                    return result;
                }
                result.backup_updated = true;
            }
        }
    }

    if (!CopyFileW(payload_dll.c_str(), target.c_str(), FALSE)) {
        DWORD err = GetLastError();
        result.message = "Failed to copy mod DLL (is Line Up and Wait closed?): " + win32_error_message(err);
        result.inspection = inspect_dll_status(game_dir, payload_dll);
        return result;
    }

    result.ok = true;
    result.inspection = inspect_dll_status(game_dir, payload_dll);
    result.message = result.backup_updated
                         ? "Mod DLL installed and original backup (.bak) updated."
                         : "Mod DLL installed/re-applied.";
    return result;
}

DllActionResult restore_original_dll(const fs::path &game_dir, const fs::path &payload_dll) {
    DllActionResult result;
    std::error_code ec;

    if (game_dir.empty() || !fs::exists(game_dir, ec) || !fs::is_directory(game_dir, ec)) {
        result.message = "Game directory does not exist: " + game_dir.u8string();
        result.inspection = inspect_dll_status(game_dir, payload_dll);
        return result;
    }

    const fs::path target = game_dir / kTargetDllName;
    const fs::path bak = game_dir / kBackupDllName;

    if (!fs::exists(bak, ec) || !fs::is_regular_file(bak, ec)) {
        result.message = "Backup file (.bak) not found in game directory.";
        result.inspection = inspect_dll_status(game_dir, payload_dll);
        return result;
    }

    const auto bak_ver = read_dll_version_info(bak);
    if (is_our_mod_dll(bak_ver)) {
        result.message = "Backup file (.bak) appears to be a mod DLL; refusing to restore.";
        result.inspection = inspect_dll_status(game_dir, payload_dll);
        return result;
    }

    if (!CopyFileW(bak.c_str(), target.c_str(), FALSE)) {
        DWORD err = GetLastError();
        result.message = "Failed to restore original DLL (is Line Up and Wait closed?): " + win32_error_message(err);
        result.inspection = inspect_dll_status(game_dir, payload_dll);
        return result;
    }

    result.ok = true;
    result.inspection = inspect_dll_status(game_dir, payload_dll);
    result.message = "Original Pocket TTS DLL restored from .bak.";
    return result;
}

} // namespace luaw
