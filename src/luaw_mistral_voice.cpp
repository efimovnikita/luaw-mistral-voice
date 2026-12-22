// Drop-in replacement for Line Up and Wait's libluawvoice GDExtension
// Replaces local Kyutai Pocket TTS with Mistral Voxtral TTS (voxtral-mini-tts-2603)
// Zero external dependencies beyond Windows WinHTTP & standard C++17.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace fs = std::filesystem;

// ============================================================================
// Minimal Godot 4 GDExtension C API definitions (ABI-stable across Godot 4.2-4.8)
// ============================================================================
extern "C" {

typedef uint8_t GDExtensionBool;
typedef int64_t GDExtensionInt;
typedef void *GDExtensionVariantPtr;
typedef const void *GDExtensionConstVariantPtr;
typedef void *GDExtensionUninitializedVariantPtr;
typedef void *GDExtensionStringNamePtr;
typedef const void *GDExtensionConstStringNamePtr;
typedef void *GDExtensionUninitializedStringNamePtr;
typedef void *GDExtensionStringPtr;
typedef const void *GDExtensionConstStringPtr;
typedef void *GDExtensionUninitializedStringPtr;
typedef void *GDExtensionObjectPtr;
typedef const void *GDExtensionConstObjectPtr;
typedef void *GDExtensionTypePtr;
typedef const void *GDExtensionConstTypePtr;
typedef void *GDExtensionUninitializedTypePtr;
typedef void *GDExtensionMethodBindPtr;
typedef void *GDExtensionClassInstancePtr;
typedef void *GDExtensionClassLibraryPtr;

typedef enum {
    GDEXTENSION_VARIANT_TYPE_NIL = 0,
    GDEXTENSION_VARIANT_TYPE_BOOL = 1,
    GDEXTENSION_VARIANT_TYPE_INT = 2,
    GDEXTENSION_VARIANT_TYPE_FLOAT = 3,
    GDEXTENSION_VARIANT_TYPE_STRING = 4,
    GDEXTENSION_VARIANT_TYPE_STRING_NAME = 21,
    GDEXTENSION_VARIANT_TYPE_DICTIONARY = 27,
    GDEXTENSION_VARIANT_TYPE_ARRAY = 28,
    GDEXTENSION_VARIANT_TYPE_PACKED_BYTE_ARRAY = 29,
} GDExtensionVariantType;

typedef enum {
    GDEXTENSION_CALL_OK = 0,
    GDEXTENSION_CALL_ERROR_INVALID_METHOD,
    GDEXTENSION_CALL_ERROR_INVALID_ARGUMENT,
    GDEXTENSION_CALL_ERROR_TOO_MANY_ARGUMENTS,
    GDEXTENSION_CALL_ERROR_TOO_FEW_ARGUMENTS,
    GDEXTENSION_CALL_ERROR_INSTANCE_IS_NULL,
    GDEXTENSION_CALL_ERROR_METHOD_NOT_CONST,
} GDExtensionCallErrorType;

typedef struct {
    GDExtensionCallErrorType error;
    int32_t argument;
    int32_t expected;
} GDExtensionCallError;

typedef enum {
    GDEXTENSION_INITIALIZATION_CORE = 0,
    GDEXTENSION_INITIALIZATION_SERVERS = 1,
    GDEXTENSION_INITIALIZATION_SCENE = 2,
    GDEXTENSION_INITIALIZATION_EDITOR = 3,
} GDExtensionInitializationLevel;

typedef struct {
    GDExtensionInitializationLevel minimum_initialization_level;
    void *userdata;
    void (*initialize)(void *userdata, GDExtensionInitializationLevel p_level);
    void (*deinitialize)(void *userdata, GDExtensionInitializationLevel p_level);
} GDExtensionInitialization;

typedef void (*GDExtensionInterfaceFunctionPtr)();
typedef GDExtensionInterfaceFunctionPtr (*GDExtensionInterfaceGetProcAddress)(const char *p_function_name);

typedef void (*GDExtensionVariantFromTypeConstructorFunc)(GDExtensionUninitializedVariantPtr, GDExtensionTypePtr);
typedef void (*GDExtensionTypeFromVariantConstructorFunc)(GDExtensionUninitializedTypePtr, GDExtensionVariantPtr);
typedef void (*GDExtensionPtrConstructor)(GDExtensionUninitializedTypePtr p_base, const GDExtensionConstTypePtr *p_args);
typedef void (*GDExtensionPtrDestructor)(GDExtensionTypePtr p_base);
typedef void (*GDExtensionPtrBuiltInMethod)(GDExtensionTypePtr p_base, const GDExtensionConstTypePtr *p_args, GDExtensionTypePtr r_return, int p_argument_count);

typedef struct {
    GDExtensionVariantType type;
    GDExtensionStringNamePtr name;
    GDExtensionStringNamePtr class_name;
    uint32_t hint;
    GDExtensionStringPtr hint_string;
    uint32_t usage;
} GDExtensionPropertyInfo;

typedef enum {
    GDEXTENSION_METHOD_ARGUMENT_METADATA_NONE = 0,
} GDExtensionClassMethodArgumentMetadata;

typedef enum {
    GDEXTENSION_METHOD_FLAG_NORMAL = 1,
} GDExtensionClassMethodFlags;

typedef void (*GDExtensionClassMethodCall)(void *method_userdata, GDExtensionClassInstancePtr p_instance, const GDExtensionConstVariantPtr *p_args, GDExtensionInt p_argument_count, GDExtensionVariantPtr r_return, GDExtensionCallError *r_error);
typedef void (*GDExtensionClassMethodPtrCall)(void *method_userdata, GDExtensionClassInstancePtr p_instance, const GDExtensionConstTypePtr *p_args, GDExtensionTypePtr r_ret);

typedef struct {
    GDExtensionStringNamePtr name;
    void *method_userdata;
    GDExtensionClassMethodCall call_func;
    GDExtensionClassMethodPtrCall ptrcall_func;
    uint32_t method_flags;
    GDExtensionBool has_return_value;
    GDExtensionPropertyInfo *return_value_info;
    GDExtensionClassMethodArgumentMetadata return_value_metadata;
    uint32_t argument_count;
    GDExtensionPropertyInfo *arguments_info;
    GDExtensionClassMethodArgumentMetadata *arguments_metadata;
    uint32_t default_argument_count;
    GDExtensionVariantPtr *default_arguments;
} GDExtensionClassMethodInfo;

typedef GDExtensionObjectPtr (*GDExtensionClassCreateInstance)(void *p_class_userdata);
typedef void (*GDExtensionClassFreeInstance)(void *p_class_userdata, GDExtensionClassInstancePtr p_instance);

// GDExtensionClassCreationInfo2 (Godot 4.2+, ABI-compatible through 4.8)
typedef struct {
    GDExtensionBool is_virtual;
    GDExtensionBool is_abstract;
    GDExtensionBool is_exposed;
    void *set_func;
    void *get_func;
    void *get_property_list_func;
    void *free_property_list_func;
    void *property_can_revert_func;
    void *property_get_revert_func;
    void *validate_property_func;
    void *notification_func;
    void *to_string_func;
    void *reference_func;
    void *unreference_func;
    GDExtensionClassCreateInstance create_instance_func;
    GDExtensionClassFreeInstance free_instance_func;
    void *recreate_instance_func;
    void *get_virtual_func;
    void *get_virtual_call_data_func;
    void *call_virtual_with_data_func;
    void *get_rid_func;
    void *class_userdata;
} GDExtensionClassCreationInfo2;

} // extern "C"

