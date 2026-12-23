#include "core/voice_router.hpp"

#include <algorithm>
#include <cctype>
#include <string_view>
#include <unordered_set>

namespace luaw {

namespace {

std::string to_lower_ascii(std::string s) {
    for (char &c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

std::string trim_ascii(std::string_view sv) {
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front()))) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back()))) {
        sv.remove_suffix(1);
    }
    return std::string(sv);
}

bool is_word_alpha(const std::string &tok) {
    if (tok.empty()) return false;
    for (char c : tok) {
        if (!std::isalpha(static_cast<unsigned char>(c))) return false;
    }
    return true;
}

bool is_weight_class(const std::string &tok) {
    return tok == "heavy" || tok == "super";
}

bool is_nato_phonetic(const std::string &tok) {
    static const std::unordered_set<std::string> kPhonetic = {
        "alpha", "alfa", "bravo", "charlie", "delta", "echo", "foxtrot",
        "golf", "hotel", "india", "juliett", "juliet", "kilo", "lima",
        "mike", "november", "oscar", "papa", "quebec", "romeo", "sierra",
        "tango", "uniform", "victor", "whiskey", "xray", "yankee", "zulu",
    };
    return kPhonetic.count(tok) > 0;
}

bool is_excluded_prefix(const std::string &tok) {
    if (tok != "delta" && tok != "november" && is_nato_phonetic(tok)) {
        return true;
    }
    static const std::unordered_set<std::string> kExcluded = {
        "runway", "taxiway", "heading", "altitude", "flight", "level",
        "wind", "winds", "gust", "gusting", "visibility", "ceiling",
        "temperature", "dewpoint", "altimeter", "qnh", "squawk",
        "frequency", "contact", "monitor", "tower", "ground", "approach",
        "departure", "center", "atis", "information", "info", "climb",
        "descend", "maintain", "turn", "left", "right", "cross", "hold",
        "short", "line", "wait", "cleared", "ils", "rnav", "visual",
        "gate", "stand", "bay", "ramp", "spot", "terminal", "exit", "via",
        "expect", "reduce", "speed", "knots", "knot", "miles", "mile",
        "feet", "foot", "meters", "time", "zulu", "local", "report",
        "position", "over", "at", "to", "for", "on", "in", "of", "with",
        "and", "the", "by", "from", "number", "traffic", "caution",
        "wake", "turbulence", "advise", "you", "have", "has", "are", "is",
        "was", "be", "will", "would", "can", "could", "may", "your", "our",
        "my", "no", "not", "unable", "roger", "wilco", "affirm", "negative",
        "standby", "say", "again", "verify", "confirm", "request", "ready",
        "going", "around", "missed", "mayday", "pan", "emergency", "souls",
        "fuel", "minutes", "seconds", "hours", "one", "two", "three",
        "four", "five", "six", "seven", "eight", "nine", "zero", "niner",
        "tree", "fife", "decimal", "point", "plus", "minus", "degrees",
        "degree", "inches", "baro", "minimums", "decision", "rvr",
        "broken", "overcast", "scattered", "few", "clear", "sky", "clouds",
        "cloud", "light", "moderate", "heavy", "super", "severe", "above",
        "below", "between", "until", "after", "before", "behind",
        "following", "departing", "arriving", "landing", "takeoff",
        "intersection", "full", "length",
    };
    return kExcluded.count(tok) > 0;
}

bool is_two_word_airline(const std::string &w1, const std::string &w2) {
    static const std::unordered_set<std::string> kAirlines = {
        "air france", "air canada", "air china", "air india",
        "british airways", "virgin atlantic", "virgin america",
        "china eastern", "china southern", "korean air",
        "turkish airlines", "aer lingus", "singapore airlines",
        "copa airlines", "saudi arabian", "japan air",
        "american eagle", "sky west", "jet blue", "air transat",
    };
    return kAirlines.count(w1 + " " + w2) > 0;
}

