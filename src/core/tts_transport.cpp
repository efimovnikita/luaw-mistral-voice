#include "core/tts_transport.hpp"
#include "core/config.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>

#include <nlohmann/json.hpp>

#include <cstring>

using json = nlohmann::json;

namespace luaw {

namespace {

struct WinHttpHandle {
    HINTERNET handle = nullptr;
    explicit WinHttpHandle(HINTERNET h = nullptr) : handle(h) {}
    ~WinHttpHandle() {
        if (handle) WinHttpCloseHandle(handle);
    }
    WinHttpHandle(const WinHttpHandle &) = delete;
    WinHttpHandle &operator=(const WinHttpHandle &) = delete;
    explicit operator bool() const { return handle != nullptr; }
    operator HINTERNET() const { return handle; }
};

std::string wide_to_utf8(const wchar_t *wstr) {
    if (!wstr || !*wstr) return "";
    int len = WideCharToMultiByte(CP_UTF8, 0, wstr, -1, nullptr, 0, nullptr, nullptr);
    if (len <= 1) return "";
    std::string out(static_cast<size_t>(len - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wstr, -1, out.data(), len, nullptr, nullptr);
    return out;
}

std::wstring utf8_to_wide(const std::string &str) {
    if (str.empty()) return L"";
    int len = MultiByteToWideChar(CP_UTF8, 0, str.data(), static_cast<int>(str.size()), nullptr, 0);
    if (len <= 0) return L"";
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, str.data(), static_cast<int>(str.size()), out.data(), len);
    return out;
}

std::string format_endpoint_url(const MistralEndpoint &ep) {
    std::string scheme = ep.use_tls ? "https://" : "http://";
    bool default_port = (ep.use_tls && ep.port == 443) || (!ep.use_tls && ep.port == 80);
    std::string port_part = default_port ? "" : (":" + std::to_string(ep.port));
    return scheme + ep.host + port_part + ep.voices_path;
}

std::string build_proxifier_hint() {
    return "If your network requires a proxy or VPN to reach api.mistral.ai, "
           "check your system proxy or add a Proxifier rule routing "
           "\"Line Up and Wait.exe\" (and \"luaw-mistral-voice.exe\") "
           "through your proxy for api.mistral.ai (TCP 443).";
}

bool decode_speech_response_wav(const std::string &body,
                                std::vector<uint8_t> &wav_out,
                                std::string &err_out) {
    if (body.size() >= 4 && std::memcmp(body.data(), "RIFF", 4) == 0) {
        wav_out.assign(body.begin(), body.end());
        return true;
    }
    try {
        json resp = json::parse(body);
        std::string b64;
        if (resp.is_object()) {
            if (auto it = resp.find("audio_data"); it != resp.end() && it->is_string()) {
                b64 = it->get<std::string>();
            }
        }
        if (b64.empty()) {
            err_out = "Missing audio_data in JSON response";
            return false;
        }
        wav_out = base64_decode(b64);
        if (wav_out.size() < 44 || std::memcmp(wav_out.data(), "RIFF", 4) != 0) {
            err_out = "Decoded audio_data is not a valid WAV payload";
            return false;
        }
        return true;
    } catch (const std::exception &ex) {
        err_out = std::string("Invalid JSON response: ") + ex.what();
        return false;
    }
}

std::wstring build_bearer_headers(const std::wstring &prefix, const std::string &api_key) {
    std::wstring headers = prefix + L"Authorization: Bearer ";
    headers.reserve(headers.size() + api_key.size() + 4);
    for (char c : api_key) {
        headers.push_back(static_cast<wchar_t>(static_cast<unsigned char>(c)));
    }
    headers += L"\r\n";
    return headers;
}

} // namespace

WinHttpProxyInfo diagnose_winhttp_proxy() {
    WinHttpProxyInfo info;
    WINHTTP_CURRENT_USER_IE_PROXY_CONFIG ie_cfg{};
    if (WinHttpGetIEProxyConfigForCurrentUser(&ie_cfg)) {
        info.auto_detect = ie_cfg.fAutoDetect != FALSE;
        if (ie_cfg.lpszAutoConfigUrl) {
            info.auto_config_url = wide_to_utf8(ie_cfg.lpszAutoConfigUrl);
            GlobalFree(ie_cfg.lpszAutoConfigUrl);
        }
        if (ie_cfg.lpszProxy) {
            info.proxy = wide_to_utf8(ie_cfg.lpszProxy);
            GlobalFree(ie_cfg.lpszProxy);
        }
        if (ie_cfg.lpszProxyBypass) {
            info.proxy_bypass = wide_to_utf8(ie_cfg.lpszProxyBypass);
            GlobalFree(ie_cfg.lpszProxyBypass);
        }
    }

    if (info.proxy.empty() && info.auto_config_url.empty()) {
        WINHTTP_PROXY_INFO def_cfg{};
        if (WinHttpGetDefaultProxyConfiguration(&def_cfg)) {
            if (def_cfg.dwAccessType == WINHTTP_ACCESS_TYPE_NAMED_PROXY && def_cfg.lpszProxy) {
                info.proxy = wide_to_utf8(def_cfg.lpszProxy);
            }
            if (def_cfg.lpszProxyBypass) {
                info.proxy_bypass = wide_to_utf8(def_cfg.lpszProxyBypass);
                GlobalFree(def_cfg.lpszProxyBypass);
            }
            if (def_cfg.lpszProxy) {
                GlobalFree(def_cfg.lpszProxy);
            }
        }
    }

    if (!info.proxy.empty()) {
        info.summary = "Proxy configured: " + info.proxy;
    } else if (!info.auto_config_url.empty()) {
        info.summary = "PAC auto-config URL: " + info.auto_config_url;
    } else if (info.auto_detect) {
        info.summary = "Automatic proxy detection (WPAD) enabled";
    } else {
        info.summary = "Direct connection (no WinHTTP/system proxy configured)";
    }
    return info;
}

ConnectionTestResult test_mistral_connection(const std::string &api_key,
                                             const MistralEndpoint &endpoint) {
    ConnectionTestResult res;
    res.endpoint = format_endpoint_url(endpoint);
    res.proxy_info = diagnose_winhttp_proxy();

    if (api_key.empty()) {
        res.ok = false;
        res.network_error = false;
        res.message = "No Mistral API key configured.";
        return res;
    }

    WinHttpHandle hSession(WinHttpOpen(L"LUAW-MistralVoice/2.0",
                                       WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                       WINHTTP_NO_PROXY_NAME,
                                       WINHTTP_NO_PROXY_BYPASS, 0));
    if (!hSession) {
        res.error_code = GetLastError();
        res.network_error = true;
        res.message = "WinHttpOpen failed (code " + std::to_string(res.error_code) + ")";
        res.proxifier_hint = build_proxifier_hint();
        return res;
    }

    WinHttpSetTimeouts(hSession, 5000, 5000, 8000, 10000);

    const std::wstring host_w = utf8_to_wide(endpoint.host);
    const std::wstring path_w = utf8_to_wide(endpoint.voices_path);

    WinHttpHandle hConnect(WinHttpConnect(hSession, host_w.c_str(), endpoint.port, 0));
    if (!hConnect) {
        res.error_code = GetLastError();
        res.network_error = true;
        res.message = "WinHttpConnect failed (code " + std::to_string(res.error_code) + ")";
        res.proxifier_hint = build_proxifier_hint();
        return res;
    }

    DWORD flags = endpoint.use_tls ? WINHTTP_FLAG_SECURE : 0;
    WinHttpHandle hRequest(WinHttpOpenRequest(hConnect, L"GET", path_w.c_str(),
                                              nullptr, WINHTTP_NO_REFERER,
                                              WINHTTP_DEFAULT_ACCEPT_TYPES,
                                              flags));
    if (!hRequest) {
        res.error_code = GetLastError();
        res.network_error = true;
        res.message = "WinHttpOpenRequest failed (code " + std::to_string(res.error_code) + ")";
        res.proxifier_hint = build_proxifier_hint();
        return res;
    }

    std::wstring headers = L"Accept: application/json\r\nAuthorization: Bearer ";
    headers.reserve(headers.size() + api_key.size() + 4);
    for (char c : api_key) {
        headers.push_back(static_cast<wchar_t>(static_cast<unsigned char>(c)));
    }
    headers += L"\r\n";

    BOOL ok = WinHttpSendRequest(hRequest,
                                 headers.c_str(), static_cast<DWORD>(headers.size()),
                                 WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
    if (!ok || !WinHttpReceiveResponse(hRequest, nullptr)) {
        res.error_code = GetLastError();
        res.network_error = true;
        res.message = "Network error contacting " + endpoint.host +
                      " (WinHTTP code " + std::to_string(res.error_code) + ")";
        res.proxifier_hint = build_proxifier_hint();
        return res;
    }

    DWORD status_code = 0;
    DWORD sc_size = sizeof(status_code);
    WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status_code, &sc_size, WINHTTP_NO_HEADER_INDEX);
    res.http_status = static_cast<int>(status_code);

    std::string body;
    DWORD avail = 0;
    while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0) {
        size_t old_sz = body.size();
        body.resize(old_sz + avail);
        DWORD read_n = 0;
        if (!WinHttpReadData(hRequest, body.data() + old_sz, avail, &read_n)) break;
        body.resize(old_sz + read_n);
        if (body.size() >= 65536) break;
    }