// ============================================================================
// Function pointers loaded from Godot via p_get_proc_address
// ============================================================================
struct GodotAPI {
    GDExtensionClassLibraryPtr library = nullptr;

    void (*string_new_with_utf8_chars_and_len)(GDExtensionUninitializedStringPtr, const char *, GDExtensionInt) = nullptr;
    GDExtensionInt (*string_to_utf8_chars)(GDExtensionConstStringPtr, char *, GDExtensionInt) = nullptr;
    void (*string_name_new_with_utf8_chars)(GDExtensionUninitializedStringNamePtr, const char *) = nullptr;

    GDExtensionVariantFromTypeConstructorFunc (*get_variant_from_type_constructor)(GDExtensionVariantType) = nullptr;
    GDExtensionTypeFromVariantConstructorFunc (*get_variant_to_type_constructor)(GDExtensionVariantType) = nullptr;
    GDExtensionPtrConstructor (*variant_get_ptr_constructor)(GDExtensionVariantType, int32_t) = nullptr;
    GDExtensionPtrDestructor (*variant_get_ptr_destructor)(GDExtensionVariantType) = nullptr;
    GDExtensionPtrBuiltInMethod (*variant_get_ptr_builtin_method)(GDExtensionVariantType, GDExtensionConstStringNamePtr, GDExtensionInt) = nullptr;
    void (*variant_new_nil)(GDExtensionUninitializedVariantPtr) = nullptr;
    void (*variant_destroy)(GDExtensionVariantPtr) = nullptr;
    GDExtensionVariantType (*variant_get_type)(GDExtensionConstVariantPtr) = nullptr;
    void (*variant_call)(GDExtensionVariantPtr, GDExtensionConstStringNamePtr, const GDExtensionConstVariantPtr *, GDExtensionInt, GDExtensionUninitializedVariantPtr, GDExtensionCallError *) = nullptr;

    uint8_t *(*packed_byte_array_operator_index)(GDExtensionTypePtr, GDExtensionInt) = nullptr;
    GDExtensionVariantPtr (*dictionary_operator_index)(GDExtensionTypePtr, GDExtensionConstVariantPtr) = nullptr;

    GDExtensionObjectPtr (*classdb_construct_object)(GDExtensionConstStringNamePtr) = nullptr;
    void (*object_set_instance)(GDExtensionObjectPtr, GDExtensionConstStringNamePtr, GDExtensionClassInstancePtr) = nullptr;
    void (*classdb_register_extension_class2)(GDExtensionClassLibraryPtr, GDExtensionConstStringNamePtr, GDExtensionConstStringNamePtr, const GDExtensionClassCreationInfo2 *) = nullptr;
    void (*classdb_register_extension_class_method)(GDExtensionClassLibraryPtr, GDExtensionConstStringNamePtr, const GDExtensionClassMethodInfo *) = nullptr;
    void (*classdb_register_extension_class_integer_constant)(GDExtensionClassLibraryPtr, GDExtensionConstStringNamePtr, GDExtensionConstStringNamePtr, GDExtensionConstStringNamePtr, GDExtensionInt, GDExtensionBool) = nullptr;
    void (*classdb_unregister_extension_class)(GDExtensionClassLibraryPtr, GDExtensionConstStringNamePtr) = nullptr;
    void (*print_warning)(const char *, const char *, const char *, int32_t, GDExtensionBool) = nullptr;

    // Cached constructors/destructors
    GDExtensionPtrDestructor dtor_string = nullptr;
    GDExtensionPtrDestructor dtor_string_name = nullptr;
    GDExtensionPtrDestructor dtor_pba = nullptr;
    GDExtensionPtrDestructor dtor_dict = nullptr;
    GDExtensionPtrConstructor ctor_pba = nullptr;
    GDExtensionPtrConstructor ctor_dict = nullptr;
    GDExtensionPtrBuiltInMethod pba_resize = nullptr;

    GDExtensionVariantFromTypeConstructorFunc var_from_bool = nullptr;
    GDExtensionVariantFromTypeConstructorFunc var_from_int = nullptr;
    GDExtensionVariantFromTypeConstructorFunc var_from_float = nullptr;
    GDExtensionVariantFromTypeConstructorFunc var_from_string = nullptr;
    GDExtensionVariantFromTypeConstructorFunc var_from_pba = nullptr;
    GDExtensionVariantFromTypeConstructorFunc var_from_dict = nullptr;

    GDExtensionTypeFromVariantConstructorFunc var_to_int = nullptr;
    GDExtensionTypeFromVariantConstructorFunc var_to_float = nullptr;
    GDExtensionTypeFromVariantConstructorFunc var_to_string = nullptr;
    GDExtensionTypeFromVariantConstructorFunc var_to_pba = nullptr;
};

static GodotAPI g_api;
static HMODULE g_hModule = nullptr;

// Helper opaque storage for Godot value types (8 bytes on x86_64; 32 bytes is ample)
struct GdString {
    alignas(8) uint8_t data[32]{};
    GdString() { g_api.string_new_with_utf8_chars_and_len(data, "", 0); }
    explicit GdString(const std::string &s) {
        g_api.string_new_with_utf8_chars_and_len(data, s.c_str(), static_cast<GDExtensionInt>(s.size()));
    }
    ~GdString() {
        if (g_api.dtor_string) g_api.dtor_string(data);
    }
    GdString(const GdString &) = delete;
    GdString &operator=(const GdString &) = delete;
};

struct GdStringName {
    alignas(8) uint8_t data[32]{};
    explicit GdStringName(const char *s) {
        g_api.string_name_new_with_utf8_chars(data, s);
    }
    ~GdStringName() {
        if (g_api.dtor_string_name) g_api.dtor_string_name(data);
    }
    GdStringName(const GdStringName &) = delete;
    GdStringName &operator=(const GdStringName &) = delete;
};

static std::string variant_to_std_string(GDExtensionConstVariantPtr v) {
    if (!v || g_api.variant_get_type(v) != GDEXTENSION_VARIANT_TYPE_STRING) return "";
    alignas(8) uint8_t sbuf[32]{};
    g_api.var_to_string(sbuf, const_cast<GDExtensionVariantPtr>(v));
    GDExtensionInt len = g_api.string_to_utf8_chars(sbuf, nullptr, 0);
    std::string out;
    if (len > 0) {
        out.resize(static_cast<size_t>(len));
        g_api.string_to_utf8_chars(sbuf, out.data(), len);
    }
    g_api.dtor_string(sbuf);
    return out;
}

