#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace luaw {

// 128-bit dual FNV-1a hash formatted as 32 lowercase hex characters.
std::string fnv1a_hex(const std::string &s);

bool read_cache_pcm(const std::filesystem::path &file, std::vector<uint8_t> &pcm_out);
bool write_cache_pcm(const std::filesystem::path &file, const std::vector<uint8_t> &pcm);

} // namespace luaw
