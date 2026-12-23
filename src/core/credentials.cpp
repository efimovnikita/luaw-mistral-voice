#include "core/credentials.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wincred.h>

#include <cstring>

namespace luaw {

namespace {

std::string trim_whitespace(std::string s) {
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

} // namespace

std::string read_credential_api_key(const std::wstring &target) {
    PCREDENTIALW cred = nullptr;
    if (!CredReadW(target.c_str(), CRED_TYPE_GENERIC, 0, &cred) || !cred) {
        return "";
    }
    std::string result;
    if (cred->CredentialBlob && cred->CredentialBlobSize > 0) {
        result.assign(reinterpret_cast<const char *>(cred->CredentialBlob),
                      static_cast<size_t>(cred->CredentialBlobSize));
        result = trim_whitespace(std::move(result));
    }
    CredFree(cred);
    return result;
}

bool write_credential_api_key(const std::string &api_key, const std::wstring &target) {
    std::string trimmed = trim_whitespace(api_key);
    if (trimmed.empty()) {
        return delete_credential_api_key(target);
    }
    CREDENTIALW cred{};
    cred.Type = CRED_TYPE_GENERIC;
    cred.TargetName = const_cast<LPWSTR>(target.c_str());
    cred.CredentialBlobSize = static_cast<DWORD>(trimmed.size());
    cred.CredentialBlob = reinterpret_cast<LPBYTE>(trimmed.data());
    cred.Persist = CRED_PERSIST_LOCAL_MACHINE;
    return CredWriteW(&cred, 0) != FALSE;
}

bool delete_credential_api_key(const std::wstring &target) {
    if (CredDeleteW(target.c_str(), CRED_TYPE_GENERIC, 0)) {
        return true;
    }
    return GetLastError() == ERROR_NOT_FOUND;
}

std::string read_process_env_api_key() {
    char buf[512]{};
    DWORD n = GetEnvironmentVariableA("MISTRAL_API_KEY", buf, sizeof(buf));
    if (n > 0 && n < sizeof(buf)) {
        return trim_whitespace(std::string(buf, n));
    }
    return "";
}

std::string read_hkcu_env_api_key() {
    char buf[512]{};
    HKEY hKey = nullptr;
    if (RegOpenKeyExA(HKEY_CURRENT_USER, "Environment", 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        DWORD type = 0;
        DWORD sz = sizeof(buf);
        if (RegQueryValueExA(hKey, "MISTRAL_API_KEY", nullptr, &type, reinterpret_cast<LPBYTE>(buf), &sz) == ERROR_SUCCESS) {
            RegCloseKey(hKey);
            if (sz > 0) {
                return trim_whitespace(std::string(buf, strnlen(buf, sz)));
            }
        } else {
            RegCloseKey(hKey);
        }
    }
    return "";
}

std::string read_env_api_key() {
    std::string key = read_process_env_api_key();
    if (!key.empty()) return key;
    return read_hkcu_env_api_key();
}

ResolvedApiKey resolve_api_key_with_source(const std::string &json_api_key,
                                           const ApiKeySources &sources) {
    std::string key = trim_whitespace(json_api_key);
    if (!key.empty()) {
        return {std::move(key), "json"};
    }

    if (sources.read_credential) {
        key = trim_whitespace(sources.read_credential());
        if (!key.empty()) {
            return {std::move(key), "credential_manager"};
        }
    }
    if (sources.read_process_env) {
        key = trim_whitespace(sources.read_process_env());
        if (!key.empty()) {
            return {std::move(key), "process_env"};
        }
    }
    if (sources.read_hkcu_env) {
        key = trim_whitespace(sources.read_hkcu_env());
        if (!key.empty()) {
            return {std::move(key), "hkcu_env"};
        }
    }
    return {"", "none"};
}

std::string mask_api_key(const std::string &key) {
    std::string trimmed = trim_whitespace(key);
    if (trimmed.empty()) return "";
    if (trimmed.size() <= 4) {
        return "••••";
    }
    return "••••" + trimmed.substr(trimmed.size() - 4);
}

std::string resolve_api_key(const std::string &json_api_key, const ApiKeySources &sources) {
    return resolve_api_key_with_source(json_api_key, sources).key;
}

} // namespace luaw