static int64_t variant_to_int64(GDExtensionConstVariantPtr v) {
    if (!v) return 0;
    auto t = g_api.variant_get_type(v);
    if (t == GDEXTENSION_VARIANT_TYPE_INT) {
        int64_t val = 0;
        g_api.var_to_int(&val, const_cast<GDExtensionVariantPtr>(v));
        return val;
    }
    if (t == GDEXTENSION_VARIANT_TYPE_FLOAT) {
        double val = 0.0;
        g_api.var_to_float(&val, const_cast<GDExtensionVariantPtr>(v));
        return static_cast<int64_t>(val);
    }
    return 0;
}

static void set_return_bool(GDExtensionVariantPtr r_ret, bool val) {
    GDExtensionBool b = val ? 1 : 0;
    g_api.var_from_bool(r_ret, &b);
}

static void set_return_int(GDExtensionVariantPtr r_ret, int64_t val) {
    g_api.var_from_int(r_ret, &val);
}

static void set_return_float(GDExtensionVariantPtr r_ret, double val) {
    g_api.var_from_float(r_ret, &val);
}

static void set_return_string(GDExtensionVariantPtr r_ret, const std::string &s) {
    GdString gs(s);
    g_api.var_from_string(r_ret, gs.data);
}

static void set_return_pba(GDExtensionVariantPtr r_ret, const std::vector<uint8_t> &bytes) {
    alignas(8) uint8_t pba[32]{};
    g_api.ctor_pba(pba, nullptr);
    if (!bytes.empty()) {
        if (g_api.pba_resize) {
            int64_t sz = static_cast<int64_t>(bytes.size());
            const GDExtensionConstTypePtr args[1] = { &sz };
            int64_t ret = 0;
            g_api.pba_resize(pba, args, &ret, 1);
            uint8_t *dst = g_api.packed_byte_array_operator_index(pba, 0);
            if (dst) std::memcpy(dst, bytes.data(), bytes.size());
        } else if (g_api.variant_call) {
            alignas(8) uint8_t pba_var[64]{};
            g_api.var_from_pba(pba_var, pba);
            g_api.dtor_pba(pba);

            alignas(8) uint8_t sz_var[64]{};
            set_return_int(sz_var, static_cast<int64_t>(bytes.size()));
            const GDExtensionConstVariantPtr args[1] = { sz_var };
            alignas(8) uint8_t dummy_ret[64]{};
            GDExtensionCallError ce{};
            GdStringName resize_sn("resize");
            g_api.variant_call(pba_var, resize_sn.data, args, 1, dummy_ret, &ce);
            g_api.variant_destroy(dummy_ret);
            g_api.variant_destroy(sz_var);

            g_api.var_to_pba(pba, pba_var);
            g_api.variant_destroy(pba_var);
            uint8_t *dst = g_api.packed_byte_array_operator_index(pba, 0);
            if (dst) std::memcpy(dst, bytes.data(), bytes.size());
        }
    }
    g_api.var_from_pba(r_ret, pba);
    g_api.dtor_pba(pba);
}

static void set_return_about_dict(GDExtensionVariantPtr r_ret, double made_sec, int64_t chunks) {
    alignas(8) uint8_t dict[32]{};
    g_api.ctor_dict(dict, nullptr);

    auto put_kv = [&](const char *key, auto setter) {
        alignas(8) uint8_t kvar[64]{};
        set_return_string(kvar, key);
        GDExtensionVariantPtr slot = g_api.dictionary_operator_index(dict, kvar);
        if (slot) {
            g_api.variant_destroy(slot);
            setter(slot);
        }
        g_api.variant_destroy(kvar);
    };

    put_kv("made_sec", [&](GDExtensionVariantPtr slot) { set_return_float(slot, made_sec); });
    put_kv("chunks", [&](GDExtensionVariantPtr slot) { set_return_int(slot, chunks); });

    g_api.var_from_dict(r_ret, dict);
    g_api.dtor_dict(dict);
}

// ============================================================================
// Utilities: Logging, Paths, Env/Registry API Key, JSON, Base64, FNV-1a Hash
// ============================================================================
static fs::path get_dll_dir() {
    wchar_t buf[MAX_PATH * 4]{};
    if (g_hModule && GetModuleFileNameW(g_hModule, buf, static_cast<DWORD>(std::size(buf))) > 0) {
        return fs::path(buf).parent_path();
    }
    return fs::current_path();
}

static std::mutex g_log_mutex;
static void log_line(const std::string &msg) {
    std::lock_guard<std::mutex> lk(g_log_mutex);
    try {
        auto now = std::chrono::system_clock::now();
        std::time_t tt = std::chrono::system_clock::to_time_t(now);
        std::tm tm_val{};
        localtime_s(&tm_val, &tt);
        std::ofstream f(get_dll_dir() / L"mistral_voice.log", std::ios::app);
        if (f) {
            f << std::put_time(&tm_val, "%Y-%m-%d %H:%M:%S") << " " << msg << "\n";
        }
    } catch (...) {
    }
}

static std::string read_env_api_key() {
    char buf[512]{};
    DWORD n = GetEnvironmentVariableA("MISTRAL_API_KEY", buf, sizeof(buf));
    if (n > 0 && n < sizeof(buf)) {
        std::string s(buf, n);
        while (!s.empty() && (s.back() == ' ' || s.back() == '\r' || s.back() == '\n')) s.pop_back();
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
                while (!s.empty() && (s.back() == ' ' || s.back() == '\r' || s.back() == '\n')) s.pop_back();
                if (!s.empty()) return s;
            }
        } else {
            RegCloseKey(hKey);
        }
    }
    return "";
}

static std::string json_escape(const std::string &in) {
    std::string out;
    out.reserve(in.size() + 16);
    for (unsigned char c : in) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char tmp[8];
                    std::snprintf(tmp, sizeof(tmp), "\\u%04x", c);
                    out += tmp;
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    return out;
}

static std::vector<uint8_t> base64_decode(const std::string &in) {
    static const int8_t T[256] = {
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,62,-1,-1,-1,63,
        52,53,54,55,56,57,58,59,60,61,-1,-1,-1,-1,-1,-1,
        -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9,10,11,12,13,14,
        15,16,17,18,19,20,21,22,23,24,25,-1,-1,-1,-1,-1,
        -1,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,
        41,42,43,44,45,46,47,48,49,50,51,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1
    };
    std::vector<uint8_t> out;
    out.reserve((in.size() * 3) / 4);
    int val = 0, valb = -8;
    for (unsigned char c : in) {
        if (c == '=') break;
        int d = T[c];
        if (d == -1) continue;
        val = (val << 6) + d;
        valb += 6;
        if (valb >= 0) {
            out.push_back(static_cast<uint8_t>((val >> valb) & 0xFF));
            valb -= 8;
        }
    }
    return out;
}

