#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace luaw {

inline constexpr const char *kModProductName = "LUAW Mistral Voice";

struct DllVersionInfo {
    bool has_version_info = false;
    std::string product_name;
    std::string file_version;
};

enum class DllStatus {
    GameDirNotFound,
    DllMissing,
    OriginalPocketTts,
    MistralVoiceActive,
    UpdateAvailable,
    OverwrittenBySteam,
    RestoredFromBak,
};

std::string dll_status_code(DllStatus status);
std::string dll_status_label(DllStatus status, const std::string &version = "");

struct DllInspectionResult {
    DllStatus status = DllStatus::GameDirNotFound;
    std::string status_code;
    std::string status_label;
    std::string installed_version;
    std::string installed_product_name;
    std::string installed_sha256;
    std::string payload_version;
    std::string payload_sha256;
    bool payload_available = false;
    bool backup_exists = false;
    std::string backup_sha256;
};

struct DllActionResult {
    bool ok = false;
    bool backup_updated = false;
    std::string message;
    DllInspectionResult inspection;
};

// Compute lowercase hex SHA-256 of a file using Windows BCrypt (no external deps).
std::optional<std::string> compute_file_sha256(const std::filesystem::path &path);

// Read Win32 VERSIONINFO (ProductName, FileVersion) without LoadLibrary.
DllVersionInfo read_dll_version_info(const std::filesystem::path &path);

// True if the VERSIONINFO ProductName identifies our mod DLL.
bool is_our_mod_dll(const DllVersionInfo &info);

// Inspect game_dir against payload_dll to determine the exact DLL status.
DllInspectionResult inspect_dll_status(const std::filesystem::path &game_dir,
                                       const std::filesystem::path &payload_dll);

// Copy payload_dll to game_dir via CopyFileW. Updates .bak ONLY if the current
// target DLL is NOT our mod DLL and (.bak missing or SHA-256 differs from target).
DllActionResult install_or_reapply_dll(const std::filesystem::path &game_dir,
                                       const std::filesystem::path &payload_dll);

// Restore target DLL from .bak via CopyFileW.
DllActionResult restore_original_dll(const std::filesystem::path &game_dir,
                                     const std::filesystem::path &payload_dll);

} // namespace luaw