    if (status_code >= 200 && status_code < 300) {
        res.ok = true;
        res.network_error = false;
        res.message = "Connected to Mistral API successfully (HTTP " + std::to_string(status_code) + ").";
        return res;
    }

    res.ok = false;
    res.network_error = false;
    if (status_code == 401 || status_code == 403) {
        res.message = "Mistral API rejected the API key (HTTP " + std::to_string(status_code) + ").";
    } else {
        res.message = "Mistral API returned HTTP " + std::to_string(status_code) +
                      (body.empty() ? "" : (": " + body.substr(0, 200)));
    }
    return res;
}

MistralVoicesResult fetch_mistral_voices(const std::string &api_key,
                                         const MistralEndpoint &endpoint) {
    MistralVoicesResult res;
    if (api_key.empty()) {
        res.message = "No Mistral API key configured.";
        return res;
    }

    WinHttpHandle hSession(WinHttpOpen(L"LUAW-MistralVoice/2.0",
                                       WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                       WINHTTP_NO_PROXY_NAME,
                                       WINHTTP_NO_PROXY_BYPASS, 0));
    if (!hSession) {
        res.error_code = GetLastError();
        res.network_error = true;
        res.message = "WinHttpOpen failed (code " + std::to_string(res.error_code) + ")";
        res.proxifier_hint = build_proxifier_hint();
        return res;
    }

    WinHttpSetTimeouts(hSession, 5000, 5000, 10000, 15000);

    const std::wstring host_w = utf8_to_wide(endpoint.host);
    const std::wstring path_w = utf8_to_wide(endpoint.voices_path);

    WinHttpHandle hConnect(WinHttpConnect(hSession, host_w.c_str(), endpoint.port, 0));
    if (!hConnect) {
        res.error_code = GetLastError();
        res.network_error = true;
        res.message = "WinHttpConnect failed (code " + std::to_string(res.error_code) + ")";
        res.proxifier_hint = build_proxifier_hint();
        return res;
    }

    DWORD flags = endpoint.use_tls ? WINHTTP_FLAG_SECURE : 0;
    WinHttpHandle hRequest(WinHttpOpenRequest(hConnect, L"GET", path_w.c_str(),
                                              nullptr, WINHTTP_NO_REFERER,
                                              WINHTTP_DEFAULT_ACCEPT_TYPES,
                                              flags));
    if (!hRequest) {
        res.error_code = GetLastError();
        res.network_error = true;
        res.message = "WinHttpOpenRequest failed (code " + std::to_string(res.error_code) + ")";
        res.proxifier_hint = build_proxifier_hint();
        return res;
    }

    std::wstring headers = build_bearer_headers(L"Accept: application/json\r\n", api_key);
    BOOL ok = WinHttpSendRequest(hRequest,
                                 headers.c_str(), static_cast<DWORD>(headers.size()),
                                 WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
    if (!ok || !WinHttpReceiveResponse(hRequest, nullptr)) {
        res.error_code = GetLastError();
        res.network_error = true;
        res.message = "Network error contacting " + endpoint.host +
                      " (WinHTTP code " + std::to_string(res.error_code) + ")";
        res.proxifier_hint = build_proxifier_hint();
        return res;
    }

    DWORD status_code = 0;
    DWORD sc_size = sizeof(status_code);
    WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status_code, &sc_size, WINHTTP_NO_HEADER_INDEX);
    res.http_status = static_cast<int>(status_code);

    std::string body;
    DWORD avail = 0;
    constexpr size_t kMaxVoicesBytes = 4 * 1024 * 1024;
    while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0) {
        size_t old_sz = body.size();
        body.resize(old_sz + avail);
        DWORD read_n = 0;
        if (!WinHttpReadData(hRequest, body.data() + old_sz, avail, &read_n)) break;
        body.resize(old_sz + read_n);
        if (body.size() >= kMaxVoicesBytes) break;
    }

    if (status_code >= 200 && status_code < 300) {
        res.ok = true;
        res.body = std::move(body);
        return res;
    }

    if (status_code == 401 || status_code == 403) {
        res.message = "Mistral API rejected the API key (HTTP " + std::to_string(status_code) + ").";
    } else {
        res.message = "Mistral API returned HTTP " + std::to_string(status_code) +
                      (body.empty() ? "" : (": " + body.substr(0, 200)));
    }
    return res;
}