static std::string fnv1a_hex(const std::string &s) {
    // 128-bit dual FNV-1a hash for collision-free cache filenames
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

// Extract string value for a JSON key (simple flat/nested string finder)
static bool json_extract_string(const std::string &json, const std::string &key, std::string &out, size_t start_pos = 0) {
    std::string pat = "\"" + key + "\"";
    size_t pos = json.find(pat, start_pos);
    if (pos == std::string::npos) return false;
    pos = json.find(':', pos + pat.size());
    if (pos == std::string::npos) return false;
    pos++;
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\r' || json[pos] == '\n')) pos++;
    if (pos >= json.size() || json[pos] != '"') return false;
    pos++;
    std::string res;
    while (pos < json.size()) {
        char c = json[pos++];
        if (c == '\\' && pos < json.size()) {
            char n = json[pos++];
            if (n == '"' || n == '\\' || n == '/') res.push_back(n);
            else if (n == 'n') res.push_back('\n');
            else if (n == 'r') res.push_back('\r');
            else if (n == 't') res.push_back('\t');
            else res.push_back(n);
        } else if (c == '"') {
            out = std::move(res);
            return true;
        } else {
            res.push_back(c);
        }
    }
    return false;
}

static bool json_extract_bool(const std::string &json, const std::string &key, bool &out) {
    std::string pat = "\"" + key + "\"";
    size_t pos = json.find(pat);
    if (pos == std::string::npos) return false;
    pos = json.find(':', pos + pat.size());
    if (pos == std::string::npos) return false;
    pos++;
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\r' || json[pos] == '\n')) pos++;
    if (json.compare(pos, 4, "true") == 0) { out = true; return true; }
    if (json.compare(pos, 5, "false") == 0) { out = false; return true; }
    return false;
}

// ============================================================================
// Configuration (mistral_voice.json)
// ============================================================================
struct MistralConfig {
    std::string api_key;
    std::string model = "voxtral-mini-tts-2603";
    bool cache_enabled = true;
    bool clean_pocket_text = true;
    std::string cache_dir = "mistral_voice_cache";
    std::unordered_map<std::string, std::string> voices = {
        {"george",      "gb_oliver_neutral"},  // UK male
        {"michael",     "en_paul_neutral"},    // US male
        {"bill_boerst", "en_paul_cheerful"},   // US male (cheerful)
        {"eve",         "gb_jane_confident"},  // EN female (confident)
        {"mary",        "gb_oliver_confident"}, // UK male (confident)
        {"jane",        "gb_jane_neutral"},    // EN female
    };

    void load_or_create(const fs::path &dir) {
        fs::path cfg_path = dir / L"mistral_voice.json";
        if (!fs::exists(cfg_path)) {
            std::ofstream f(cfg_path);
            if (f) {
                f << "{\n"
                  << "  \"api_key\": \"\",\n"
                  << "  \"model\": \"voxtral-mini-tts-2603\",\n"
                  << "  \"cache_enabled\": true,\n"
                  << "  \"cache_dir\": \"mistral_voice_cache\",\n"
                  << "  \"clean_pocket_text\": true,\n"
                  << "  \"voices\": {\n"
                  << "    \"george\": \"gb_oliver_neutral\",\n"
                  << "    \"michael\": \"en_paul_neutral\",\n"
                  << "    \"bill_boerst\": \"en_paul_cheerful\",\n"
                  << "    \"eve\": \"gb_jane_confident\",\n"
                  << "    \"mary\": \"gb_oliver_confident\",\n"
                  << "    \"jane\": \"gb_jane_neutral\"\n"
                  << "  }\n"
                  << "}\n";
            }
        } else {
            std::ifstream f(cfg_path);
            if (f) {
                std::stringstream ss;
                ss << f.rdbuf();
                std::string txt = ss.str();
                std::string tmp;
                if (json_extract_string(txt, "api_key", tmp) && !tmp.empty()) api_key = tmp;
                if (json_extract_string(txt, "model", tmp) && !tmp.empty()) model = tmp;
                if (json_extract_string(txt, "cache_dir", tmp) && !tmp.empty()) cache_dir = tmp;
                json_extract_bool(txt, "cache_enabled", cache_enabled);
                json_extract_bool(txt, "clean_pocket_text", clean_pocket_text);

                size_t vpos = txt.find("\"voices\"");
                if (vpos != std::string::npos) {
                    size_t bopen = txt.find('{', vpos);
                    size_t bclose = txt.find('}', bopen);
                    if (bopen != std::string::npos && bclose != std::string::npos) {
                        std::string vblock = txt.substr(bopen, bclose - bopen + 1);
                        for (auto &[k, v] : voices) {
                            if (json_extract_string(vblock, k, tmp) && !tmp.empty()) {
                                v = tmp;
                            }
                        }
                    }
                }
            }
        }
        if (api_key.empty()) {
            api_key = read_env_api_key();
        }
    }
};

// Reverse Pocket TTS phonetic hacks so Mistral pronounces natural English words cleanly
static std::string clean_pocket_rewrites(std::string s) {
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

// Extract raw 16-bit mono PCM bytes from WAV buffer
static bool extract_wav_pcm(const std::vector<uint8_t> &wav, std::vector<uint8_t> &pcm_out) {
    if (wav.size() < 44) return false;
    if (std::memcmp(wav.data(), "RIFF", 4) != 0 || std::memcmp(wav.data() + 8, "WAVE", 4) != 0) {
        return false;
    }
    size_t pos = 12;
    while (pos + 8 <= wav.size()) {
        uint32_t chunk_sz = 0;
        std::memcpy(&chunk_sz, wav.data() + pos + 4, 4);
        if (std::memcmp(wav.data() + pos, "data", 4) == 0) {
            size_t data_start = pos + 8;
            size_t avail = wav.size() - data_start;
            size_t take_sz = (chunk_sz > 0 && chunk_sz <= avail) ? chunk_sz : avail;
            pcm_out.assign(wav.begin() + data_start, wav.begin() + data_start + take_sz);
            return !pcm_out.empty();
        }
        pos += 8 + chunk_sz + (chunk_sz & 1);
    }
    return false;
}

// Call Mistral /v1/audio/speech via WinHTTP and return raw 16-bit 24kHz mono PCM
static bool call_mistral_tts(const std::string &api_key,
                             const std::string &model,
                             const std::string &voice_id,
                             const std::string &text,
                             std::vector<uint8_t> &pcm_out,
                             std::string &err_out) {
    std::string payload = "{\"model\":\"" + json_escape(model) +
                          "\",\"input\":\"" + json_escape(text) +
                          "\",\"voice_id\":\"" + json_escape(voice_id) +
                          "\",\"response_format\":\"wav\"}";

    HINTERNET hSession = WinHttpOpen(L"LUAW-MistralVoice/1.0",
                                     WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                     WINHTTP_NO_PROXY_NAME,
                                     WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) {
        err_out = "WinHttpOpen failed";
        return false;
    }

    WinHttpSetTimeouts(hSession, 10000, 10000, 15000, 45000);

    HINTERNET hConnect = WinHttpConnect(hSession, L"api.mistral.ai", INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        err_out = "WinHttpConnect failed";
        return false;
    }

    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"POST", L"/v1/audio/speech",
                                            nullptr, WINHTTP_NO_REFERER,
                                            WINHTTP_DEFAULT_ACCEPT_TYPES,
                                            WINHTTP_FLAG_SECURE);
    if (!hRequest) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        err_out = "WinHttpOpenRequest failed";
        return false;
    }

    std::wstring headers = L"Content-Type: application/json\r\nAuthorization: Bearer ";
    headers.reserve(headers.size() + api_key.size() + 4);
    for (char c : api_key) headers.push_back(static_cast<wchar_t>(static_cast<unsigned char>(c)));
    headers += L"\r\n";

    BOOL ok = WinHttpSendRequest(hRequest,
                                 headers.c_str(), static_cast<DWORD>(headers.size()),
                                 const_cast<char *>(payload.data()), static_cast<DWORD>(payload.size()),
                                 static_cast<DWORD>(payload.size()), 0);
    if (!ok || !WinHttpReceiveResponse(hRequest, nullptr)) {
        DWORD ec = GetLastError();
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        err_out = "WinHttp request failed (code " + std::to_string(ec) + ")";
        return false;
    }

    DWORD status_code = 0;
    DWORD sc_size = sizeof(status_code);
    WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status_code, &sc_size, WINHTTP_NO_HEADER_INDEX);

    std::string body;
    DWORD avail = 0;
    while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0) {
        size_t old_sz = body.size();
        body.resize(old_sz + avail);
        DWORD read_n = 0;
        if (!WinHttpReadData(hRequest, body.data() + old_sz, avail, &read_n)) break;
        body.resize(old_sz + read_n);
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);

    if (status_code != 200) {
        err_out = "Mistral HTTP " + std::to_string(status_code) + ": " + body.substr(0, 200);
        return false;
    }

    std::vector<uint8_t> wav_bytes;
    if (body.size() >= 4 && std::memcmp(body.data(), "RIFF", 4) == 0) {
        wav_bytes.assign(body.begin(), body.end());
    } else {
        std::string b64;
        if (!json_extract_string(body, "audio_data", b64) || b64.empty()) {
            err_out = "Missing audio_data in JSON response";
            return false;
        }
        wav_bytes = base64_decode(b64);
    }

    if (!extract_wav_pcm(wav_bytes, pcm_out)) {
        err_out = "Failed to extract WAV PCM data (" + std::to_string(wav_bytes.size()) + " bytes)";
        return false;
    }
    return true;
}

