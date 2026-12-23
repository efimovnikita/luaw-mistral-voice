#pragma once

#include "core/config.hpp"

#include <string>

namespace luaw {

// Reverse Pocket TTS phonetic hacks so Mistral pronounces natural English words cleanly.
std::string clean_pocket_rewrites(std::string s);

// Case-insensitive whole-phrase check for urgent ATC keywords.
bool contains_emergency_keyword(const std::string &text);

// Apply optional Speech Pacing & Expressiveness tags ([pause], [pace=fast|slow], emergency heuristics).
std::string apply_speech_expressiveness(const std::string &cleaned_text,
                                        const SpeechConfig &speech);

// Full text preparation pipeline: optional clean_pocket_rewrites followed by Speech Pacing & Expressiveness.
std::string apply_text_pipeline(const std::string &text,
                                bool clean_pocket_text,
                                const SpeechConfig &speech);

} // namespace luaw