// Match compact flight/tail number: 1-4 digits followed by 0-2 letters (e.g. "412", "12a", "72a", "182")
bool is_flight_number_token(const std::string &tok) {
    size_t i = 0;
    size_t digits = 0;
    while (i < tok.size() && std::isdigit(static_cast<unsigned char>(tok[i]))) {
        ++i;
        ++digits;
    }
    if (digits == 0 || digits > 4) return false;
    size_t letters = 0;
    while (i < tok.size() && std::isalpha(static_cast<unsigned char>(tok[i]))) {
        ++i;
        ++letters;
    }
    return i == tok.size() && letters <= 2;
}

bool is_single_digit_token(const std::string &tok) {
    return tok.size() == 1 && std::isdigit(static_cast<unsigned char>(tok[0]));
}

// Split a clause into lowercase alphanumeric tokens, stripping surrounding punctuation.
std::vector<std::string> tokenize_clause(std::string_view clause) {
    std::vector<std::string> tokens;
    std::string cur;
    for (char ch : clause) {
        unsigned char uch = static_cast<unsigned char>(ch);
        if (std::isalnum(uch)) {
            cur.push_back(static_cast<char>(std::tolower(uch)));
        } else if (!cur.empty()) {
            tokens.push_back(std::move(cur));
            cur.clear();
        }
    }
    if (!cur.empty()) {
        tokens.push_back(std::move(cur));
    }
    return tokens;
}

std::string join_tokens(const std::vector<std::string> &tokens, size_t start, size_t count) {
    std::string out;
    for (size_t i = 0; i < count; ++i) {
        if (i > 0) out.push_back(' ');
        out += tokens[start + i];
    }
    return out;
}

struct ParsedCallsign {
    std::string text;
    size_t end = 0;
};

// Try to parse a callsign starting at token index `pos`.
// Returns empty text if no valid callsign begins at `pos`.
ParsedCallsign parse_callsign_at(const std::vector<std::string> &tokens, size_t pos) {
    if (pos + 1 >= tokens.size()) return {};

    size_t prefix_len = 0;
    if (pos + 2 < tokens.size() && is_two_word_airline(tokens[pos], tokens[pos + 1])) {
        prefix_len = 2;
    } else if ((tokens[pos] == "n") ||
               (is_word_alpha(tokens[pos]) && tokens[pos].size() >= 2 && !is_excluded_prefix(tokens[pos]))) {
        prefix_len = 1;
    } else {
        return {};
    }

    size_t idx = pos + prefix_len;
    if (!is_flight_number_token(tokens[idx])) {
        return {};
    }

    size_t end = idx + 1;
    bool is_ga_tail_prefix = (prefix_len == 1) && (tokens[pos] == "november" || tokens[pos] == "n");
    if (is_single_digit_token(tokens[idx])) {
        // Spaced GA tail/flight digits like "November 4 2 8 Bravo"
        while (end < tokens.size() && (end - idx) < 5 && is_single_digit_token(tokens[end])) {
            ++end;
        }
    }
    if (is_single_digit_token(tokens[idx]) || is_ga_tail_prefix) {
        size_t phonetics = 0;
        while (end < tokens.size() && phonetics < 2 && is_nato_phonetic(tokens[end])) {
            ++end;
            ++phonetics;
        }
    }

    if (end < tokens.size() && is_weight_class(tokens[end])) {
        ++end;
    }

    return {join_tokens(tokens, pos, end - pos), end};
}

std::vector<std::string> split_clauses(std::string_view text) {
    std::vector<std::string> clauses;
    size_t start = 0;
    for (size_t i = 0; i <= text.size(); ++i) {
        if (i == text.size() || text[i] == ',' || text[i] == '.' || text[i] == ';' ||
            text[i] == '!' || text[i] == '?') {
            std::string part = trim_ascii(text.substr(start, i - start));
            if (!part.empty()) {
                clauses.push_back(std::move(part));
            }
            start = i + 1;
        }
    }
    return clauses;
}

} // namespace

VoiceGender slot_gender(const std::string &slot) {
    std::string lower = to_lower_ascii(slot);
    if (lower == "eve" || lower == "mary" || lower == "jane") {
        return VoiceGender::Female;
    }
    return VoiceGender::Male;
}

bool is_valid_voice_mode(const std::string &mode) {
    return mode == "callsign_pool" || mode == "slots";
}