// ============================================================================
// PocketVoice Implementation
// ============================================================================
enum VoiceStatus : int64_t {
    STATUS_UNKNOWN = 0,
    STATUS_WAITING = 1,
    STATUS_MAKING  = 2,
    STATUS_MADE    = 3,
    STATUS_STOPPED = 4,
    STATUS_FAILED  = 5,
};

struct Job {
    int64_t id = 0;
    std::string voice;
    std::string text;
    VoiceStatus status = STATUS_WAITING;
    std::vector<uint8_t> pcm;
    double made_sec = 0.0;
    int64_t chunks = 1;
};

class PocketVoice {
public:
    PocketVoice() = default;
    ~PocketVoice() { shutdown(); }

    void add_voice(const std::string &name) {
        std::lock_guard<std::mutex> lk(mu_);
        registered_voices_.push_back(name);
    }

    void start() {
        auto t0 = std::chrono::steady_clock::now();
        std::lock_guard<std::mutex> lk(mu_);
        if (started_) return;

        base_dir_ = get_dll_dir();
        cfg_.load_or_create(base_dir_);

        if (cfg_.api_key.empty()) {
            failed_ = true;
            error_ = "MISTRAL_API_KEY is not set (set env var or api_key in mistral_voice.json).";
            log_line("ERROR: " + error_);
            return;
        }

        if (cfg_.cache_enabled) {
            cache_path_ = base_dir_ / fs::u8path(cfg_.cache_dir);
            std::error_code ec;
            fs::create_directories(cache_path_, ec);
        }

        shutdown_flag_ = false;
        started_ = true;
        ready_ = true;
        failed_ = false;
        load_seconds_ = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();

        // Launch 3 worker threads for concurrent pilot synthesis
        for (int i = 0; i < 3; ++i) {
            workers_.emplace_back([this]() { worker_loop(); });
        }

        log_line("Initialized Mistral Voxtral TTS (model=" + cfg_.model +
                 ", cache=" + (cfg_.cache_enabled ? "on" : "off") + ")");
    }

    bool ready() const {
        std::lock_guard<std::mutex> lk(mu_);
        return ready_;
    }

    bool failed() const {
        std::lock_guard<std::mutex> lk(mu_);
        return failed_;
    }

    std::string error() const {
        std::lock_guard<std::mutex> lk(mu_);
        return error_;
    }

    double load_seconds() const {
        std::lock_guard<std::mutex> lk(mu_);
        return load_seconds_;
    }

    std::string runtime_version() const {
        return "Mistral Voxtral TTS (" + cfg_.model + ")";
    }

    void say(int64_t id, const std::string &text, const std::string &voice) {
        {
            std::lock_guard<std::mutex> lk(mu_);
            auto job = std::make_shared<Job>();
            job->id = id;
            job->voice = voice;
            job->text = cfg_.clean_pocket_text ? clean_pocket_rewrites(text) : text;
            job->status = STATUS_WAITING;
            jobs_[id] = job;
            queue_.push_back(id);
        }
        cv_.notify_one();
    }

    int64_t status(int64_t id) const {
        std::lock_guard<std::mutex> lk(mu_);
        auto it = jobs_.find(id);
        if (it == jobs_.end()) return STATUS_UNKNOWN;
        return static_cast<int64_t>(it->second->status);
    }

    std::pair<double, int64_t> about(int64_t id) const {
        std::lock_guard<std::mutex> lk(mu_);
        auto it = jobs_.find(id);
        if (it == jobs_.end()) return {0.0, 0};
        return {it->second->made_sec, it->second->chunks};
    }

    std::vector<uint8_t> take(int64_t id) {
        std::lock_guard<std::mutex> lk(mu_);
        auto it = jobs_.find(id);
        if (it == jobs_.end() || it->second->status != STATUS_MADE) return {};
        return std::move(it->second->pcm);
    }

    void forget(int64_t id) {
        std::lock_guard<std::mutex> lk(mu_);
        auto it = jobs_.find(id);
        if (it != jobs_.end()) {
            it->second->status = STATUS_STOPPED;
            jobs_.erase(it);
        }
    }

    void stop() {
        std::lock_guard<std::mutex> lk(mu_);
        queue_.clear();
        for (auto &[id, job] : jobs_) {
            if (job->status == STATUS_WAITING || job->status == STATUS_MAKING) {
                job->status = STATUS_STOPPED;
            }
        }
        log_line("[STOP]  cleared pending jobs (workers kept alive)");
    }

