#pragma once

#include <string>

namespace luaw {

// Reverse Pocket TTS phonetic hacks so Mistral pronounces natural English words cleanly.
std::string clean_pocket_rewrites(std::string s);

} // namespace luaw