MistralPreviewResult synthesize_mistral_wav(const TtsRequest &req,
                                            const MistralEndpoint &endpoint) {
    MistralPreviewResult res;
    if (req.api_key.empty()) {
        res.message = "No Mistral API key configured.";
        return res;
    }

    const std::string payload = build_speech_request_json(req);

    WinHttpHandle hSession(WinHttpOpen(L"LUAW-MistralVoice/2.0",
                                       WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                       WINHTTP_NO_PROXY_NAME,
                                       WINHTTP_NO_PROXY_BYPASS, 0));
    if (!hSession) {
        res.error_code = GetLastError();
        res.network_error = true;
        res.message = "WinHttpOpen failed (code " + std::to_string(res.error_code) + ")";
        res.proxifier_hint = build_proxifier_hint();
        return res;
    }

    WinHttpSetTimeouts(hSession, 5000, 10000, 15000, 45000);

    const std::wstring host_w = utf8_to_wide(endpoint.host);
    const std::wstring path_w = utf8_to_wide(endpoint.speech_path);

    WinHttpHandle hConnect(WinHttpConnect(hSession, host_w.c_str(), endpoint.port, 0));
    if (!hConnect) {
        res.error_code = GetLastError();
        res.network_error = true;
        res.message = "WinHttpConnect failed (code " + std::to_string(res.error_code) + ")";
        res.proxifier_hint = build_proxifier_hint();
        return res;
    }

    DWORD flags = endpoint.use_tls ? WINHTTP_FLAG_SECURE : 0;
    WinHttpHandle hRequest(WinHttpOpenRequest(hConnect, L"POST", path_w.c_str(),
                                              nullptr, WINHTTP_NO_REFERER,
                                              WINHTTP_DEFAULT_ACCEPT_TYPES,
                                              flags));
    if (!hRequest) {
        res.error_code = GetLastError();
        res.network_error = true;
        res.message = "WinHttpOpenRequest failed (code " + std::to_string(res.error_code) + ")";
        res.proxifier_hint = build_proxifier_hint();
        return res;
    }

    std::wstring headers = build_bearer_headers(L"Content-Type: application/json\r\n", req.api_key);
    BOOL ok = WinHttpSendRequest(hRequest,
                                 headers.c_str(), static_cast<DWORD>(headers.size()),
                                 const_cast<char *>(payload.data()), static_cast<DWORD>(payload.size()),
                                 static_cast<DWORD>(payload.size()), 0);
    if (!ok || !WinHttpReceiveResponse(hRequest, nullptr)) {
        res.error_code = GetLastError();
        res.network_error = true;
        res.message = "Network error contacting " + endpoint.host +
                      " (WinHTTP code " + std::to_string(res.error_code) + ")";
        res.proxifier_hint = build_proxifier_hint();
        return res;
    }

    DWORD status_code = 0;
    DWORD sc_size = sizeof(status_code);
    WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status_code, &sc_size, WINHTTP_NO_HEADER_INDEX);
    res.http_status = static_cast<int>(status_code);

    std::string body;
    DWORD avail = 0;
    while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0) {
        size_t old_sz = body.size();
        body.resize(old_sz + avail);
        DWORD read_n = 0;
        if (!WinHttpReadData(hRequest, body.data() + old_sz, avail, &read_n)) break;
        body.resize(old_sz + read_n);
    }

    if (status_code != 200) {
        if (status_code == 401 || status_code == 403) {
            res.message = "Mistral API rejected the API key (HTTP " + std::to_string(status_code) + ").";
        } else {
            res.message = "Mistral HTTP " + std::to_string(status_code) +
                          (body.empty() ? "" : (": " + body.substr(0, 200)));
        }
        return res;
    }

    if (!decode_speech_response_wav(body, res.wav_bytes, res.message)) {
        return res;
    }
    res.ok = true;
    return res;
}