    void shutdown() {
        {
            std::lock_guard<std::mutex> lk(mu_);
            if (shutdown_flag_) return;
            shutdown_flag_ = true;
            queue_.clear();
            for (auto &[id, job] : jobs_) {
                if (job->status == STATUS_WAITING || job->status == STATUS_MAKING) {
                    job->status = STATUS_STOPPED;
                }
            }
        }
        cv_.notify_all();
        for (auto &t : workers_) {
            if (t.joinable()) t.join();
        }
        workers_.clear();
    }

private:
    void worker_loop() {
        while (true) {
            std::shared_ptr<Job> job;
            {
                std::unique_lock<std::mutex> lk(mu_);
                cv_.wait(lk, [this]() { return shutdown_flag_ || !queue_.empty(); });
                if (shutdown_flag_) return;
                int64_t id = queue_.front();
                queue_.pop_front();
                auto it = jobs_.find(id);
                if (it == jobs_.end() || it->second->status == STATUS_STOPPED) continue;
                job = it->second;
                job->status = STATUS_MAKING;
            }

            auto t0 = std::chrono::steady_clock::now();

            // Resolve Mistral voice_id
            std::string mistral_voice = "en_paul_neutral";
            auto vit = cfg_.voices.find(job->voice);
            if (vit != cfg_.voices.end() && !vit->second.empty()) {
                mistral_voice = vit->second;
            }

            std::vector<uint8_t> pcm;
            bool ok = false;
            bool from_cache = false;
            fs::path cache_file;

            if (cfg_.cache_enabled) {
                std::string key = cfg_.model + "|" + mistral_voice + "|" + job->text;
                cache_file = cache_path_ / (fnv1a_hex(key) + ".pcm");
                std::ifstream cf(cache_file, std::ios::binary);
                if (cf) {
                    cf.seekg(0, std::ios::end);
                    auto sz = cf.tellg();
                    if (sz > 0) {
                        pcm.resize(static_cast<size_t>(sz));
                        cf.seekg(0, std::ios::beg);
                        cf.read(reinterpret_cast<char *>(pcm.data()), sz);
                        if (cf) {
                            ok = true;
                            from_cache = true;
                        }
                    }
                }
            }

            std::string err;
            if (!ok) {
                for (int attempt = 0; attempt < 2 && !ok; ++attempt) {
                    if (shutdown_flag_) break;
                    if (attempt > 0) std::this_thread::sleep_for(std::chrono::milliseconds(500));
                    ok = call_mistral_tts(cfg_.api_key, cfg_.model, mistral_voice, job->text, pcm, err);
                }
                if (ok && cfg_.cache_enabled && !cache_file.empty()) {
                    try {
                        fs::path tmp = cache_file;
                        tmp += ".tmp";
                        std::ofstream out(tmp, std::ios::binary);
                        if (out) {
                            out.write(reinterpret_cast<const char *>(pcm.data()), static_cast<std::streamsize>(pcm.size()));
                            out.close();
                            std::error_code ec;
                            fs::rename(tmp, cache_file, ec);
                            if (ec) fs::remove(tmp, ec);
                        }
                    } catch (...) {
                    }
                }
            }

            double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();

            {
                std::lock_guard<std::mutex> lk(mu_);
                if (job->status == STATUS_STOPPED) continue;
                job->made_sec = elapsed;
                if (ok && !pcm.empty()) {
                    job->pcm = std::move(pcm);
                    job->status = STATUS_MADE;
                } else {
                    job->status = STATUS_FAILED;
                }
            }

            if (ok) {
                double dur_sec = static_cast<double>(job->pcm.size()) / (24000.0 * 2.0);
                log_line((from_cache ? "[CACHE] " : "[API]   ") + job->voice + "->" + mistral_voice +
                         " (" + std::to_string(dur_sec).substr(0, 4) + "s in " +
                         std::to_string(elapsed).substr(0, 4) + "s): " + job->text);
            } else {
                log_line("[FAIL]  " + job->voice + "->" + mistral_voice + ": " + err);
            }
        }
    }

    mutable std::mutex mu_;
    std::condition_variable cv_;
    bool started_ = false;
    bool ready_ = false;
    bool failed_ = false;
    bool shutdown_flag_ = false;
    double load_seconds_ = 0.0;
    std::string error_;
    fs::path base_dir_;
    fs::path cache_path_;
    MistralConfig cfg_;
    std::vector<std::string> registered_voices_;
    std::unordered_map<int64_t, std::shared_ptr<Job>> jobs_;
    std::deque<int64_t> queue_;
    std::vector<std::thread> workers_;
};

// ============================================================================
// GDExtension ClassDB Bindings for PocketVoice
// ============================================================================
static GDExtensionObjectPtr pv_create_instance(void * /*userdata*/) {
    GdStringName parent_name("RefCounted");
    GdStringName class_name("PocketVoice");
    GDExtensionObjectPtr obj = g_api.classdb_construct_object(parent_name.data);
    PocketVoice *inst = new PocketVoice();
    g_api.object_set_instance(obj, class_name.data, inst);
    return obj;
}

static void pv_free_instance(void * /*userdata*/, GDExtensionClassInstancePtr p_instance) {
    delete static_cast<PocketVoice *>(p_instance);
}

enum MethodId : uintptr_t {
    M_ADD_VOICE = 1,
    M_START,
    M_READY,
    M_FAILED,
    M_ERROR,
    M_LOAD_SECONDS,
    M_RUNTIME_VERSION,
    M_SAY,
    M_STATUS,
    M_ABOUT,
    M_TAKE,
    M_FORGET,
    M_STOP,
};

static void pv_method_call(void *method_userdata,
                           GDExtensionClassInstancePtr p_instance,
                           const GDExtensionConstVariantPtr *p_args,
                           GDExtensionInt p_argument_count,
                           GDExtensionVariantPtr r_return,
                           GDExtensionCallError *r_error) {
    if (r_error) {
        r_error->error = GDEXTENSION_CALL_OK;
        r_error->argument = 0;
        r_error->expected = 0;
    }
    auto *pv = static_cast<PocketVoice *>(p_instance);
    if (!pv) {
        if (r_error) r_error->error = GDEXTENSION_CALL_ERROR_INSTANCE_IS_NULL;
        return;
    }

    auto mid = reinterpret_cast<uintptr_t>(method_userdata);
    switch (mid) {
        case M_ADD_VOICE:
            if (p_argument_count >= 1) pv->add_voice(variant_to_std_string(p_args[0]));
            g_api.variant_new_nil(r_return);
            break;
        case M_START:
            pv->start();
            g_api.variant_new_nil(r_return);
            break;
        case M_READY:
            set_return_bool(r_return, pv->ready());
            break;
        case M_FAILED:
            set_return_bool(r_return, pv->failed());
            break;
        case M_ERROR:
            set_return_string(r_return, pv->error());
            break;
        case M_LOAD_SECONDS:
            set_return_float(r_return, pv->load_seconds());
            break;
        case M_RUNTIME_VERSION:
            set_return_string(r_return, pv->runtime_version());
            break;
        case M_SAY:
            if (p_argument_count >= 3) {
                int64_t id = variant_to_int64(p_args[0]);
                std::string text = variant_to_std_string(p_args[1]);
                std::string voice = variant_to_std_string(p_args[2]);
                log_line("[SAY]   id=" + std::to_string(id) + " voice=" + voice + " text=" + text);
                pv->say(id, text, voice);
            } else {
                log_line("[SAY]   unexpected argc=" + std::to_string(p_argument_count));
            }
            g_api.variant_new_nil(r_return);
            break;
        case M_STATUS:
            set_return_int(r_return, p_argument_count >= 1 ? pv->status(variant_to_int64(p_args[0])) : STATUS_UNKNOWN);
            break;
        case M_ABOUT: {
            auto [sec, chunks] = p_argument_count >= 1 ? pv->about(variant_to_int64(p_args[0])) : std::make_pair(0.0, int64_t(0));
            set_return_about_dict(r_return, sec, chunks);
            break;
        }
        case M_TAKE: {
            auto pcm = p_argument_count >= 1 ? pv->take(variant_to_int64(p_args[0])) : std::vector<uint8_t>{};
            set_return_pba(r_return, pcm);
            break;
        }
        case M_FORGET:
            if (p_argument_count >= 1) pv->forget(variant_to_int64(p_args[0]));
            g_api.variant_new_nil(r_return);
            break;
        case M_STOP:
            pv->stop();
            g_api.variant_new_nil(r_return);
            break;
        default:
            g_api.variant_new_nil(r_return);
            break;
    }
}

