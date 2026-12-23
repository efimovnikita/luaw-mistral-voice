#include "core/disk_cache.hpp"
#include "core/config.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <vector>

namespace fs = std::filesystem;

namespace luaw {

std::string fnv1a_hex(const std::string &s) {
    uint64_t h1 = 14695981039346656037ULL;
    uint64_t h2 = 1099511628211ULL ^ 0x9e3779b97f4a7c15ULL;
    for (unsigned char c : s) {
        h1 ^= c;
        h1 *= 1099511628211ULL;
        h2 ^= (c + 0x55U);
        h2 *= 1099511628211ULL;
    }
    char buf[33];
    std::snprintf(buf, sizeof(buf), "%016llx%016llx",
                  static_cast<unsigned long long>(h1),
                  static_cast<unsigned long long>(h2));
    return std::string(buf);
}

std::string format_expressiveness_key(const std::optional<double> &expressiveness) {
    if (!expressiveness.has_value() || !std::isfinite(*expressiveness)) {
        return "";
    }
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.2f", clamp_expressiveness(*expressiveness));
    return std::string(buf);
}

std::string build_cache_key(const std::string &model,
                            const std::string &voice_id,
                            const std::optional<double> &expressiveness,
                            const std::string &final_text) {
    return model + "|" + voice_id + "|" + format_expressiveness_key(expressiveness) + "|" + final_text;
}

bool read_cache_pcm(const fs::path &file, std::vector<uint8_t> &pcm_out) {
    std::ifstream cf(file, std::ios::binary);
    if (!cf) return false;
    cf.seekg(0, std::ios::end);
    auto sz = cf.tellg();
    if (sz <= 0) return false;
    pcm_out.resize(static_cast<size_t>(sz));
    cf.seekg(0, std::ios::beg);
    cf.read(reinterpret_cast<char *>(pcm_out.data()), sz);
    return static_cast<bool>(cf);
}

bool write_cache_pcm(const fs::path &file, const std::vector<uint8_t> &pcm) {
    try {
        fs::path tmp = file;
        tmp += ".tmp";
        std::ofstream out(tmp, std::ios::binary);
        if (!out) return false;
        out.write(reinterpret_cast<const char *>(pcm.data()), static_cast<std::streamsize>(pcm.size()));
        out.close();
        if (!out) {
            std::error_code ec;
            fs::remove(tmp, ec);
            return false;
        }
        std::error_code ec;
        fs::rename(tmp, file, ec);
        if (ec) {
            fs::remove(tmp, ec);
            return false;
        }
        return true;
    } catch (...) {
        return false;
    }
}

bool touch_cache_file(const fs::path &file) {
    std::error_code ec;
    fs::last_write_time(file, fs::file_time_type::clock::now(), ec);
    return !ec;
}

CachePruneResult prune_cache_lru(const fs::path &cache_dir, uint64_t max_bytes) {
    CachePruneResult result;
    if (max_bytes == 0 || cache_dir.empty()) {
        return result;
    }

    std::error_code ec;
    if (!fs::is_directory(cache_dir, ec) || ec) {
        return result;
    }

    struct Entry {
        fs::path path;
        uint64_t size = 0;
        fs::file_time_type mtime{};
    };

    std::vector<Entry> entries;
    uint64_t total_bytes = 0;

    for (const auto &de : fs::directory_iterator(cache_dir, ec)) {
        if (ec) break;
        std::error_code item_ec;
        if (!de.is_regular_file(item_ec) || item_ec) continue;
        if (de.path().extension() != ".pcm") continue;
        uint64_t sz = de.file_size(item_ec);
        if (item_ec) continue;
        auto mtime = de.last_write_time(item_ec);
        if (item_ec) continue;
        entries.push_back(Entry{de.path(), sz, mtime});
        total_bytes += sz;
    }

    result.bytes_remaining = total_bytes;
    if (total_bytes <= max_bytes) {
        return result;
    }

    const uint64_t target_bytes = (max_bytes * 85ULL) / 100ULL;

    std::sort(entries.begin(), entries.end(), [](const Entry &a, const Entry &b) {
        if (a.mtime != b.mtime) return a.mtime < b.mtime;
        return a.path < b.path;
    });

    for (const auto &e : entries) {
        if (total_bytes <= target_bytes) break;
        std::error_code rm_ec;
        if (fs::remove(e.path, rm_ec) && !rm_ec) {
            total_bytes -= e.size;
            ++result.files_removed;
            result.bytes_removed += e.size;
        }
    }

    result.bytes_remaining = total_bytes;
    return result;
}

} // namespace luaw
