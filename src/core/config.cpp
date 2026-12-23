#include "core/config.hpp"
#include "core/voice_router.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <mutex>

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace luaw {

namespace {

std::mutex g_log_mutex;
constexpr const wchar_t *kAppFolderName = L"luaw-mistral-voice";
constexpr const wchar_t *kConfigFileName = L"mistral_voice.json";

fs::path get_env_dir(const wchar_t *name) {
    wchar_t buf[MAX_PATH * 4]{};
    DWORD n = GetEnvironmentVariableW(name, buf, static_cast<DWORD>(std::size(buf)));
    if (n > 0 && n < std::size(buf)) {
        return fs::path(std::wstring(buf, n));
    }
    return {};
}

void load_string_array(const json &obj, const char *key, std::vector<std::string> &dst) {
    auto it = obj.find(key);
    if (it == obj.end() || !it->is_array()) return;
    std::vector<std::string> parsed;
    for (const auto &item : *it) {
        if (item.is_string()) {
            std::string v = item.get<std::string>();
            if (!v.empty()) {
                parsed.push_back(std::move(v));
            }
        }
    }
    dst = std::move(parsed);
}

} // namespace

bool is_valid_pace(const std::string &pace) {
    return pace == "normal" || pace == "fast" || pace == "slow";
}

double clamp_expressiveness(double value) {
    return std::clamp(value, 1.0, 4.0);
}

std::optional<double> normalize_expressiveness(const std::optional<double> &value) {
    if (!value.has_value() || !std::isfinite(*value)) {
        return std::nullopt;
    }
    return clamp_expressiveness(*value);
}

void log_line(const fs::path &dir, const std::string &msg) {
    std::lock_guard<std::mutex> lk(g_log_mutex);
    try {
        std::error_code ec;
        if (!dir.empty()) {
            fs::create_directories(dir, ec);
        }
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

StoragePaths resolve_storage_paths(const fs::path &dll_dir, const StorageEnv &env) {
    StoragePaths paths;
    const fs::path base_dll_dir = dll_dir.empty() ? fs::current_path() : dll_dir;

    const fs::path appdata = env.appdata_dir.empty() ? get_env_dir(L"APPDATA") : env.appdata_dir;
    const fs::path localappdata = env.localappdata_dir.empty() ? get_env_dir(L"LOCALAPPDATA") : env.localappdata_dir;

    if (!localappdata.empty()) {
        paths.data_dir = localappdata / kAppFolderName;
    } else if (!appdata.empty()) {
        paths.data_dir = appdata / kAppFolderName;
    } else {
        paths.data_dir = base_dll_dir;
    }
    paths.log_dir = paths.data_dir;
    paths.default_cache_dir = paths.data_dir / L"cache";

    const fs::path portable_cfg = base_dll_dir / kConfigFileName;
    std::error_code ec;
    if (fs::is_regular_file(portable_cfg, ec) && !ec) {
        paths.portable_mode = true;
        paths.config_dir = base_dll_dir;
        paths.config_path = portable_cfg;
    } else {
        paths.portable_mode = false;
        if (!appdata.empty()) {
            paths.config_dir = appdata / kAppFolderName;
        } else {
            paths.config_dir = base_dll_dir;
        }
        paths.config_path = paths.config_dir / kConfigFileName;
    }

    return paths;
}

fs::path MistralConfig::resolve_cache_path(const StoragePaths &paths) const {
    if (cache_dir.empty()) {
        return paths.default_cache_dir;
    }
    fs::path p = fs::u8path(cache_dir);
    if (p.is_absolute()) {
        return p;
    }
    return paths.config_dir / p;
}

bool MistralConfig::save_to_file(const fs::path &cfg_path) const {
    try {
        std::error_code ec;
        if (cfg_path.has_parent_path()) {
            fs::create_directories(cfg_path.parent_path(), ec);
        }

        json j;
        j["schema_version"] = schema_version;
        j["api_key"] = api_key;
        j["model"] = model;
        j["voice_mode"] = voice_mode;
        j["cache_enabled"] = cache_enabled;
        j["cache_max_mb"] = cache_max_mb;
        j["cache_dir"] = cache_dir;
        j["clean_pocket_text"] = clean_pocket_text;

        json sp;
        if (speech.expressiveness.has_value()) {
            sp["expressiveness"] = *speech.expressiveness;
        } else {
            sp["expressiveness"] = nullptr;
        }
        sp["pace"] = speech.pace;
        sp["insert_pauses"] = speech.insert_pauses;
        sp["emergency_heuristics"] = speech.emergency_heuristics;
        j["speech"] = std::move(sp);

        json v = json::object();
        for (const auto &[slot, voice_id] : voices) {
            v[slot] = voice_id;
        }
        j["voices"] = std::move(v);

        json pools;
        pools["male"] = voice_pools.male;
        pools["female"] = voice_pools.female;
        j["voice_pools"] = std::move(pools);

        fs::path tmp_path = cfg_path;
        tmp_path += L".tmp";
        {
            std::ofstream f(tmp_path, std::ios::binary | std::ios::trunc);
            if (!f) return false;
            f << j.dump(2) << "\n";
            f.flush();
            if (!f) return false;
        }
        if (!MoveFileExW(tmp_path.c_str(), cfg_path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            fs::remove(tmp_path, ec);
            return false;
        }
        return true;
    } catch (...) {
        return false;
    }
}

bool MistralConfig::load_from_file(const fs::path &cfg_path,
                                   const fs::path &log_dir,
                                   const ApiKeySources &key_sources) {
    std::ifstream f(cfg_path);
    if (!f) {
        log_line(log_dir, "ERROR: failed to open config file: " + cfg_path.u8string());
        return false;
    }

    MistralConfig parsed;
    if (is_valid_voice_mode(voice_mode)) {
        parsed.voice_mode = voice_mode;
    }
    if (is_valid_pace(speech.pace)) {
        parsed.speech.pace = speech.pace;
    }
    std::string json_api_key;
    try {
        json j = json::parse(f);
        if (!j.is_object()) {
            log_line(log_dir, "ERROR: config root must be a JSON object: " + cfg_path.u8string());
            return false;
        }

        if (auto it = j.find("schema_version"); it != j.end() && it->is_number_integer()) {
            parsed.schema_version = it->get<int>();
        }

        auto load_nonempty_str = [&](const char *key, std::string &dst) {
            if (auto it = j.find(key); it != j.end() && it->is_string()) {
                std::string val = it->get<std::string>();
                if (!val.empty()) dst = std::move(val);
            }
        };

        if (auto it = j.find("api_key"); it != j.end() && it->is_string()) {
            json_api_key = it->get<std::string>();
        }
        load_nonempty_str("model", parsed.model);
        if (auto it = j.find("voice_mode"); it != j.end() && it->is_string()) {
            std::string val = it->get<std::string>();
            if (is_valid_voice_mode(val)) {
                parsed.voice_mode = std::move(val);
            } else {
                log_line(log_dir, "WARN: invalid voice_mode '" + val +
                         "', keeping '" + parsed.voice_mode + "'");
            }
        }

        if (auto it = j.find("cache_dir"); it != j.end() && it->is_string()) {
            parsed.cache_dir = it->get<std::string>();
        }
        if (auto it = j.find("cache_enabled"); it != j.end() && it->is_boolean()) {
            parsed.cache_enabled = it->get<bool>();
        }
        if (auto it = j.find("cache_max_mb"); it != j.end() && it->is_number_integer()) {
            int max_mb = it->get<int>();
            if (max_mb >= 0) parsed.cache_max_mb = max_mb;
        }
        if (auto it = j.find("clean_pocket_text"); it != j.end() && it->is_boolean()) {
            parsed.clean_pocket_text = it->get<bool>();
        }

        if (auto sit = j.find("speech"); sit != j.end() && sit->is_object()) {
            if (auto it = sit->find("expressiveness"); it != sit->end()) {
                if (it->is_number()) {
                    double expr = it->get<double>();
                    auto norm = normalize_expressiveness(expr);
                    if (norm.has_value()) {
                        if (*norm != expr) {
                            log_line(log_dir, "WARN: speech.expressiveness " + std::to_string(expr) +
                                     " out of range [1.0, 4.0], clamped to " + std::to_string(*norm));
                        }
                        parsed.speech.expressiveness = *norm;
                    } else {
                        log_line(log_dir, "WARN: speech.expressiveness is not finite, ignoring");
                        parsed.speech.expressiveness.reset();
                    }
                } else if (it->is_null()) {
                    parsed.speech.expressiveness.reset();
                }
            }
            if (auto it = sit->find("pace"); it != sit->end() && it->is_string()) {
                std::string p = it->get<std::string>();
                if (is_valid_pace(p)) {
                    parsed.speech.pace = std::move(p);
                } else {
                    log_line(log_dir, "WARN: invalid speech.pace '" + p +
                             "', keeping '" + parsed.speech.pace + "'");
                }
            }
            if (auto it = sit->find("insert_pauses"); it != sit->end() && it->is_boolean()) {
                parsed.speech.insert_pauses = it->get<bool>();
            }
            if (auto it = sit->find("emergency_heuristics"); it != sit->end() && it->is_boolean()) {
                parsed.speech.emergency_heuristics = it->get<bool>();
            }
        }

        if (auto vit = j.find("voices"); vit != j.end() && vit->is_object()) {
            for (auto &[k, v] : vit->items()) {
                if (v.is_string()) {
                    std::string vs = v.get<std::string>();
                    if (!vs.empty()) parsed.voices[k] = std::move(vs);
                }
            }
        }

        if (auto pit = j.find("voice_pools"); pit != j.end() && pit->is_object()) {
            load_string_array(*pit, "male", parsed.voice_pools.male);
            load_string_array(*pit, "female", parsed.voice_pools.female);
        }
    } catch (const std::exception &ex) {
        log_line(log_dir, std::string("ERROR: failed to parse mistral_voice.json: ") + ex.what());
        return false;
    }

    parsed.api_key = resolve_api_key(json_api_key, key_sources);
    *this = std::move(parsed);
    return true;
}

bool MistralConfig::load_or_create_at(const fs::path &cfg_path,
                                      const fs::path &log_dir,
                                      const ApiKeySources &key_sources) {
    std::error_code ec;
    if (!fs::exists(cfg_path, ec)) {
        bool saved = save_to_file(cfg_path);
        api_key = resolve_api_key("", key_sources);
        return saved;
    }
    return load_from_file(cfg_path, log_dir, key_sources);
}

bool MistralConfig::load_or_create(const fs::path &dir) {
    return load_or_create_at(dir / kConfigFileName, dir);
}

} // namespace luaw
