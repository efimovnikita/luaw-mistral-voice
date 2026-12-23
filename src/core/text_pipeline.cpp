#include "core/text_pipeline.hpp"
#include "core/voice_router.hpp"

#include <cctype>
#include <cstring>
#include <utility>

namespace luaw {

std::string clean_pocket_rewrites(std::string s) {
    static const std::pair<const char *, const char *> replacements[] = {
        {"Boysee", "Boise"},
        {"Luft-hansa", "Lufthansa"},
        {"Kwantas", "Qantas"},
        {"Volahris", "Volaris"},
        {"Con-tour", "Contour"},
        {"Kah-tar", "Qatar"},
        {"Kuh-reer", "Career"},
        {"Alleejiant", "Allegiant"},
        {"re-routed", "rerouted"},
        {"clozed", "closed"},
        {"un-able", "unable"},
        {"Un-able", "Unable"},
        {"O Hair", "O'Hare"},
        {"Teeter-burrow", "Teterboro"},
        {"Signuhcher", "Signature"},
        {"Pillahtus", "Pilatus"},
        {"Tune air", "Tunair"},
        {"Alja-REE", "Algerie"},
        {"Skip-holl", "Schiphol"},
        {"Albu-kerkee", "Albuquerque"},
    };
    for (const auto &[from, to] : replacements) {
        size_t pos = 0;
        size_t flen = std::strlen(from);
        size_t tlen = std::strlen(to);
        while ((pos = s.find(from, pos)) != std::string::npos) {
            s.replace(pos, flen, to);
            pos += tlen;
        }
    }
    return s;
}

namespace {

bool is_word_char(unsigned char c) {
    return std::isalnum(c) != 0;
}

char to_lower_ascii(unsigned char c) {
    return static_cast<char>(std::tolower(c));
}

bool matches_keyword_ci(const std::string &text, const char *keyword) {
    const size_t klen = std::strlen(keyword);
    if (klen == 0 || text.size() < klen) return false;
    for (size_t i = 0; i + klen <= text.size(); ++i) {
        if (i > 0 && is_word_char(static_cast<unsigned char>(text[i - 1]))) {
            continue;
        }
        bool match = true;
        for (size_t j = 0; j < klen; ++j) {
            if (to_lower_ascii(static_cast<unsigned char>(text[i + j])) !=
                to_lower_ascii(static_cast<unsigned char>(keyword[j]))) {
                match = false;
                break;
            }
        }
        if (!match) continue;
        const size_t end = i + klen;
        if (end < text.size() && is_word_char(static_cast<unsigned char>(text[end]))) {
            continue;
        }
        return true;
    }
    return false;
}

bool starts_with_pause_tag(const std::string &text, size_t pos) {
    constexpr const char *kPauseTag = "[pause]";
    constexpr size_t kPauseLen = 7;
    return text.compare(pos, kPauseLen, kPauseTag) == 0;
}

// Find the end offset in `text` of a normalized callsign prefix (allowing repeated whitespace).
size_t find_leading_callsign_end(const std::string &text, const std::string &norm_callsign) {
    if (norm_callsign.empty()) return 0;
    size_t ti = 0;
    while (ti < text.size() && std::isspace(static_cast<unsigned char>(text[ti]))) {
        ++ti;
    }
    size_t ci = 0;
    while (ci < norm_callsign.size() && ti < text.size()) {
        if (norm_callsign[ci] == ' ') {
            if (!std::isspace(static_cast<unsigned char>(text[ti]))) return 0;
            while (ti < text.size() && std::isspace(static_cast<unsigned char>(text[ti]))) {
                ++ti;
            }
            ++ci;
            continue;
        }
        if (to_lower_ascii(static_cast<unsigned char>(text[ti])) != norm_callsign[ci]) {
            return 0;
        }
        ++ti;
        ++ci;
    }
    if (ci != norm_callsign.size()) return 0;
    return ti;
}

std::string insert_pauses_in_text(const std::string &text) {
    if (text.empty()) return text;

    std::string out = text;

    // 1. Insert [pause] after a leading callsign when not already followed by punctuation/tag.
    std::string cs = extract_callsign(out);
    if (!cs.empty()) {
        size_t cs_end = find_leading_callsign_end(out, cs);
        if (cs_end > 0 && cs_end < out.size() &&
            std::isspace(static_cast<unsigned char>(out[cs_end]))) {
            size_t next = cs_end;
            while (next < out.size() && std::isspace(static_cast<unsigned char>(out[next]))) {
                ++next;
            }
            if (next < out.size() &&
                out[next] != ',' && out[next] != ';' &&
                !starts_with_pause_tag(out, next)) {
                out.insert(next, "[pause] ");
            }
        }
    }

    // 2. Insert [pause] after clause separators (", " / "; ") followed by more text.
    std::string result;
    result.reserve(out.size() + 32);
    for (size_t i = 0; i < out.size(); ++i) {
        char ch = out[i];
        result.push_back(ch);
        if ((ch == ',' || ch == ';') && i + 1 < out.size() &&
            std::isspace(static_cast<unsigned char>(out[i + 1]))) {
            size_t next = i + 1;
            while (next < out.size() && std::isspace(static_cast<unsigned char>(out[next]))) {
                result.push_back(out[next]);
                ++next;
            }
            i = next - 1;
            if (next < out.size() && !starts_with_pause_tag(out, next)) {
                result.append("[pause] ");
            }
        }
    }
    return result;
}

} // namespace

bool contains_emergency_keyword(const std::string &text) {
    static const char *kKeywords[] = {
        "going around",
        "mayday",
        "pan-pan",
        "unable",
    };
    for (const char *kw : kKeywords) {
        if (matches_keyword_ci(text, kw)) {
            return true;
        }
    }
    return false;
}

std::string apply_speech_expressiveness(const std::string &cleaned_text,
                                        const SpeechConfig &speech) {
    if (cleaned_text.empty()) return cleaned_text;

    std::string out = speech.insert_pauses ? insert_pauses_in_text(cleaned_text) : cleaned_text;

    std::string pace = is_valid_pace(speech.pace) ? speech.pace : "normal";
    if (speech.emergency_heuristics && contains_emergency_keyword(cleaned_text)) {
        pace = "fast";
    }

    if (pace == "fast") {
        out = "[pace=fast] " + out;
    } else if (pace == "slow") {
        out = "[pace=slow] " + out;
    }

    return out;
}

std::string apply_text_pipeline(const std::string &text,
                                bool clean_pocket_text,
                                const SpeechConfig &speech) {
    std::string cleaned = clean_pocket_text ? clean_pocket_rewrites(text) : text;
    return apply_speech_expressiveness(cleaned, speech);
}

} // namespace luaw
