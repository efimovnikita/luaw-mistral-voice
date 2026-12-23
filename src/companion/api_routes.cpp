#include "companion/api_routes.hpp"

#include "core/credentials.hpp"
#include "core/dll_inspector.hpp"
#include "core/steam_locator.hpp"
#include "core/text_pipeline.hpp"
#include "core/voice_router.hpp"

#include <httplib.h>
#include <nlohmann/json.hpp>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <deque>
#include <fstream>
#include <random>
#include <regex>

namespace luaw {

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace {

int64_t steady_now_ns() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

std::string inject_csrf_meta(const std::string &html, const std::string &token) {
    const std::string meta = "<meta name=\"csrf-token\" content=\"" + token + "\">";
    const std::string placeholder = "<!--CSRF_TOKEN_META-->";
    auto pos = html.find(placeholder);
    if (pos != std::string::npos) {
        std::string out = html;
        out.replace(pos, placeholder.size(), meta);
        return out;
    }
    auto head_pos = html.find("</head>");
    if (head_pos != std::string::npos) {
        std::string out = html;
        out.insert(head_pos, "    " + meta + "\n");
        return out;
    }
    return meta + "\n" + html;
}

constexpr int64_t kMaxCacheMb = 1024 * 1024;

struct CacheStats {
    size_t files = 0;
    uint64_t bytes = 0;
};

std::vector<std::pair<fs::path, uint64_t>> list_pcm_files(const fs::path &cache_dir) {
    std::vector<std::pair<fs::path, uint64_t>> files;
    std::error_code ec;
    if (cache_dir.empty() || !fs::exists(cache_dir, ec) || !fs::is_directory(cache_dir, ec)) {
        return files;
    }
    for (const auto &entry : fs::directory_iterator(cache_dir, ec)) {
        if (ec) break;
        std::error_code entry_ec;
        if (!entry.is_regular_file(entry_ec) || entry_ec) continue;
        if (entry.path().extension() == ".pcm") {
            uint64_t file_bytes = 0;
            auto sz = entry.file_size(entry_ec);
            if (!entry_ec) {
                file_bytes = static_cast<uint64_t>(sz);
            }
            files.emplace_back(entry.path(), file_bytes);
        }
    }
    return files;
}

CacheStats compute_cache_stats(const fs::path &cache_dir) {
    CacheStats stats;
    for (const auto &[path, file_bytes] : list_pcm_files(cache_dir)) {
        (void)path;
        ++stats.files;
        stats.bytes += file_bytes;
    }
    return stats;
}

struct CacheClearResult {
    size_t files_removed = 0;
    uint64_t bytes_removed = 0;
};

CacheClearResult clear_pcm_cache(const fs::path &cache_dir) {
    CacheClearResult result;
    for (const auto &[file_path, file_bytes] : list_pcm_files(cache_dir)) {
        std::error_code rm_ec;
        if (fs::remove(file_path, rm_ec) && !rm_ec) {
            ++result.files_removed;
            result.bytes_removed += file_bytes;
        }
    }
    return result;
}

void replace_all_inplace(std::string &s, const std::string &needle, const std::string &replacement) {
    if (needle.empty()) return;
    size_t pos = 0;
    while ((pos = s.find(needle, pos)) != std::string::npos) {
        s.replace(pos, needle.size(), replacement);
        pos += replacement.size();
    }
}

std::string redact_log_secrets(std::string line, const std::vector<std::string> &known_keys) {
    for (const auto &key : known_keys) {
        if (!key.empty()) {
            replace_all_inplace(line, key, "[REDACTED]");
        }
    }
    static const std::regex kBearerRe(
        R"((Bearer\s+)[^\s"',;\}]+)", std::regex_constants::icase);
    static const std::regex kJsonKeyRe(
        R"(("api_key"\s*:\s*")[^"]*("))", std::regex_constants::icase);
    static const std::regex kEnvKeyRe(
        R"(((?:MISTRAL_API_KEY|api_key)\s*=\s*)[^\s"',;\}]+)", std::regex_constants::icase);
    static const std::regex kTokenRe(
        R"(\bsk-[A-Za-z0-9_-]{8,}\b)");

    line = std::regex_replace(line, kBearerRe, "$1[REDACTED]");
    line = std::regex_replace(line, kJsonKeyRe, "$1[REDACTED]$2");
    line = std::regex_replace(line, kEnvKeyRe, "$1[REDACTED]");
    line = std::regex_replace(line, kTokenRe, "[REDACTED]");
    return line;
}

json inspection_to_json(const DllInspectionResult &ins) {
    return json{
        {"dll_status", ins.status_code},
        {"dll_status_label", ins.status_label},
        {"installed_version", ins.installed_version},
        {"installed_product_name", ins.installed_product_name},
        {"installed_sha256", ins.installed_sha256},
        {"payload_version", ins.payload_version},
        {"payload_sha256", ins.payload_sha256},
        {"payload_available", ins.payload_available},
        {"backup_exists", ins.backup_exists},
    };
}

std::string trim_copy(std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) {
        s.pop_back();
    }
    size_t start = 0;
    while (start < s.size() && (s[start] == ' ' || s[start] == '\t' || s[start] == '\r' || s[start] == '\n')) {
        ++start;
    }
    if (start > 0) {
        s.erase(0, start);
    }
    return s;
}

std::string read_raw_json_api_key(const fs::path &config_path) {
    std::ifstream in(config_path, std::ios::binary);
    if (!in) return "";
    try {
        json j = json::parse(in);
        if (j.is_object()) {
            if (auto it = j.find("api_key"); it != j.end() && it->is_string()) {
                return trim_copy(it->get<std::string>());
            }
        }
    } catch (...) {
    }
    return "";
}

json proxy_info_to_json(const WinHttpProxyInfo &p) {
    return json{
        {"auto_detect", p.auto_detect},
        {"auto_config_url", p.auto_config_url},
        {"proxy", p.proxy},
        {"proxy_bypass", p.proxy_bypass},
        {"summary", p.summary},
    };
}

std::string to_lower_ascii(std::string s) {
    for (char &c : s) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return s;
}

std::vector<std::string> dedupe_nonempty_strings(const json &arr) {
    std::vector<std::string> out;
    for (const auto &item : arr) {
        if (!item.is_string()) continue;
        std::string v = trim_copy(item.get<std::string>());
        if (v.empty()) continue;
        if (std::find(out.begin(), out.end(), v) == out.end()) {
            out.push_back(std::move(v));
        }
    }
    return out;
}

std::string extract_voice_type(const json &item) {
    if (auto it = item.find("is_custom"); it != item.end() && it->is_boolean()) {
        return it->get<bool>() ? "custom" : "preset";
    }
    if (auto it = item.find("preset"); it != item.end() && it->is_boolean()) {
        return it->get<bool>() ? "preset" : "custom";
    }
    if (auto it = item.find("type"); it != item.end() && it->is_string()) {
        const std::string t = to_lower_ascii(item.value("type", ""));
        if (t == "custom" || t == "cloned" || t == "user" || t == "private") return "custom";
        if (t == "preset" || t == "public" || t == "default" || t == "system") return "preset";
    }
    if (auto it = item.find("source"); it != item.end() && it->is_string()) {
        const std::string s = to_lower_ascii(item.value("source", ""));
        if (s == "custom" || s == "cloned" || s == "user") return "custom";
    }
    if (auto it = item.find("owner"); it != item.end() && it->is_string()) {
        const std::string o = to_lower_ascii(item.value("owner", ""));
        if (!o.empty() && o != "mistral" && o != "system" && o != "public") return "custom";
    }
    return "preset";
}

json normalize_voices_payload(const std::string &raw_body) {
    json voices = json::array();
    if (raw_body.empty()) return voices;
    json parsed = json::parse(raw_body);
    const json *list = nullptr;
    if (parsed.is_array()) {
        list = &parsed;
    } else if (parsed.is_object()) {
        if (auto it = parsed.find("items"); it != parsed.end() && it->is_array()) {
            list = &(*it);
        } else if (auto it2 = parsed.find("voices"); it2 != parsed.end() && it2->is_array()) {
            list = &(*it2);
        } else if (auto it3 = parsed.find("data"); it3 != parsed.end() && it3->is_array()) {
            list = &(*it3);
        }
    }
    if (!list) return voices;

    for (const auto &item : *list) {
        if (!item.is_object()) continue;
        std::string id;
        if (auto it = item.find("id"); it != item.end() && it->is_string()) {
            id = trim_copy(it->get<std::string>());
        } else if (auto it2 = item.find("voice_id"); it2 != item.end() && it2->is_string()) {
            id = trim_copy(it2->get<std::string>());
        }
        if (id.empty()) continue;

        std::string slug;
        if (auto it = item.find("slug"); it != item.end() && it->is_string()) {
            slug = trim_copy(it->get<std::string>());
        }

        std::string name = slug.empty() ? id : slug;
        if (auto it = item.find("name"); it != item.end() && it->is_string()) {
            std::string candidate = trim_copy(it->get<std::string>());
            if (!candidate.empty()) name = std::move(candidate);
        }

        std::string gender;
        if (auto it = item.find("gender"); it != item.end() && it->is_string()) {
            gender = to_lower_ascii(trim_copy(it->get<std::string>()));
        }

        json languages = json::array();
        if (auto it = item.find("languages"); it != item.end() && it->is_array()) {
            for (const auto &lang : *it) {
                if (lang.is_string()) {
                    std::string ls = trim_copy(lang.get<std::string>());
                    if (!ls.empty()) languages.push_back(ls);
                }
            }
        } else if (auto it2 = item.find("language"); it2 != item.end() && it2->is_string()) {
            std::string ls = trim_copy(it2->get<std::string>());
            if (!ls.empty()) languages.push_back(ls);
        }

        std::string accent;
        if (auto it = item.find("accent"); it != item.end() && it->is_string()) {
            accent = trim_copy(it->get<std::string>());
        }

        std::string description;
        if (auto it = item.find("description"); it != item.end() && it->is_string()) {
            description = trim_copy(it->get<std::string>());
        }

        voices.push_back(json{
            {"id", id},
            {"slug", slug},
            {"name", name},
            {"type", extract_voice_type(item)},
            {"gender", gender},
            {"languages", std::move(languages)},
            {"accent", accent},
            {"description", description},
        });
    }
    return voices;
}

constexpr const char *kDefaultPreviewPhrase =
    "United 412, cleared for takeoff runway 27 Left, wind 260 at 8.";

void send_json_error(httplib::Response &res, int status, const std::string &error) {
    res.status = status;
    res.set_content(json{{"ok", false}, {"error", error}}.dump(),
                    "application/json; charset=utf-8");
}

int upstream_error_status(int http_status) {
    if (http_status == 401 || http_status == 403 || http_status == 429) {
        return http_status;
    }
    return 502;
}

bool parse_expressiveness_json(const json &val,
                               std::optional<double> &out,
                               std::string &err_out) {
    if (val.is_null()) {
        out.reset();
        return true;
    }
    if (val.is_number()) {
        auto norm = normalize_expressiveness(val.get<double>());
        if (!norm.has_value()) {
            err_out = "'expressiveness' must be a finite number.";
            return false;
        }
        out = *norm;
        return true;
    }
    err_out = "'expressiveness' must be a number or null.";
    return false;
}

} // namespace

std::string generate_csrf_token() {
    std::array<unsigned char, 16> bytes{};
    if (BCryptGenRandom(nullptr, bytes.data(), static_cast<ULONG>(bytes.size()),
                        BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) {
        std::random_device rd;
        for (auto &b : bytes) {
            b = static_cast<unsigned char>(rd() & 0xFF);
        }
    }
    static constexpr char kHex[] = "0123456789abcdef";
    std::string hex;
    hex.reserve(bytes.size() * 2);
    for (unsigned char b : bytes) {
        hex.push_back(kHex[(b >> 4) & 0x0F]);
        hex.push_back(kHex[b & 0x0F]);
    }
    return hex;
}

CompanionServer::CompanionServer(CompanionOptions options)
    : options_(std::move(options)),
      csrf_token_(options_.csrf_token.empty() ? generate_csrf_token() : options_.csrf_token),
      server_(std::make_unique<httplib::Server>()) {
    if (!options_.game_dir.empty()) {
        manual_game_dir_ = options_.game_dir;
    } else {
        load_persisted_state();
        if (!options_.disable_auto_detect) {
            if (auto detected = auto_detect_luaw_game_dir()) {
                auto_game_dir_ = *detected;
            }
        }
    }
    last_activity_ns_.store(steady_now_ns(), std::memory_order_relaxed);
    setup_routes();
}

CompanionServer::~CompanionServer() {
    stop();
}

std::string CompanionServer::url() const {
    return "http://127.0.0.1:" + std::to_string(port_.load(std::memory_order_relaxed)) + "/";
}

fs::path CompanionServer::state_file_path() const {
    auto paths = resolve_storage_paths({}, options_.storage_env);
    return paths.data_dir / L"companion_state.json";
}

void CompanionServer::load_persisted_state() {
    const fs::path sf = state_file_path();
    std::error_code ec;
    if (!fs::exists(sf, ec)) return;
    std::ifstream in(sf, std::ios::binary);
    if (!in) return;
    try {
        json j = json::parse(in);
        if (j.contains("game_dir") && j["game_dir"].is_string()) {
            const std::string gd = j["game_dir"].get<std::string>();
            if (!gd.empty()) {
                manual_game_dir_ = fs::u8path(gd);
            }
        }
    } catch (...) {
        // Ignore malformed state file.
    }
}

void CompanionServer::save_persisted_state() const {
    fs::path dir_to_save;
    {
        std::lock_guard<std::mutex> lk(state_mu_);
        dir_to_save = manual_game_dir_;
    }
    const fs::path sf = state_file_path();
    std::error_code ec;
    fs::create_directories(sf.parent_path(), ec);
    json j = json{
        {"game_dir", dir_to_save.u8string()},
    };
    std::ofstream out(sf, std::ios::binary | std::ios::trunc);
    if (out) {
        out << j.dump(2);
    }
}

fs::path CompanionServer::current_game_dir(std::string &source_out) const {
    std::lock_guard<std::mutex> lk(state_mu_);
    if (!manual_game_dir_.empty()) {
        source_out = "manual";
        return manual_game_dir_;
    }
    if (!auto_game_dir_.empty()) {
        source_out = "auto";
        return auto_game_dir_;
    }
    source_out = "none";
    return {};
}

void CompanionServer::record_activity() {
    last_activity_ns_.store(steady_now_ns(), std::memory_order_relaxed);
}

bool CompanionServer::check_csrf(const std::string &header_value) const {
    if (header_value.size() != csrf_token_.size()) return false;
    unsigned char diff = 0;
    for (size_t i = 0; i < csrf_token_.size(); ++i) {
        diff |= static_cast<unsigned char>(header_value[i] ^ csrf_token_[i]);
    }
    return diff == 0;
}

bool CompanionServer::require_csrf(const httplib::Request &req, httplib::Response &res) const {
    if (check_csrf(req.get_header_value("X-CSRF-Token"))) {
        return true;
    }
    res.status = 403;
    res.set_content(json{{"ok", false}, {"error", "Invalid or missing CSRF token."}}.dump(),
                    "application/json; charset=utf-8");
    return false;
}

bool CompanionServer::write_cred_key(const std::string &api_key) const {
    if (options_.write_credential) {
        return options_.write_credential(api_key);
    }
    return write_credential_api_key(api_key);
}

bool CompanionServer::delete_cred_key() const {
    if (options_.delete_credential) {
        return options_.delete_credential();
    }
    return delete_credential_api_key();
}

std::string CompanionServer::build_status_json() const {
    std::string source;
    const fs::path gd = current_game_dir(source);
    const DllInspectionResult ins = inspect_dll_status(gd, options_.payload_dll);

    const StoragePaths paths = resolve_storage_paths(gd, options_.storage_env);
    MistralConfig cfg;
    cfg.load_from_file(paths.config_path, paths.log_dir, options_.api_key_sources);
    const std::string raw_json_key = read_raw_json_api_key(paths.config_path);
    const ResolvedApiKey resolved = resolve_api_key_with_source(raw_json_key, options_.api_key_sources);
    const fs::path cache_dir = cfg.resolve_cache_path(paths);
    const CacheStats cstats = compute_cache_stats(cache_dir);

    json out = inspection_to_json(ins);
    out["game_dir"] = gd.u8string();
    out["game_dir_source"] = source;
    out["portable_mode"] = paths.portable_mode;
    out["config_path"] = paths.config_path.u8string();
    out["api_key_present"] = !resolved.key.empty();
    out["api_key_source"] = resolved.source;
    out["model"] = cfg.model;
    out["cache_dir"] = cache_dir.u8string();
    out["cache_files"] = cstats.files;
    out["cache_bytes"] = cstats.bytes;
    out["cache_max_mb"] = cfg.cache_max_mb;
    out["cache_enabled"] = cfg.cache_enabled;
    return out.dump();
}

std::string CompanionServer::build_config_json() const {
    std::string source;
    const fs::path gd = current_game_dir(source);
    const StoragePaths paths = resolve_storage_paths(gd, options_.storage_env);

    MistralConfig cfg;
    std::error_code ec;
    if (fs::exists(paths.config_path, ec)) {
        cfg.load_from_file(paths.config_path, paths.log_dir, options_.api_key_sources);
    }
    const std::string raw_json_key = read_raw_json_api_key(paths.config_path);
    const ResolvedApiKey resolved = resolve_api_key_with_source(raw_json_key, options_.api_key_sources);
    const std::string storage = raw_json_key.empty() ? "credential_manager" : "json";

    json sp;
    if (cfg.speech.expressiveness.has_value()) {
        sp["expressiveness"] = *cfg.speech.expressiveness;
    } else {
        sp["expressiveness"] = nullptr;
    }
    sp["pace"] = cfg.speech.pace;
    sp["insert_pauses"] = cfg.speech.insert_pauses;
    sp["emergency_heuristics"] = cfg.speech.emergency_heuristics;

    json v = json::object();
    for (const auto &[slot, voice_id] : cfg.voices) {
        v[slot] = voice_id;
    }

    json out = {
        {"schema_version", cfg.schema_version},
        {"model", cfg.model},
        {"voice_mode", cfg.voice_mode},
        {"cache_enabled", cfg.cache_enabled},
        {"cache_max_mb", cfg.cache_max_mb},
        {"cache_dir", cfg.cache_dir},
        {"clean_pocket_text", cfg.clean_pocket_text},
        {"speech", std::move(sp)},
        {"voices", std::move(v)},
        {"voice_pools", json{{"male", cfg.voice_pools.male}, {"female", cfg.voice_pools.female}}},
        {"config_path", paths.config_path.u8string()},
        {"portable_mode", paths.portable_mode},
        {"api_key_present", !resolved.key.empty()},
        {"api_key_source", resolved.source},
        {"api_key_storage", storage},
        {"api_key_masked", mask_api_key(resolved.key)},
    };
    return out.dump();
}

void CompanionServer::setup_routes() {
    server_->Get("/", [this](const httplib::Request &, httplib::Response &res) {
        record_activity();
        const std::string html = inject_csrf_meta(
            options_.index_html.empty() ? "<!doctype html><html><head></head><body>LUAW Mistral Voice</body></html>"
                                        : options_.index_html,
            csrf_token_);
        res.set_content(html, "text/html; charset=utf-8");
    });

    server_->Get("/api/status", [this](const httplib::Request &, httplib::Response &res) {
        record_activity();
        res.set_header("Cache-Control", "no-store");
        res.set_content(build_status_json(), "application/json; charset=utf-8");
    });

    server_->Get("/api/config", [this](const httplib::Request &, httplib::Response &res) {
        record_activity();
        res.set_header("Cache-Control", "no-store");
        res.set_content(build_config_json(), "application/json; charset=utf-8");
    });

    server_->Post("/api/config", [this](const httplib::Request &req, httplib::Response &res) {
        record_activity();
        if (!require_csrf(req, res)) return;
        try {
            json body = req.body.empty() ? json::object() : json::parse(req.body);
            if (!body.is_object()) {
                res.status = 400;
                res.set_content(json{{"ok", false}, {"error", "Request body must be a JSON object."}}.dump(),
                                "application/json; charset=utf-8");
                return;
            }

            std::string source;
            const fs::path gd = current_game_dir(source);
            const StoragePaths paths = resolve_storage_paths(gd, options_.storage_env);

            MistralConfig cfg;
            std::error_code ec;
            if (fs::exists(paths.config_path, ec)) {
                cfg.load_from_file(paths.config_path, paths.log_dir, options_.api_key_sources);
            }
            const std::string existing_json_key = read_raw_json_api_key(paths.config_path);
            // Keep cfg.api_key strictly as the JSON key so we never accidentally dump Credential Manager into JSON.
            cfg.api_key = existing_json_key;

            if (auto it = body.find("model"); it != body.end()) {
                if (!it->is_string()) {
                    send_json_error(res, 400, "'model' must be a string.");
                    return;
                }
                const std::string model = trim_copy(it->get<std::string>());
                if (model.empty()) {
                    send_json_error(res, 400, "'model' cannot be empty.");
                    return;
                }
                cfg.model = model;
            }

            if (auto it = body.find("voice_mode"); it != body.end()) {
                if (!it->is_string()) {
                    send_json_error(res, 400, "'voice_mode' must be a string.");
                    return;
                }
                const std::string vm = trim_copy(it->get<std::string>());
                if (!is_valid_voice_mode(vm)) {
                    send_json_error(res, 400, "Invalid 'voice_mode' (expected 'slots' or 'callsign_pool').");
                    return;
                }
                cfg.voice_mode = vm;
            }

            if (auto it = body.find("clean_pocket_text"); it != body.end()) {
                if (!it->is_boolean()) {
                    send_json_error(res, 400, "'clean_pocket_text' must be a boolean.");
                    return;
                }
                cfg.clean_pocket_text = it->get<bool>();
            }

            if (auto it = body.find("cache_enabled"); it != body.end()) {
                if (!it->is_boolean()) {
                    send_json_error(res, 400, "'cache_enabled' must be a boolean.");
                    return;
                }
                cfg.cache_enabled = it->get<bool>();
            }

            if (auto it = body.find("cache_max_mb"); it != body.end()) {
                if (!it->is_number_integer() || it->is_boolean()) {
                    send_json_error(res, 400, "'cache_max_mb' must be a non-negative integer.");
                    return;
                }
                const int64_t val = it->get<int64_t>();
                if (val < 0 || val > kMaxCacheMb) {
                    send_json_error(res, 400, "'cache_max_mb' must be between 0 and 1048576.");
                    return;
                }
                cfg.cache_max_mb = static_cast<int>(val);
            }

            if (auto sit = body.find("speech"); sit != body.end()) {
                if (!sit->is_object()) {
                    send_json_error(res, 400, "'speech' must be an object.");
                    return;
                }
                if (auto it = sit->find("expressiveness"); it != sit->end()) {
                    std::string err;
                    if (!parse_expressiveness_json(*it, cfg.speech.expressiveness, err)) {
                        send_json_error(res, 400, err);
                        return;
                    }
                }
                if (auto it = sit->find("pace"); it != sit->end()) {
                    if (!it->is_string() || !is_valid_pace(trim_copy(it->get<std::string>()))) {
                        send_json_error(res, 400, "Invalid 'speech.pace' (expected 'normal', 'fast', or 'slow').");
                        return;
                    }
                    cfg.speech.pace = trim_copy(it->get<std::string>());
                }
                if (auto it = sit->find("insert_pauses"); it != sit->end()) {
                    if (!it->is_boolean()) {
                        send_json_error(res, 400, "'speech.insert_pauses' must be a boolean.");
                        return;
                    }
                    cfg.speech.insert_pauses = it->get<bool>();
                }
                if (auto it = sit->find("emergency_heuristics"); it != sit->end()) {
                    if (!it->is_boolean()) {
                        send_json_error(res, 400, "'speech.emergency_heuristics' must be a boolean.");
                        return;
                    }
                    cfg.speech.emergency_heuristics = it->get<bool>();
                }
            }

            if (auto vit = body.find("voices"); vit != body.end()) {
                if (!vit->is_object()) {
                    send_json_error(res, 400, "'voices' must be an object.");
                    return;
                }
                for (auto &[slot, val] : vit->items()) {
                    if (!val.is_string()) {
                        send_json_error(res, 400, "Each entry in 'voices' must be a string.");
                        return;
                    }
                    const std::string vid = trim_copy(val.get<std::string>());
                    if (vid.empty()) {
                        send_json_error(res, 400, "Game Slot '" + slot + "' cannot be empty.");
                        return;
                    }
                    cfg.voices[slot] = vid;
                }
            }

            if (auto pit = body.find("voice_pools"); pit != body.end()) {
                if (!pit->is_object()) {
                    send_json_error(res, 400, "'voice_pools' must be an object.");
                    return;
                }
                if (auto it = pit->find("male"); it != pit->end()) {
                    if (!it->is_array()) {
                        send_json_error(res, 400, "'voice_pools.male' must be an array.");
                        return;
                    }
                    cfg.voice_pools.male = dedupe_nonempty_strings(*it);
                }
                if (auto it = pit->find("female"); it != pit->end()) {
                    if (!it->is_array()) {
                        send_json_error(res, 400, "'voice_pools.female' must be an array.");
                        return;
                    }
                    cfg.voice_pools.female = dedupe_nonempty_strings(*it);
                }
            }

            const bool clear_api_key = body.value("clear_api_key", false);
            bool has_new_key = false;
            std::string new_key;
            if (auto it = body.find("api_key"); it != body.end() && it->is_string()) {
                new_key = trim_copy(it->get<std::string>());
                has_new_key = !new_key.empty();
            }

            std::string target_storage = existing_json_key.empty() ? "credential_manager" : "json";
            if (auto it = body.find("api_key_storage"); it != body.end()) {
                if (!it->is_string()) {
                    res.status = 400;
                    res.set_content(json{{"ok", false}, {"error", "'api_key_storage' must be a string."}}.dump(),
                                    "application/json; charset=utf-8");
                    return;
                }
                const std::string s = it->get<std::string>();
                if (s != "credential_manager" && s != "json") {
                    res.status = 400;
                    res.set_content(json{{"ok", false}, {"error", "Invalid 'api_key_storage' (expected 'credential_manager' or 'json')."}}.dump(),
                                    "application/json; charset=utf-8");
                    return;
                }
                target_storage = s;
            }

            bool delete_cred_after_save = false;
            if (clear_api_key) {
                cfg.api_key.clear();
                if (!delete_cred_key()) {
                    res.status = 500;
                    res.set_content(json{{"ok", false}, {"error", "Failed to delete API key from Windows Credential Manager."}}.dump(),
                                    "application/json; charset=utf-8");
                    return;
                }
            } else if (target_storage == "credential_manager") {
                std::string key_to_store = has_new_key ? new_key : existing_json_key;
                if (!key_to_store.empty()) {
                    if (!write_cred_key(key_to_store)) {
                        res.status = 500;
                        res.set_content(json{{"ok", false}, {"error", "Failed to save API key to Windows Credential Manager."}}.dump(),
                                        "application/json; charset=utf-8");
                        return;
                    }
                }
                cfg.api_key.clear();
            } else { // target_storage == "json"
                if (has_new_key) {
                    cfg.api_key = new_key;
                } else if (existing_json_key.empty() && options_.api_key_sources.read_credential) {
                    const std::string existing_cred = trim_copy(options_.api_key_sources.read_credential());
                    if (!existing_cred.empty()) {
                        cfg.api_key = existing_cred;
                    }
                }
                // Remove any Credential Manager copy after JSON save succeeds when switching storage to JSON.
                if (body.contains("api_key_storage") && !cfg.api_key.empty()) {
                    delete_cred_after_save = true;
                }
            }

            if (!cfg.save_to_file(paths.config_path)) {
                res.status = 500;
                res.set_content(json{{"ok", false}, {"error", "Failed to save mistral_voice.json atomically."}}.dump(),
                                "application/json; charset=utf-8");
                return;
            }
            if (delete_cred_after_save) {
                delete_cred_key();
            }

            json out = json::parse(build_config_json());
            out["ok"] = true;
            res.set_content(out.dump(), "application/json; charset=utf-8");
        } catch (const std::exception &e) {
            res.status = 400;
            res.set_content(json{{"ok", false}, {"error", e.what()}}.dump(),
                            "application/json; charset=utf-8");
        }
    });

    server_->Post("/api/test-connection", [this](const httplib::Request &req, httplib::Response &res) {
        record_activity();
        if (!require_csrf(req, res)) return;
        std::string override_key;
        if (!req.body.empty()) {
            try {
                json body = json::parse(req.body);
                if (body.is_object()) {
                    if (auto it = body.find("api_key"); it != body.end() && it->is_string()) {
                        override_key = trim_copy(it->get<std::string>());
                    }
                }
            } catch (const std::exception &e) {
                res.status = 400;
                res.set_content(json{{"ok", false}, {"error", e.what()}}.dump(),
                                "application/json; charset=utf-8");
                return;
            }
        }

        std::string effective_key = override_key;
        if (effective_key.empty()) {
            std::string source;
            const fs::path gd = current_game_dir(source);
            const StoragePaths paths = resolve_storage_paths(gd, options_.storage_env);
            const std::string raw_json_key = read_raw_json_api_key(paths.config_path);
            effective_key = resolve_api_key_with_source(raw_json_key, options_.api_key_sources).key;
        }

        const ConnectionTestResult result = test_mistral_connection(effective_key, options_.mistral_endpoint);
        json out = {
            {"ok", result.ok},
            {"http_status", result.http_status},
            {"error_code", result.error_code},
            {"network_error", result.network_error},
            {"message", result.message},
            {"endpoint", result.endpoint},
            {"proxy_info", proxy_info_to_json(result.proxy_info)},
            {"proxifier_hint", result.proxifier_hint},
        };
        res.set_header("Cache-Control", "no-store");
        res.set_content(out.dump(), "application/json; charset=utf-8");
    });

    server_->Get("/api/voices", [this](const httplib::Request &, httplib::Response &res) {
        record_activity();
        res.set_header("Cache-Control", "no-store");

        std::string source;
        const fs::path gd = current_game_dir(source);
        const StoragePaths paths = resolve_storage_paths(gd, options_.storage_env);
        const std::string raw_json_key = read_raw_json_api_key(paths.config_path);
        const std::string api_key = resolve_api_key_with_source(raw_json_key, options_.api_key_sources).key;

        if (api_key.empty()) {
            res.status = 400;
            res.set_content(json{
                {"ok", false},
                {"error", "No Mistral API key configured."},
                {"voices", json::array()},
            }.dump(), "application/json; charset=utf-8");
            return;
        }

        const MistralVoicesResult result = fetch_mistral_voices(api_key, options_.mistral_endpoint);
        if (!result.ok) {
            res.status = upstream_error_status(result.http_status);
            res.set_content(json{
                {"ok", false},
                {"error", result.message},
                {"http_status", result.http_status},
                {"network_error", result.network_error},
                {"proxifier_hint", result.proxifier_hint},
                {"voices", json::array()},
            }.dump(), "application/json; charset=utf-8");
            return;
        }

        try {
            json voices = normalize_voices_payload(result.body);
            res.status = 200;
            res.set_content(json{
                {"ok", true},
                {"count", voices.size()},
                {"voices", std::move(voices)},
            }.dump(), "application/json; charset=utf-8");
        } catch (const std::exception &e) {
            res.status = 502;
            res.set_content(json{
                {"ok", false},
                {"error", std::string("Failed to parse Mistral voices response: ") + e.what()},
                {"voices", json::array()},
            }.dump(), "application/json; charset=utf-8");
        }
    });

    server_->Post("/api/preview", [this](const httplib::Request &req, httplib::Response &res) {
        record_activity();
        if (!require_csrf(req, res)) return;
        res.set_header("Cache-Control", "no-store");

        try {
            json body = req.body.empty() ? json::object() : json::parse(req.body);
            if (!body.is_object()) {
                send_json_error(res, 400, "Request body must be a JSON object.");
                return;
            }

            std::string voice_id;
            if (auto it = body.find("voice_id"); it != body.end() && it->is_string()) {
                voice_id = trim_copy(it->get<std::string>());
            }
            if (voice_id.empty()) {
                send_json_error(res, 400, "Missing or empty 'voice_id'.");
                return;
            }

            std::string text = kDefaultPreviewPhrase;
            if (auto it = body.find("text"); it != body.end() && it->is_string()) {
                std::string t = trim_copy(it->get<std::string>());
                if (!t.empty()) text = std::move(t);
            }

            std::string source;
            const fs::path gd = current_game_dir(source);
            const StoragePaths paths = resolve_storage_paths(gd, options_.storage_env);
            MistralConfig cfg;
            std::error_code ec;
            if (fs::exists(paths.config_path, ec)) {
                cfg.load_from_file(paths.config_path, paths.log_dir, options_.api_key_sources);
            }
            const std::string raw_json_key = read_raw_json_api_key(paths.config_path);
            const std::string api_key = resolve_api_key_with_source(raw_json_key, options_.api_key_sources).key;
            if (api_key.empty()) {
                send_json_error(res, 400, "No Mistral API key configured.");
                return;
            }

            std::string model = cfg.model;
            if (auto it = body.find("model"); it != body.end()) {
                if (!it->is_string()) {
                    send_json_error(res, 400, "'model' must be a string.");
                    return;
                }
                std::string m = trim_copy(it->get<std::string>());
                if (!m.empty()) model = std::move(m);
            }

            bool clean_pocket_text = cfg.clean_pocket_text;
            if (auto it = body.find("clean_pocket_text"); it != body.end()) {
                if (!it->is_boolean()) {
                    send_json_error(res, 400, "'clean_pocket_text' must be a boolean.");
                    return;
                }
                clean_pocket_text = it->get<bool>();
            }

            SpeechConfig speech = cfg.speech;
            if (auto sit = body.find("speech"); sit != body.end()) {
                if (!sit->is_object()) {
                    send_json_error(res, 400, "'speech' must be an object.");
                    return;
                }
                if (auto it = sit->find("pace"); it != sit->end()) {
                    if (!it->is_string() || !is_valid_pace(trim_copy(it->get<std::string>()))) {
                        send_json_error(res, 400, "Invalid 'speech.pace' (expected 'normal', 'fast', or 'slow').");
                        return;
                    }
                    speech.pace = trim_copy(it->get<std::string>());
                }
                if (auto it = sit->find("insert_pauses"); it != sit->end()) {
                    if (!it->is_boolean()) {
                        send_json_error(res, 400, "'speech.insert_pauses' must be a boolean.");
                        return;
                    }
                    speech.insert_pauses = it->get<bool>();
                }
                if (auto it = sit->find("emergency_heuristics"); it != sit->end()) {
                    if (!it->is_boolean()) {
                        send_json_error(res, 400, "'speech.emergency_heuristics' must be a boolean.");
                        return;
                    }
                    speech.emergency_heuristics = it->get<bool>();
                }
                if (auto it = sit->find("expressiveness"); it != sit->end()) {
                    std::string err;
                    if (!parse_expressiveness_json(*it, speech.expressiveness, err)) {
                        send_json_error(res, 400, err);
                        return;
                    }
                }
            }

            std::optional<double> expr = speech.expressiveness;
            if (auto it = body.find("expressiveness"); it != body.end()) {
                std::string err;
                if (!parse_expressiveness_json(*it, expr, err)) {
                    send_json_error(res, 400, err);
                    return;
                }
            }

            TtsRequest tts_req;
            tts_req.api_key = api_key;
            tts_req.model = model;
            tts_req.voice_id = voice_id;
            tts_req.text = apply_text_pipeline(text, clean_pocket_text, speech);
            tts_req.expressiveness = expr;

            const MistralPreviewResult result = synthesize_mistral_wav(tts_req, options_.mistral_endpoint);
            if (!result.ok) {
                res.status = upstream_error_status(result.http_status);
                res.set_content(json{
                    {"ok", false},
                    {"error", result.message},
                    {"http_status", result.http_status},
                    {"network_error", result.network_error},
                    {"proxifier_hint", result.proxifier_hint},
                }.dump(), "application/json; charset=utf-8");
                return;
            }

            std::string wav_str(reinterpret_cast<const char *>(result.wav_bytes.data()),
                                result.wav_bytes.size());
            res.status = 200;
            res.set_content(std::move(wav_str), "audio/wav");
        } catch (const std::exception &e) {
            send_json_error(res, 400, e.what());
        }
    });

    server_->Post("/api/cache/clear", [this](const httplib::Request &req, httplib::Response &res) {
        record_activity();
        if (!require_csrf(req, res)) return;
        res.set_header("Cache-Control", "no-store");

        std::string source;
        const fs::path gd = current_game_dir(source);
        const StoragePaths paths = resolve_storage_paths(gd, options_.storage_env);

        MistralConfig cfg;
        std::error_code ec;
        if (fs::exists(paths.config_path, ec)) {
            cfg.load_from_file(paths.config_path, paths.log_dir, options_.api_key_sources);
        }
        const fs::path cache_dir = cfg.resolve_cache_path(paths);
        const CacheClearResult cleared = clear_pcm_cache(cache_dir);
        const CacheStats remaining = compute_cache_stats(cache_dir);

        res.status = 200;
        res.set_content(json{
            {"ok", true},
            {"files_removed", cleared.files_removed},
            {"bytes_removed", cleared.bytes_removed},
            {"cache_dir", cache_dir.u8string()},
            {"cache_files", remaining.files},
            {"cache_bytes", remaining.bytes},
            {"cache_max_mb", cfg.cache_max_mb},
            {"cache_enabled", cfg.cache_enabled},
        }.dump(), "application/json; charset=utf-8");
    });

    server_->Get("/api/logs", [this](const httplib::Request &req, httplib::Response &res) {
        record_activity();
        res.set_header("Cache-Control", "no-store");

        int max_lines = 200;
        if (req.has_param("lines")) {
            try {
                const int parsed = std::stoi(req.get_param_value("lines"));
                max_lines = std::max(1, std::min(parsed, 2000));
            } catch (...) {
                max_lines = 200;
            }
        }

        std::string source;
        const fs::path gd = current_game_dir(source);
        const StoragePaths paths = resolve_storage_paths(gd, options_.storage_env);
        const fs::path log_path = paths.log_dir / L"mistral_voice.log";

        const std::string raw_json_key = read_raw_json_api_key(paths.config_path);
        std::vector<std::string> known_keys;
        auto add_known_key = [&known_keys](const std::string &k) {
            std::string trimmed = trim_copy(k);
            if (!trimmed.empty() && std::find(known_keys.begin(), known_keys.end(), trimmed) == known_keys.end()) {
                known_keys.push_back(std::move(trimmed));
            }
        };
        add_known_key(raw_json_key);
        if (options_.api_key_sources.read_credential) add_known_key(options_.api_key_sources.read_credential());
        if (options_.api_key_sources.read_process_env) add_known_key(options_.api_key_sources.read_process_env());
        if (options_.api_key_sources.read_hkcu_env) add_known_key(options_.api_key_sources.read_hkcu_env());

        std::error_code ec;
        if (!fs::exists(log_path, ec) || !fs::is_regular_file(log_path, ec)) {
            res.status = 200;
            res.set_content(json{
                {"ok", true},
                {"exists", false},
                {"log_path", log_path.u8string()},
                {"total_lines", 0},
                {"returned_lines", 0},
                {"lines", json::array()},
                {"text", ""},
            }.dump(), "application/json; charset=utf-8");
            return;
        }

        std::ifstream in(log_path, std::ios::binary);
        if (!in) {
            send_json_error(res, 500, "Failed to read mistral_voice.log.");
            return;
        }

        std::deque<std::string> tail_lines;
        size_t total = 0;
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            ++total;
            tail_lines.push_back(std::move(line));
            if (tail_lines.size() > static_cast<size_t>(max_lines)) {
                tail_lines.pop_front();
            }
        }

        json redacted_lines = json::array();
        std::string joined;
        for (const auto &raw_line : tail_lines) {
            std::string safe = redact_log_secrets(raw_line, known_keys);
            if (!joined.empty()) joined.push_back('\n');
            joined += safe;
            redacted_lines.push_back(std::move(safe));
        }

        res.status = 200;
        res.set_content(json{
            {"ok", true},
            {"exists", true},
            {"log_path", log_path.u8string()},
            {"total_lines", total},
            {"returned_lines", redacted_lines.size()},
            {"lines", std::move(redacted_lines)},
            {"text", std::move(joined)},
        }.dump(), "application/json; charset=utf-8");
    });

    server_->Post("/api/game-dir", [this](const httplib::Request &req, httplib::Response &res) {
        record_activity();
        if (!require_csrf(req, res)) return;
        try {
            json body = json::parse(req.body);
            if (!body.contains("game_dir") || !body["game_dir"].is_string()) {
                res.status = 400;
                res.set_content(json{{"ok", false}, {"error", "Missing 'game_dir' string."}}.dump(),
                                "application/json; charset=utf-8");
                return;
            }
            const std::string raw_dir = body["game_dir"].get<std::string>();
            const fs::path candidate = fs::u8path(raw_dir).lexically_normal();
            std::error_code ec;
            if (raw_dir.empty() || !fs::exists(candidate, ec) || !fs::is_directory(candidate, ec)) {
                res.status = 400;
                res.set_content(json{{"ok", false}, {"error", "Directory does not exist."}}.dump(),
                                "application/json; charset=utf-8");
                return;
            }
            {
                std::lock_guard<std::mutex> lk(state_mu_);
                manual_game_dir_ = candidate;
            }
            save_persisted_state();
            json out = json::parse(build_status_json());
            out["ok"] = true;
            res.set_content(out.dump(), "application/json; charset=utf-8");
        } catch (const std::exception &e) {
            res.status = 400;
            res.set_content(json{{"ok", false}, {"error", e.what()}}.dump(),
                            "application/json; charset=utf-8");
        }
    });

    server_->Post("/api/install", [this](const httplib::Request &req, httplib::Response &res) {
        record_activity();
        if (!require_csrf(req, res)) return;
        std::string source;
        const fs::path gd = current_game_dir(source);
        const DllActionResult act = install_or_reapply_dll(gd, options_.payload_dll);
        json out = inspection_to_json(act.inspection);
        out["ok"] = act.ok;
        out["backup_updated"] = act.backup_updated;
        out["message"] = act.message;
        out["game_dir"] = gd.u8string();
        out["game_dir_source"] = source;
        res.status = act.ok ? 200 : 400;
        res.set_content(out.dump(), "application/json; charset=utf-8");
    });

    server_->Post("/api/restore", [this](const httplib::Request &req, httplib::Response &res) {
        record_activity();
        if (!require_csrf(req, res)) return;
        std::string source;
        const fs::path gd = current_game_dir(source);
        const DllActionResult act = restore_original_dll(gd, options_.payload_dll);
        json out = inspection_to_json(act.inspection);
        out["ok"] = act.ok;
        out["message"] = act.message;
        out["game_dir"] = gd.u8string();
        out["game_dir_source"] = source;
        res.status = act.ok ? 200 : 400;
        res.set_content(out.dump(), "application/json; charset=utf-8");
    });

    server_->Get("/api/events", [this](const httplib::Request &, httplib::Response &res) {
        res.set_header("Cache-Control", "no-store");
        res.set_header("Connection", "keep-alive");

        struct ClientCounter {
            std::atomic<int> &active;
            explicit ClientCounter(std::atomic<int> &a) : active(a) {
                active.fetch_add(1, std::memory_order_relaxed);
            }
            ~ClientCounter() {
                active.fetch_sub(1, std::memory_order_relaxed);
            }
        };

        auto counter = std::make_shared<ClientCounter>(active_clients_);
        ever_connected_.store(true, std::memory_order_relaxed);
        record_activity();

        res.set_chunked_content_provider(
            "text/event-stream; charset=utf-8",
            [this, counter](size_t offset, httplib::DataSink &sink) {
                if (stop_requested_.load(std::memory_order_relaxed)) {
                    return false;
                }
                if (offset == 0) {
                    const std::string init = "event: connected\ndata: ok\n\n";
                    if (!sink.write(init.data(), init.size())) {
                        return false;
                    }
                    record_activity();
                    return true;
                }
                // Sleep briefly in small slices so shutdown is responsive.
                for (int i = 0; i < 10; ++i) {
                    if (stop_requested_.load(std::memory_order_relaxed)) {
                        return false;
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
                }
                const std::string ping = ": ping\n\n";
                if (!sink.write(ping.data(), ping.size())) {
                    return false;
                }
                record_activity();
                return true;
            },
            [this, counter](bool) {
                record_activity();
            });
    });

    server_->Post("/api/shutdown", [this](const httplib::Request &req, httplib::Response &res) {
        if (!require_csrf(req, res)) return;
        res.set_content(json{{"ok", true}}.dump(), "application/json; charset=utf-8");
        const int64_t deadline = steady_now_ns() +
            std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::milliseconds(40)).count();
        shutdown_at_ns_.store(deadline, std::memory_order_relaxed);
    });
}

bool CompanionServer::start() {
    if (running_.load(std::memory_order_relaxed)) return true;

    int bound_port = server_->bind_to_any_port("127.0.0.1");
    if (bound_port <= 0) {
        return false;
    }

    port_.store(bound_port, std::memory_order_relaxed);
    stop_requested_.store(false, std::memory_order_relaxed);
    shutdown_at_ns_.store(0, std::memory_order_relaxed);
    running_.store(true, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lk(exit_mu_);
        exited_ = false;
    }

    listen_thread_ = std::thread([this]() {
        server_->listen_after_bind();
        running_.store(false, std::memory_order_relaxed);
        stop_requested_.store(true, std::memory_order_relaxed);
        if (options_.on_exit) {
            options_.on_exit();
        }
        {
            std::lock_guard<std::mutex> lk(exit_mu_);
            exited_ = true;
        }
        exit_cv_.notify_all();
    });

    watchdog_thread_ = std::thread([this]() {
        const int64_t timeout_ns =
            std::chrono::duration_cast<std::chrono::nanoseconds>(options_.auto_exit_timeout)
                .count();
        while (!stop_requested_.load(std::memory_order_relaxed) &&
               running_.load(std::memory_order_relaxed)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
            const int64_t now = steady_now_ns();
            const int64_t shutdown_at = shutdown_at_ns_.load(std::memory_order_relaxed);
            if (shutdown_at > 0 && now >= shutdown_at) {
                stop_requested_.store(true, std::memory_order_relaxed);
                server_->stop();
                break;
            }
            if (timeout_ns > 0 &&
                ever_connected_.load(std::memory_order_relaxed) &&
                active_clients_.load(std::memory_order_relaxed) == 0) {
                const int64_t elapsed = now - last_activity_ns_.load(std::memory_order_relaxed);
                if (elapsed >= timeout_ns) {
                    stop_requested_.store(true, std::memory_order_relaxed);
                    server_->stop();
                    break;
                }
            }
        }
    });

    return true;
}

void CompanionServer::wait_for_exit() {
    std::unique_lock<std::mutex> lk(exit_mu_);
    exit_cv_.wait(lk, [this]() { return exited_; });
    if (listen_thread_.joinable()) listen_thread_.join();
    if (watchdog_thread_.joinable()) watchdog_thread_.join();
}

void CompanionServer::stop() {
    stop_requested_.store(true, std::memory_order_relaxed);
    if (server_) {
        server_->stop();
    }
    if (listen_thread_.joinable()) {
        listen_thread_.join();
    }
    if (watchdog_thread_.joinable()) {
        watchdog_thread_.join();
    }
    running_.store(false, std::memory_order_relaxed);
}

} // namespace luaw
