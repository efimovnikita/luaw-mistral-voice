// Thin Godot 4 GDExtension C ABI wrapper for luaw::PocketVoice.
// Preserves all 13 methods and 6 constants of PocketVoice (ABI-stable across Godot 4.2-4.8).

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "core/config.hpp"
#include "dll/pocket_voice.hpp"

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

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

namespace {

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

GodotAPI g_api;
HMODULE g_hModule = nullptr;

fs::path get_dll_dir() {
    wchar_t buf[MAX_PATH * 4]{};
    if (g_hModule && GetModuleFileNameW(g_hModule, buf, static_cast<DWORD>(std::size(buf))) > 0) {
        return fs::path(buf).parent_path();
    }
    return fs::current_path();
}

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

std::string variant_to_std_string(GDExtensionConstVariantPtr v) {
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

int64_t variant_to_int64(GDExtensionConstVariantPtr v) {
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

void set_return_bool(GDExtensionVariantPtr r_ret, bool val) {
    GDExtensionBool b = val ? 1 : 0;
    g_api.var_from_bool(r_ret, &b);
}

void set_return_int(GDExtensionVariantPtr r_ret, int64_t val) {
    g_api.var_from_int(r_ret, &val);
}

void set_return_float(GDExtensionVariantPtr r_ret, double val) {
    g_api.var_from_float(r_ret, &val);
}

void set_return_string(GDExtensionVariantPtr r_ret, const std::string &s) {
    GdString gs(s);
    g_api.var_from_string(r_ret, gs.data);
}

void set_return_pba(GDExtensionVariantPtr r_ret, const std::vector<uint8_t> &bytes) {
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

void set_return_about_dict(GDExtensionVariantPtr r_ret, double made_sec, int64_t chunks) {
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

GDExtensionObjectPtr pv_create_instance(void * /*userdata*/) {
    GdStringName parent_name("RefCounted");
    GdStringName class_name("PocketVoice");
    GDExtensionObjectPtr obj = g_api.classdb_construct_object(parent_name.data);
    auto *inst = new luaw::PocketVoice(get_dll_dir());
    g_api.object_set_instance(obj, class_name.data, inst);
    return obj;
}

void pv_free_instance(void * /*userdata*/, GDExtensionClassInstancePtr p_instance) {
    delete static_cast<luaw::PocketVoice *>(p_instance);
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

void pv_method_call(void *method_userdata,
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
    auto *pv = static_cast<luaw::PocketVoice *>(p_instance);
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
                luaw::log_line(pv->base_dir(), "[SAY]   id=" + std::to_string(id) + " voice=" + voice + " text=" + text);
                pv->say(id, text, voice);
            } else {
                luaw::log_line(pv->base_dir(), "[SAY]   unexpected argc=" + std::to_string(p_argument_count));
            }
            g_api.variant_new_nil(r_return);
            break;
        case M_STATUS:
            set_return_int(r_return, p_argument_count >= 1 ? pv->status(variant_to_int64(p_args[0])) : luaw::STATUS_UNKNOWN);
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

void pv_method_ptrcall(void *, GDExtensionClassInstancePtr, const GDExtensionConstTypePtr *, GDExtensionTypePtr) {
    // PocketSpeech calls all methods dynamically via engine.call(...)
}

void bind_method(const GdStringName &class_name,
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
    ret_info.usage = (ret_type == GDEXTENSION_VARIANT_TYPE_NIL) ? 131072u : 6u;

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

void bind_int_const(const GdStringName &class_name, const char *const_name, int64_t value) {
    GdStringName empty_enum("");
    GdStringName cname(const_name);
    g_api.classdb_register_extension_class_integer_constant(g_api.library, class_name.data, empty_enum.data, cname.data, value, 0);
}

void initialize_level(void * /*userdata*/, GDExtensionInitializationLevel p_level) {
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

    bind_int_const(class_name, "UNKNOWN", luaw::STATUS_UNKNOWN);
    bind_int_const(class_name, "WAITING", luaw::STATUS_WAITING);
    bind_int_const(class_name, "MAKING", luaw::STATUS_MAKING);
    bind_int_const(class_name, "MADE", luaw::STATUS_MADE);
    bind_int_const(class_name, "STOPPED", luaw::STATUS_STOPPED);
    bind_int_const(class_name, "FAILED", luaw::STATUS_FAILED);
}

void deinitialize_level(void * /*userdata*/, GDExtensionInitializationLevel p_level) {
    if (p_level != GDEXTENSION_INITIALIZATION_SCENE) return;
    GdStringName class_name("PocketVoice");
    g_api.classdb_unregister_extension_class(g_api.library, class_name.data);
}

} // namespace

#define LOAD_PROC(field, name) \
    g_api.field = reinterpret_cast<decltype(g_api.field)>(p_get_proc_address(name)); \
    if (!g_api.field) { luaw::log_line(get_dll_dir(), "Missing GDExtension proc: " name); return 0; }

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
