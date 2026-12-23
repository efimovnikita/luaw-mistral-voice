#pragma once

#include "core/config.hpp"

#include <cstdint>
#include <random>
#include <string>
#include <unordered_map>
#include <vector>

namespace luaw {

enum class VoiceGender {
    Male,
    Female,
};

// Map a game voice slot name to its gender pool.
// Known female slots: "eve", "mary", "jane".
// Known male slots: "george", "michael", "bill_boerst" (and unknown slots default to Male).
VoiceGender slot_gender(const std::string &slot);

// Extract and normalize an aviation callsign from an ATC phrase.
// Returns lowercase single-spaced callsign (e.g. "united 412", "lufthansa 804 heavy",
// "speedbird 12a", "november 4 2 8 bravo", "skyhawk 72a"), or "" if none is found.
std::string extract_callsign(const std::string &text);

// Check whether a voice_mode string is a supported mode ("callsign_pool" or "slots").
bool is_valid_voice_mode(const std::string &mode);

// Session-scoped Callsign Binding router backed by gender-partitioned shuffle bags.
class VoiceRouter {
public:
    VoiceRouter();
    explicit VoiceRouter(uint32_t seed);

    // Clear all session callsign bindings and shuffle bags.
    void reset();

    // Update the pools used for drawing voices. If pools changed, clears all bindings and bags.
    void sync_pools(const VoicePoolsConfig &pools);

    // Resolve the Mistral voice_id for a given Game Slot, phrase text, and config.
    std::string resolve_voice(const std::string &slot,
                              const std::string &text,
                              const MistralConfig &cfg);

    size_t binding_count() const { return callsign_bindings_.size(); }

private:
    std::string fallback_slot_voice(const std::string &slot, const MistralConfig &cfg) const;
    std::string draw_from_pool(VoiceGender gender, const VoicePoolsConfig &pools);
    std::string draw_from_bag(std::vector<std::string> &bag,
                              const std::vector<std::string> &pool);

    std::mt19937 rng_;
    VoicePoolsConfig active_pools_;
    bool pools_initialized_ = false;
    std::vector<std::string> male_bag_;
    std::vector<std::string> female_bag_;
    std::unordered_map<std::string, std::string> callsign_bindings_;
};

} // namespace luaw
