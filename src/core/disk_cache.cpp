#include "core/disk_cache.hpp"

#include <cstdio>
#include <fstream>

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

} // namespace luaw
