#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace luaw {

// 128-bit dual FNV-1a hash formatted as 32 lowercase hex characters.
std::string fnv1a_hex(const std::string &s);

// Format expressiveness for inclusion in cache keys (empty string when nullopt/non-finite).
std::string format_expressiveness_key(const std::optional<double> &expressiveness);

// Build collision-free cache key input: model|voice_id|expressiveness|final_text.
std::string build_cache_key(const std::string &model,
                            const std::string &voice_id,
                            const std::optional<double> &expressiveness,
                            const std::string &final_text);

bool read_cache_pcm(const std::filesystem::path &file, std::vector<uint8_t> &pcm_out);
bool write_cache_pcm(const std::filesystem::path &file, const std::vector<uint8_t> &pcm);
bool touch_cache_file(const std::filesystem::path &file);

struct CachePruneResult {
    size_t files_removed = 0;
    uint64_t bytes_removed = 0;
    uint64_t bytes_remaining = 0;
};

// Remove oldest .pcm files by last_write_time until total size <= ~85% of max_bytes.
// If max_bytes == 0, pruning is disabled and nothing is removed.
CachePruneResult prune_cache_lru(const std::filesystem::path &cache_dir,
                                 uint64_t max_bytes);

} // namespace luaw
