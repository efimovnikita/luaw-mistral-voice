#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace luaw {

struct TtsRequest {
    std::string api_key;
    std::string model;
    std::string voice_id;
    std::string text;
    std::optional<double> expressiveness; // nullopt = omitted from JSON payload
};

std::string build_speech_request_json(const TtsRequest &req);

class ITtsTransport {
public:
    virtual ~ITtsTransport() = default;
    virtual bool synthesize(const TtsRequest &req,
                            std::vector<uint8_t> &pcm_out,
                            std::string &err_out) = 0;
};

class WinHttpTtsTransport final : public ITtsTransport {
public:
    bool synthesize(const TtsRequest &req,
                    std::vector<uint8_t> &pcm_out,
                    std::string &err_out) override;
};

struct MistralEndpoint {
    std::string host = "api.mistral.ai";
    uint16_t port = 443;
    bool use_tls = true;
    std::string voices_path = "/v1/audio/voices";
};

struct WinHttpProxyInfo {
    bool auto_detect = false;
    std::string auto_config_url;
    std::string proxy;
    std::string proxy_bypass;
    std::string summary;
};

struct ConnectionTestResult {
    bool ok = false;
    int http_status = 0;
    unsigned long error_code = 0;
    bool network_error = false;
    std::string message;
    std::string endpoint;
    WinHttpProxyInfo proxy_info;
    std::string proxifier_hint;
};

WinHttpProxyInfo diagnose_winhttp_proxy();

ConnectionTestResult test_mistral_connection(const std::string &api_key,
                                             const MistralEndpoint &endpoint = {});

std::vector<uint8_t> base64_decode(const std::string &in);
bool extract_wav_pcm(const std::vector<uint8_t> &wav, std::vector<uint8_t> &pcm_out);

} // namespace luaw
