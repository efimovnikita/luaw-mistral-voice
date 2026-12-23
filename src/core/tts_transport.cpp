#include "core/tts_transport.hpp"
#include "core/config.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>

#include <nlohmann/json.hpp>

#include <cmath>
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

} // namespace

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
    if (req.expressiveness.has_value() && std::isfinite(*req.expressiveness)) {
        payload_json["expressiveness"] = clamp_expressiveness(*req.expressiveness);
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
    if (body.size() >= 4 && std::memcmp(body.data(), "RIFF", 4) == 0) {
        wav_bytes.assign(body.begin(), body.end());
    } else {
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
            wav_bytes = base64_decode(b64);
        } catch (const std::exception &ex) {
            err_out = std::string("Invalid JSON response: ") + ex.what();
            return false;
        }
    }

    if (!extract_wav_pcm(wav_bytes, pcm_out)) {
        err_out = "Failed to extract WAV PCM data (" + std::to_string(wav_bytes.size()) + " bytes)";
        return false;
    }
    return true;
}

} // namespace luaw
