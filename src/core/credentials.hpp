#pragma once

#include <functional>
#include <string>

namespace luaw {

inline constexpr const wchar_t *kCredentialTarget = L"LUAW-Mistral-Voice:api_key";

std::string read_credential_api_key(const std::wstring &target = kCredentialTarget);
bool write_credential_api_key(const std::string &api_key, const std::wstring &target = kCredentialTarget);
bool delete_credential_api_key(const std::wstring &target = kCredentialTarget);

std::string read_process_env_api_key();
std::string read_hkcu_env_api_key();
std::string read_env_api_key();

struct ApiKeySources {
    std::function<std::string()> read_credential = []() { return read_credential_api_key(); };
    std::function<std::string()> read_process_env = []() { return read_process_env_api_key(); };
    std::function<std::string()> read_hkcu_env = []() { return read_hkcu_env_api_key(); };
};

// Priority: json_api_key (if non-empty) -> Windows Credential Manager -> process env -> HKCU\Environment.
struct ResolvedApiKey {
    std::string key;
    // One of: "json", "credential_manager", "process_env", "hkcu_env", "none"
    std::string source = "none";
};

ResolvedApiKey resolve_api_key_with_source(const std::string &json_api_key,
                                           const ApiKeySources &sources = {});

// Mask an API key for display without exposing the secret (e.g. "••••abcd").
std::string mask_api_key(const std::string &key);

// Priority: json_api_key (if non-empty) -> Windows Credential Manager -> process env -> HKCU\Environment.
std::string resolve_api_key(const std::string &json_api_key, const ApiKeySources &sources = {});

} // namespace luaw
