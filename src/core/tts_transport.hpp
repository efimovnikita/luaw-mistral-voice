#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace luaw {

struct TtsRequest {
    std::string api_key;
    std::string model;
    std::string voice_id;
    std::string text;
};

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

std::vector<uint8_t> base64_decode(const std::string &in);
bool extract_wav_pcm(const std::vector<uint8_t> &wav, std::vector<uint8_t> &pcm_out);

} // namespace luaw
