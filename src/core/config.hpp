#pragma once

#include "core/credentials.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace luaw {

struct SpeechConfig {
    std::optional<double> expressiveness; // nullopt = omitted from API request
    std::string pace = "normal";          // "normal" | "fast" | "slow"
    bool insert_pauses = false;
    bool emergency_heuristics = false;
};

bool is_valid_pace(const std::string &pace);
double clamp_expressiveness(double value);
std::optional<double> normalize_expressiveness(const std::optional<double> &value);

struct VoicePoolsConfig {
    std::vector<std::string> male = {
        "gb_oliver_neutral",
        "en_paul_neutral",
        "en_paul_cheerful",
        "gb_oliver_confident",
    };
    std::vector<std::string> female = {
        "gb_jane_neutral",
        "gb_jane_confident",
    };

    bool operator==(const VoicePoolsConfig &other) const {
        return male == other.male && female == other.female;
    }
    bool operator!=(const VoicePoolsConfig &other) const {
        return !(*this == other);
    }
};

struct StoragePaths {
    std::filesystem::path config_path;
    std::filesystem::path config_dir;
    std::filesystem::path data_dir;
    std::filesystem::path log_dir;
    std::filesystem::path default_cache_dir;
    bool portable_mode = false;
};

struct StorageEnv {
    std::filesystem::path appdata_dir;      // override for %APPDATA% (empty = read real env)
    std::filesystem::path localappdata_dir; // override for %LOCALAPPDATA% (empty = read real env)
};

StoragePaths resolve_storage_paths(const std::filesystem::path &dll_dir,
                                   const StorageEnv &env = {});

struct MistralConfig {
    int schema_version = 2;
    std::string api_key;
    std::string model = "voxtral-mini-tts-3-1";
    std::string voice_mode = "callsign_pool";
    bool cache_enabled = true;
    int cache_max_mb = 100;
    std::string cache_dir; // empty = <data_dir>/cache
    bool clean_pocket_text = true;
    SpeechConfig speech;
    std::unordered_map<std::string, std::string> voices = {
        {"george",      "gb_oliver_neutral"},   // UK male
        {"michael",     "en_paul_neutral"},     // US male
        {"bill_boerst", "en_paul_cheerful"},    // US male (cheerful)
        {"eve",         "gb_jane_confident"},   // EN female (confident)
        {"mary",        "gb_oliver_confident"}, // UK male (confident)
        {"jane",        "gb_jane_neutral"},     // EN female
    };
    VoicePoolsConfig voice_pools;

    bool load_from_file(const std::filesystem::path &cfg_path,
                        const std::filesystem::path &log_dir,
                        const ApiKeySources &key_sources = {});
    bool load_or_create_at(const std::filesystem::path &cfg_path,
                           const std::filesystem::path &log_dir,
                           const ApiKeySources &key_sources = {});
    bool load_or_create(const std::filesystem::path &dir);
    bool save_to_file(const std::filesystem::path &cfg_path) const;

    std::filesystem::path resolve_cache_path(const StoragePaths &paths) const;
};

void log_line(const std::filesystem::path &dir, const std::string &msg);

} // namespace luaw