static void pv_method_ptrcall(void *, GDExtensionClassInstancePtr, const GDExtensionConstTypePtr *, GDExtensionTypePtr) {
    // PocketSpeech calls all methods dynamically via engine.call(...)
}

static void bind_method(const GdStringName &class_name,
                        const char *method_name,
                        MethodId mid,
                        bool has_ret,
                        GDExtensionVariantType ret_type,
                        const std::vector<std::pair<const char *, GDExtensionVariantType>> &args) {
    GdStringName mname(method_name);
    GdStringName empty_sn("");
    GdString empty_str("");

    GDExtensionPropertyInfo ret_info{};
    ret_info.type = ret_type;
    ret_info.name = empty_sn.data;
    ret_info.class_name = empty_sn.data;
    ret_info.hint = 0;
    ret_info.hint_string = empty_str.data;
    ret_info.usage = (ret_type == GDEXTENSION_VARIANT_TYPE_NIL) ? 131072u : 6u; // NIL_IS_VARIANT or DEFAULT

    std::vector<std::unique_ptr<GdStringName>> arg_names;
    std::vector<GDExtensionPropertyInfo> arg_infos;
    std::vector<GDExtensionClassMethodArgumentMetadata> arg_meta;
    for (const auto &[aname, atype] : args) {
        arg_names.push_back(std::make_unique<GdStringName>(aname));
        GDExtensionPropertyInfo pi{};
        pi.type = atype;
        pi.name = arg_names.back()->data;
        pi.class_name = empty_sn.data;
        pi.hint = 0;
        pi.hint_string = empty_str.data;
        pi.usage = (atype == GDEXTENSION_VARIANT_TYPE_NIL) ? 131072u : 6u;
        arg_infos.push_back(pi);
        arg_meta.push_back(GDEXTENSION_METHOD_ARGUMENT_METADATA_NONE);
    }

    GDExtensionClassMethodInfo mi{};
    mi.name = mname.data;
    mi.method_userdata = reinterpret_cast<void *>(static_cast<uintptr_t>(mid));
    mi.call_func = pv_method_call;
    mi.ptrcall_func = pv_method_ptrcall;
    mi.method_flags = GDEXTENSION_METHOD_FLAG_NORMAL;
    mi.has_return_value = has_ret ? 1 : 0;
    mi.return_value_info = has_ret ? &ret_info : nullptr;
    mi.return_value_metadata = GDEXTENSION_METHOD_ARGUMENT_METADATA_NONE;
    mi.argument_count = static_cast<uint32_t>(arg_infos.size());
    mi.arguments_info = arg_infos.empty() ? nullptr : arg_infos.data();
    mi.arguments_metadata = arg_meta.empty() ? nullptr : arg_meta.data();
    mi.default_argument_count = 0;
    mi.default_arguments = nullptr;

    g_api.classdb_register_extension_class_method(g_api.library, class_name.data, &mi);
}

static void bind_int_const(const GdStringName &class_name, const char *const_name, int64_t value) {
    GdStringName empty_enum("");
    GdStringName cname(const_name);
    g_api.classdb_register_extension_class_integer_constant(g_api.library, class_name.data, empty_enum.data, cname.data, value, 0);
}

static void initialize_level(void * /*userdata*/, GDExtensionInitializationLevel p_level) {
    if (p_level != GDEXTENSION_INITIALIZATION_SCENE) return;

    GdStringName class_name("PocketVoice");
    GdStringName parent_name("RefCounted");

    GDExtensionClassCreationInfo2 ci{};
    ci.is_virtual = 0;
    ci.is_abstract = 0;
    ci.is_exposed = 1;
    ci.create_instance_func = pv_create_instance;
    ci.free_instance_func = pv_free_instance;

    g_api.classdb_register_extension_class2(g_api.library, class_name.data, parent_name.data, &ci);

    bind_method(class_name, "add_voice", M_ADD_VOICE, false, GDEXTENSION_VARIANT_TYPE_NIL,
                {{"name", GDEXTENSION_VARIANT_TYPE_STRING}, {"file", GDEXTENSION_VARIANT_TYPE_PACKED_BYTE_ARRAY}});
    bind_method(class_name, "start", M_START, false, GDEXTENSION_VARIANT_TYPE_NIL,
                {{"onnxruntime", GDEXTENSION_VARIANT_TYPE_STRING},
                 {"text", GDEXTENSION_VARIANT_TYPE_PACKED_BYTE_ARRAY},
                 {"lm", GDEXTENSION_VARIANT_TYPE_PACKED_BYTE_ARRAY},
                 {"mimi", GDEXTENSION_VARIANT_TYPE_PACKED_BYTE_ARRAY},
                 {"tokenizer", GDEXTENSION_VARIANT_TYPE_PACKED_BYTE_ARRAY}});
    bind_method(class_name, "ready", M_READY, true, GDEXTENSION_VARIANT_TYPE_BOOL, {});
    bind_method(class_name, "failed", M_FAILED, true, GDEXTENSION_VARIANT_TYPE_BOOL, {});
    bind_method(class_name, "error", M_ERROR, true, GDEXTENSION_VARIANT_TYPE_STRING, {});
    bind_method(class_name, "load_seconds", M_LOAD_SECONDS, true, GDEXTENSION_VARIANT_TYPE_FLOAT, {});
    bind_method(class_name, "runtime_version", M_RUNTIME_VERSION, true, GDEXTENSION_VARIANT_TYPE_STRING, {});
    bind_method(class_name, "say", M_SAY, false, GDEXTENSION_VARIANT_TYPE_NIL,
                {{"id", GDEXTENSION_VARIANT_TYPE_INT},
                 {"text", GDEXTENSION_VARIANT_TYPE_STRING},
                 {"voice", GDEXTENSION_VARIANT_TYPE_STRING},
                 {"seeds", GDEXTENSION_VARIANT_TYPE_NIL},
                 {"longest_sec", GDEXTENSION_VARIANT_TYPE_FLOAT}});
    bind_method(class_name, "status", M_STATUS, true, GDEXTENSION_VARIANT_TYPE_INT,
                {{"id", GDEXTENSION_VARIANT_TYPE_INT}});
    bind_method(class_name, "about", M_ABOUT, true, GDEXTENSION_VARIANT_TYPE_DICTIONARY,
                {{"id", GDEXTENSION_VARIANT_TYPE_INT}});
    bind_method(class_name, "take", M_TAKE, true, GDEXTENSION_VARIANT_TYPE_PACKED_BYTE_ARRAY,
                {{"id", GDEXTENSION_VARIANT_TYPE_INT}});
    bind_method(class_name, "forget", M_FORGET, false, GDEXTENSION_VARIANT_TYPE_NIL,
                {{"id", GDEXTENSION_VARIANT_TYPE_INT}});
    bind_method(class_name, "stop", M_STOP, false, GDEXTENSION_VARIANT_TYPE_NIL, {});

    bind_int_const(class_name, "UNKNOWN", STATUS_UNKNOWN);
    bind_int_const(class_name, "WAITING", STATUS_WAITING);
    bind_int_const(class_name, "MAKING", STATUS_MAKING);
    bind_int_const(class_name, "MADE", STATUS_MADE);
    bind_int_const(class_name, "STOPPED", STATUS_STOPPED);
    bind_int_const(class_name, "FAILED", STATUS_FAILED);
}