std::vector<uint8_t> base64_decode(const std::string &in) {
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

bool extract_wav_pcm(const std::vector<uint8_t> &wav, std::vector<uint8_t> &pcm_out) {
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

std::string build_speech_request_json(const TtsRequest &req) {
    json payload_json = {
        {"model", req.model},
        {"input", req.text},
        {"voice_id", req.voice_id},
        {"response_format", "wav"},
    };
    if (auto norm = normalize_expressiveness(req.expressiveness); norm.has_value()) {
        payload_json["expressiveness"] = *norm;
    }
    return payload_json.dump();
}

bool WinHttpTtsTransport::synthesize(const TtsRequest &req,
                                     std::vector<uint8_t> &pcm_out,
                                     std::string &err_out) {
    std::string payload = build_speech_request_json(req);

    WinHttpHandle hSession(WinHttpOpen(L"LUAW-MistralVoice/2.0",
                                       WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                       WINHTTP_NO_PROXY_NAME,
                                       WINHTTP_NO_PROXY_BYPASS, 0));
    if (!hSession) {
        err_out = "WinHttpOpen failed";
        return false;
    }

    WinHttpSetTimeouts(hSession, 10000, 10000, 15000, 45000);

    WinHttpHandle hConnect(WinHttpConnect(hSession, L"api.mistral.ai", INTERNET_DEFAULT_HTTPS_PORT, 0));
    if (!hConnect) {
        err_out = "WinHttpConnect failed";
        return false;
    }

    WinHttpHandle hRequest(WinHttpOpenRequest(hConnect, L"POST", L"/v1/audio/speech",
                                              nullptr, WINHTTP_NO_REFERER,
                                              WINHTTP_DEFAULT_ACCEPT_TYPES,
                                              WINHTTP_FLAG_SECURE));
    if (!hRequest) {
        err_out = "WinHttpOpenRequest failed";
        return false;
    }

    std::wstring headers = L"Content-Type: application/json\r\nAuthorization: Bearer ";
    headers.reserve(headers.size() + req.api_key.size() + 4);
    for (char c : req.api_key) {
        headers.push_back(static_cast<wchar_t>(static_cast<unsigned char>(c)));
    }
    headers += L"\r\n";

    BOOL ok = WinHttpSendRequest(hRequest,
                                 headers.c_str(), static_cast<DWORD>(headers.size()),
                                 const_cast<char *>(payload.data()), static_cast<DWORD>(payload.size()),
                                 static_cast<DWORD>(payload.size()), 0);
    if (!ok || !WinHttpReceiveResponse(hRequest, nullptr)) {
        DWORD ec = GetLastError();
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

    if (status_code != 200) {
        err_out = "Mistral HTTP " + std::to_string(status_code) + ": " + body.substr(0, 200);
        return false;
    }

    std::vector<uint8_t> wav_bytes;
    if (!decode_speech_response_wav(body, wav_bytes, err_out)) {
        return false;
    }

    if (!extract_wav_pcm(wav_bytes, pcm_out)) {
        err_out = "Failed to extract WAV PCM data (" + std::to_string(wav_bytes.size()) + " bytes)";
        return false;
    }
    return true;
}

} // namespace luaw
