#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace luaw {

inline constexpr const wchar_t *kTargetDllName =
    L"libluawvoice.windows.template_release.x86_64.dll";
inline constexpr const wchar_t *kBackupDllName =
    L"libluawvoice.windows.template_release.x86_64.dll.bak";

struct SteamAppInfo {
    std::string appid;
    std::string name;
    std::string installdir;
};

// Parse Steam libraryfolders.vdf content and return library root paths.
std::vector<std::filesystem::path> parse_library_folders_vdf(const std::string &content);

// Parse a Steam appmanifest_*.acf file and extract appid, name, and installdir.
std::optional<SteamAppInfo> parse_app_manifest_acf(const std::string &content);

// Search provided Steam library root directories for the game folder matching target_name
// (case-insensitive substring/exact match against appmanifest name).
std::optional<std::filesystem::path> find_game_in_library_folders(
    const std::vector<std::filesystem::path> &library_roots,
    const std::string &target_name = "Line Up and Wait");

// Query Windows Registry for the Steam installation directory.
std::optional<std::filesystem::path> detect_steam_install_dir();

// Full auto-detection via Registry + libraryfolders.vdf + appmanifest_*.acf.
std::optional<std::filesystem::path> auto_detect_luaw_game_dir(
    const std::string &target_name = "Line Up and Wait");

// True if dir exists and contains the target GDExtension DLL (or a recognizable game directory).
bool is_valid_game_dir(const std::filesystem::path &dir);

} // namespace luaw