std::string extract_callsign(const std::string &text) {
    auto clauses = split_clauses(text);
    if (clauses.empty()) return {};

    // 1. Prefer a callsign at the beginning of the first clause.
    {
        auto tokens = tokenize_clause(clauses.front());
        auto parsed = parse_callsign_at(tokens, 0);
        if (!parsed.text.empty()) return parsed.text;
    }

    // 2. Next check the beginning of the last clause (e.g. "Cleared to land runway 27L, United 412.")
    if (clauses.size() > 1) {
        auto tokens = tokenize_clause(clauses.back());
        auto parsed = parse_callsign_at(tokens, 0);
        if (!parsed.text.empty()) return parsed.text;
    }

    // 3. Finally scan forward in the last clause for the longest trailing callsign
    //    (e.g. "Hold short of runway 24L Air France 123" matches "air france 123", not "france 123").
    {
        auto tokens = tokenize_clause(clauses.back());
        for (size_t i = 0; i < tokens.size(); ++i) {
            auto parsed = parse_callsign_at(tokens, i);
            if (!parsed.text.empty() && parsed.end == tokens.size()) {
                return parsed.text;
            }
        }
    }

    return {};
}

VoiceRouter::VoiceRouter() : rng_(std::random_device{}()) {}

VoiceRouter::VoiceRouter(uint32_t seed) : rng_(seed) {}

void VoiceRouter::reset() {
    male_bag_.clear();
    female_bag_.clear();
    callsign_bindings_.clear();
}

bool VoiceRouter::sync_pools(const VoicePoolsConfig &pools) {
    if (!pools_initialized_) {
        active_pools_ = pools;
        pools_initialized_ = true;
        return false;
    }
    if (active_pools_ != pools) {
        active_pools_ = pools;
        reset();
        return true;
    }
    return false;
}

std::string VoiceRouter::fallback_slot_voice(const std::string &slot,
                                             const MistralConfig &cfg) const {
    auto it = cfg.voices.find(slot);
    if (it != cfg.voices.end() && !it->second.empty()) {
        return it->second;
    }
    return "en_paul_neutral";
}

std::string VoiceRouter::draw_from_bag(std::vector<std::string> &bag,
                                       const std::vector<std::string> &pool) {
    if (pool.empty()) return {};
    if (bag.empty()) {
        bag = pool;
        std::shuffle(bag.begin(), bag.end(), rng_);
    }
    std::string chosen = std::move(bag.back());
    bag.pop_back();
    return chosen;
}

std::string VoiceRouter::draw_from_pool(VoiceGender gender, const VoicePoolsConfig &pools) {
    const bool prefer_female = (gender == VoiceGender::Female);
    auto &primary_bag = prefer_female ? female_bag_ : male_bag_;
    const auto &primary_pool = prefer_female ? pools.female : pools.male;
    auto &fallback_bag = prefer_female ? male_bag_ : female_bag_;
    const auto &fallback_pool = prefer_female ? pools.male : pools.female;

    if (!primary_pool.empty()) {
        return draw_from_bag(primary_bag, primary_pool);
    }
    if (!fallback_pool.empty()) {
        return draw_from_bag(fallback_bag, fallback_pool);
    }
    return {};
}

std::string VoiceRouter::resolve_voice(const std::string &slot,
                                       const std::string &text,
                                       const MistralConfig &cfg) {
    sync_pools(cfg.voice_pools);

    if (cfg.voice_mode == "slots") {
        return fallback_slot_voice(slot, cfg);
    }

    std::string callsign = extract_callsign(text);
    if (callsign.empty()) {
        return fallback_slot_voice(slot, cfg);
    }

    auto it = callsign_bindings_.find(callsign);
    if (it != callsign_bindings_.end()) {
        return it->second;
    }

    std::string drawn = draw_from_pool(slot_gender(slot), cfg.voice_pools);
    if (drawn.empty()) {
        return fallback_slot_voice(slot, cfg);
    }

    callsign_bindings_.emplace(std::move(callsign), drawn);
    return drawn;
}

} // namespace luaw
