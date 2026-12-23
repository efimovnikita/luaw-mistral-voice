#pragma once

#include <filesystem>
#include <string>
#include <unordered_map>

namespace luaw {

struct MistralConfig {
    std::string api_key;
    std::string model = "voxtral-mini-tts-2603";
    bool cache_enabled = true;
    bool clean_pocket_text = true;
    std::string cache_dir = "mistral_voice_cache";
    std::unordered_map<std::string, std::string> voices = {
        {"george",      "gb_oliver_neutral"},   // UK male
        {"michael",     "en_paul_neutral"},     // US male
        {"bill_boerst", "en_paul_cheerful"},    // US male (cheerful)
        {"eve",         "gb_jane_confident"},   // EN female (confident)
        {"mary",        "gb_oliver_confident"}, // UK male (confident)
        {"jane",        "gb_jane_neutral"},     // EN female
    };

    bool load_or_create(const std::filesystem::path &dir);
};

std::string read_env_api_key();
void log_line(const std::filesystem::path &dir, const std::string &msg);

} // namespace luaw
