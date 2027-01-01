// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace logger {

enum class RttyDecoderEngine { Matched, MatchedNormal, MatchedSelective, Correlator, Ml, Codec2 };

struct RttyDecoderConfig {
    RttyDecoderEngine engine = RttyDecoderEngine::Matched;
    double sampleRate = 12000.0;
    double baud = 45.45;
    double markHz = 2125.0;
    double shiftHz = 170.0;
    double afcRangeHz = 60.0;
    float squelch = 0.0f;
    bool reverse = false;
    bool afc = true;
    bool atc = true;
    bool unshiftOnSpace = true;
};

bool rttyDecoderEngineAvailable(RttyDecoderEngine engine);

struct RttyScopePoint {
    float x = 0.0f;
    float y = 0.0f;
};

struct RttyDecodeResult {
    std::string text;
    std::vector<RttyScopePoint> scope;
};

class RttyDecoder final {
public:
    explicit RttyDecoder(const RttyDecoderConfig &config);
    ~RttyDecoder();
    RttyDecoder(const RttyDecoder &) = delete;
    RttyDecoder &operator=(const RttyDecoder &) = delete;

    RttyDecodeResult process(const float *samples, std::size_t count);
    void reset();

private:
    class Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace logger
