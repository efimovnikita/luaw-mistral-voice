#include "core/config.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <nlohmann/json.hpp>

#include <chrono>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <mutex>

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace luaw {

namespace {

std::mutex g_log_mutex;

void trim_trailing(std::string &s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\r' || s.back() == '\n')) {
        s.pop_back();
    }
}

} // namespace

void log_line(const fs::path &dir, const std::string &msg) {
    std::lock_guard<std::mutex> lk(g_log_mutex);
    try {
        auto now = std::chrono::system_clock::now();
        std::time_t tt = std::chrono::system_clock::to_time_t(now);
        std::tm tm_val{};
        localtime_s(&tm_val, &tt);
        std::ofstream f(dir / L"mistral_voice.log", std::ios::app);
        if (f) {
            f << std::put_time(&tm_val, "%Y-%m-%d %H:%M:%S") << " " << msg << "\n";
        }
    } catch (...) {
    }
}

std::string read_env_api_key() {
    char buf[512]{};
    DWORD n = GetEnvironmentVariableA("MISTRAL_API_KEY", buf, sizeof(buf));
    if (n > 0 && n < sizeof(buf)) {
        std::string s(buf, n);
        trim_trailing(s);
        if (!s.empty()) return s;
    }
    // Fallback: HKCU\Environment (in case Steam didn't inherit refreshed user env)
    HKEY hKey = nullptr;
    if (RegOpenKeyExA(HKEY_CURRENT_USER, "Environment", 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        DWORD type = 0;
        DWORD sz = sizeof(buf);
        if (RegQueryValueExA(hKey, "MISTRAL_API_KEY", nullptr, &type, reinterpret_cast<LPBYTE>(buf), &sz) == ERROR_SUCCESS) {
            RegCloseKey(hKey);
            if (sz > 0) {
                std::string s(buf, strnlen(buf, sz));
                trim_trailing(s);
                if (!s.empty()) return s;
            }
        } else {
            RegCloseKey(hKey);
        }
    }
    return "";
}

bool MistralConfig::load_or_create(const fs::path &dir) {
    fs::path cfg_path = dir / L"mistral_voice.json";
    bool ok = true;
    if (!fs::exists(cfg_path)) {
        json j;
        j["api_key"] = "";
        j["model"] = model;
        j["cache_enabled"] = cache_enabled;
        j["cache_dir"] = cache_dir;
        j["clean_pocket_text"] = clean_pocket_text;
        json v = json::object();
        for (const auto &[slot, voice_id] : voices) {
            v[slot] = voice_id;
        }
        j["voices"] = std::move(v);

        std::ofstream f(cfg_path);
        if (f) {
            f << j.dump(2) << "\n";
        } else {
            ok = false;
        }
    } else {
        std::ifstream f(cfg_path);
        if (!f) {
            ok = false;
        } else {
            try {
                json j = json::parse(f);
                if (j.is_object()) {
                    auto load_nonempty_str = [&](const char *key, std::string &dst) {
                        if (auto it = j.find(key); it != j.end() && it->is_string()) {
                            std::string v = it->get<std::string>();
                            if (!v.empty()) dst = std::move(v);
                        }
                    };
                    load_nonempty_str("api_key", api_key);
                    load_nonempty_str("model", model);
                    load_nonempty_str("cache_dir", cache_dir);
                    if (auto it = j.find("cache_enabled"); it != j.end() && it->is_boolean()) {
                        cache_enabled = it->get<bool>();
                    }
                    if (auto it = j.find("clean_pocket_text"); it != j.end() && it->is_boolean()) {
                        clean_pocket_text = it->get<bool>();
                    }
                    if (auto vit = j.find("voices"); vit != j.end() && vit->is_object()) {
                        for (auto &[k, v] : vit->items()) {
                            if (v.is_string()) {
                                std::string vs = v.get<std::string>();
                                if (!vs.empty()) voices[k] = std::move(vs);
                            }
                        }
                    }
                } else {
                    ok = false;
                }
            } catch (const std::exception &ex) {
                ok = false;
                log_line(dir, std::string("WARN: failed to parse mistral_voice.json: ") + ex.what());
            }
        }
    }

    if (api_key.empty()) {
        api_key = read_env_api_key();
    }
    return ok;
}

} // namespace luaw