static void deinitialize_level(void * /*userdata*/, GDExtensionInitializationLevel p_level) {
    if (p_level != GDEXTENSION_INITIALIZATION_SCENE) return;
    GdStringName class_name("PocketVoice");
    g_api.classdb_unregister_extension_class(g_api.library, class_name.data);
}

#define LOAD_PROC(field, name) \
    g_api.field = reinterpret_cast<decltype(g_api.field)>(p_get_proc_address(name)); \
    if (!g_api.field) { log_line("Missing GDExtension proc: " name); return 0; }

extern "C" __declspec(dllexport) GDExtensionBool luaw_voice_init(
    GDExtensionInterfaceGetProcAddress p_get_proc_address,
    GDExtensionClassLibraryPtr p_library,
    GDExtensionInitialization *r_initialization) {

    g_api.library = p_library;

    LOAD_PROC(string_new_with_utf8_chars_and_len, "string_new_with_utf8_chars_and_len");
    LOAD_PROC(string_to_utf8_chars, "string_to_utf8_chars");
    LOAD_PROC(string_name_new_with_utf8_chars, "string_name_new_with_utf8_chars");
    LOAD_PROC(get_variant_from_type_constructor, "get_variant_from_type_constructor");
    LOAD_PROC(get_variant_to_type_constructor, "get_variant_to_type_constructor");
    LOAD_PROC(variant_get_ptr_constructor, "variant_get_ptr_constructor");
    LOAD_PROC(variant_get_ptr_destructor, "variant_get_ptr_destructor");
    LOAD_PROC(variant_get_ptr_builtin_method, "variant_get_ptr_builtin_method");
    LOAD_PROC(variant_new_nil, "variant_new_nil");
    LOAD_PROC(variant_destroy, "variant_destroy");
    LOAD_PROC(variant_get_type, "variant_get_type");
    LOAD_PROC(variant_call, "variant_call");
    LOAD_PROC(packed_byte_array_operator_index, "packed_byte_array_operator_index");
    LOAD_PROC(dictionary_operator_index, "dictionary_operator_index");
    LOAD_PROC(classdb_construct_object, "classdb_construct_object");
    LOAD_PROC(object_set_instance, "object_set_instance");
    LOAD_PROC(classdb_register_extension_class2, "classdb_register_extension_class2");
    LOAD_PROC(classdb_register_extension_class_method, "classdb_register_extension_class_method");
    LOAD_PROC(classdb_register_extension_class_integer_constant, "classdb_register_extension_class_integer_constant");
    LOAD_PROC(classdb_unregister_extension_class, "classdb_unregister_extension_class");

    g_api.dtor_string = g_api.variant_get_ptr_destructor(GDEXTENSION_VARIANT_TYPE_STRING);
    g_api.dtor_string_name = g_api.variant_get_ptr_destructor(GDEXTENSION_VARIANT_TYPE_STRING_NAME);
    g_api.dtor_pba = g_api.variant_get_ptr_destructor(GDEXTENSION_VARIANT_TYPE_PACKED_BYTE_ARRAY);
    g_api.dtor_dict = g_api.variant_get_ptr_destructor(GDEXTENSION_VARIANT_TYPE_DICTIONARY);
    g_api.ctor_pba = g_api.variant_get_ptr_constructor(GDEXTENSION_VARIANT_TYPE_PACKED_BYTE_ARRAY, 0);
    g_api.ctor_dict = g_api.variant_get_ptr_constructor(GDEXTENSION_VARIANT_TYPE_DICTIONARY, 0);

    {
        GdStringName resize_name("resize");
        // PackedByteArray.resize(int) hash in Godot 4.x = 848867239
        g_api.pba_resize = g_api.variant_get_ptr_builtin_method(GDEXTENSION_VARIANT_TYPE_PACKED_BYTE_ARRAY, resize_name.data, 848867239);
    }

    g_api.var_from_bool = g_api.get_variant_from_type_constructor(GDEXTENSION_VARIANT_TYPE_BOOL);
    g_api.var_from_int = g_api.get_variant_from_type_constructor(GDEXTENSION_VARIANT_TYPE_INT);
    g_api.var_from_float = g_api.get_variant_from_type_constructor(GDEXTENSION_VARIANT_TYPE_FLOAT);
    g_api.var_from_string = g_api.get_variant_from_type_constructor(GDEXTENSION_VARIANT_TYPE_STRING);
    g_api.var_from_pba = g_api.get_variant_from_type_constructor(GDEXTENSION_VARIANT_TYPE_PACKED_BYTE_ARRAY);
    g_api.var_from_dict = g_api.get_variant_from_type_constructor(GDEXTENSION_VARIANT_TYPE_DICTIONARY);

    g_api.var_to_int = g_api.get_variant_to_type_constructor(GDEXTENSION_VARIANT_TYPE_INT);
    g_api.var_to_float = g_api.get_variant_to_type_constructor(GDEXTENSION_VARIANT_TYPE_FLOAT);
    g_api.var_to_string = g_api.get_variant_to_type_constructor(GDEXTENSION_VARIANT_TYPE_STRING);
    g_api.var_to_pba = g_api.get_variant_to_type_constructor(GDEXTENSION_VARIANT_TYPE_PACKED_BYTE_ARRAY);

    r_initialization->initialize = initialize_level;
    r_initialization->deinitialize = deinitialize_level;
    r_initialization->minimum_initialization_level = GDEXTENSION_INITIALIZATION_SCENE;
    r_initialization->userdata = nullptr;

    return 1;
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID /*lpReserved*/) {
    if (ul_reason_for_call == DLL_PROCESS_ATTACH) {
        g_hModule = hModule;
        DisableThreadLibraryCalls(hModule);
    }
    return TRUE;
}
