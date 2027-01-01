// SPDX-License-Identifier: GPL-3.0-only
#include "logger/rtty/rtty_decoder.h"

#include "core/modem/matched_filter_demod.h"
#include "core/modem/correlator_demod.h"
#include "core/modem/ml_demod.h"
#ifdef LOGGER_WITH_RTTY_CODEC2
#include "core/modem/codec2_demod.h"
#endif

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace logger {
namespace {

gtty::DemodConfig makeConfig(const RttyDecoderConfig &config)
{
    const double spaceHz = config.markHz
        + (config.reverse ? -config.shiftHz : config.shiftHz);
    if (!std::isfinite(config.sampleRate) || config.sampleRate < 4000.0
        || config.sampleRate > 192000.0 || !std::isfinite(config.baud)
        || config.baud < 30.0 || config.baud > 100.0
        || !std::isfinite(config.markHz) || !std::isfinite(config.shiftHz)
        || config.shiftHz <= 0.0 || !std::isfinite(config.afcRangeHz)
        || config.afcRangeHz < 0.0 || !std::isfinite(config.squelch)
        || config.squelch < 0.0f || config.squelch > 1.0f
        || config.markHz - config.afcRangeHz <= 0.0
        || spaceHz - config.afcRangeHz <= 0.0
        || config.markHz + config.afcRangeHz >= config.sampleRate / 2.0
        || spaceHz + config.afcRangeHz >= config.sampleRate / 2.0) {
        throw std::invalid_argument("Invalid RTTY decoder configuration");
    }
    if (!rttyDecoderEngineAvailable(config.engine))
        throw std::invalid_argument("RTTY decoder engine is unavailable");
    // The correlator stores its decisions in a fixed-size sample ring.
    if (config.engine == RttyDecoderEngine::Correlator
        && 8.5 * config.sampleRate / config.baud + 256 >= 16384) {
        throw std::invalid_argument("Sample rate is too high for the RTTY correlator");
    }
    if (config.engine == RttyDecoderEngine::Codec2) {
        const double internalRate = std::round(2.0 * config.baud) * 80.0;
        if (std::min(config.markHz, spaceHz) < 50.0
            || std::max(config.markHz, spaceHz) >= internalRate / 2.0 - 50.0
            || std::round(config.shiftHz) < 1.0) {
            throw std::invalid_argument("RTTY frequencies are outside the codec2 decoder range");
        }
    }

    gtty::DemodConfig result;
    result.sampleRate = config.sampleRate;
    result.params.baud = config.baud;
    result.params.markFreq = config.markHz;
    result.params.shift = config.shiftHz;
    result.params.reverse = config.reverse;
    result.params.unshiftOnSpace = config.unshiftOnSpace;
    result.afcRangeHz = config.afcRangeHz;
    result.afc = config.afc;
    result.atc = config.atc;
    result.squelch = config.squelch;
    return result;
}

} // namespace

class RttyDecoder::Impl {
public:
    explicit Impl(const RttyDecoderConfig &config)
        : config(config)
    {
        auto params = makeConfig(config);
        switch (config.engine) {
        case RttyDecoderEngine::Matched:
            decoder = std::make_unique<gtty::MatchedFilterDemod>(params);
            break;
        case RttyDecoderEngine::MatchedNormal:
            params.filterLengthBits = 0.6;
            params.matchedWindow = 1;
            params.atcTauSec = 0.3;
            params.bitWindow = 0.33;
            decoder = std::make_unique<gtty::MatchedFilterDemod>(params);
            break;
        case RttyDecoderEngine::MatchedSelective:
            params.filterLengthBits = 1.0;
            params.matchedWindow = 1;
            params.atcTauSec = 0.25;
            params.bitWindow = 0.33;
            decoder = std::make_unique<gtty::MatchedFilterDemod>(params);
            break;
        case RttyDecoderEngine::Correlator:
            decoder = std::make_unique<gtty::CorrelatorDemod>(params);
            break;
        case RttyDecoderEngine::Ml:
            decoder = std::make_unique<gtty::MlDemod>(params);
            break;
        case RttyDecoderEngine::Codec2:
#ifdef LOGGER_WITH_RTTY_CODEC2
        {
            auto codec = std::make_unique<gtty::Codec2Demod>(params);
            if (!codec->ready())
                throw std::runtime_error("Cannot initialize the RTTY codec2 decoder");
            decoder = std::move(codec);
            break;
        }
#else
            throw std::invalid_argument("RTTY codec2 decoder is unavailable");
#endif
        }
        decoder->onChar = [this](char c) { text.push_back(c); };
    }

    RttyDecoderConfig config;
    std::unique_ptr<gtty::RttyDemodulator> decoder;
    std::string text;
};

RttyDecoder::RttyDecoder(const RttyDecoderConfig &config)
    : m_impl(std::make_unique<Impl>(config))
{
}

RttyDecoder::~RttyDecoder() = default;

bool rttyDecoderEngineAvailable(RttyDecoderEngine engine)
{
    switch (engine) {
    case RttyDecoderEngine::Matched:
    case RttyDecoderEngine::MatchedNormal:
    case RttyDecoderEngine::MatchedSelective:
    case RttyDecoderEngine::Correlator:
    case RttyDecoderEngine::Ml:
        return true;
    case RttyDecoderEngine::Codec2:
#ifdef LOGGER_WITH_RTTY_CODEC2
        return true;
#else
        return false;
#endif
    }
    return false;
}

RttyDecodeResult RttyDecoder::process(const float *samples, std::size_t count)
{
    if (samples == nullptr && count != 0) {
        throw std::invalid_argument("RTTY samples must not be null");
    }
    for (std::size_t i = 0; i < count; ++i) {
        if (!std::isfinite(samples[i])) {
            throw std::invalid_argument("RTTY samples must be finite");
        }
    }
    if (count == 0) return {};
    m_impl->decoder->process(samples, count);
    std::vector<gtty::ScopePoint> points;
    m_impl->decoder->takeScope(points);
    RttyDecodeResult result;
    result.text.swap(m_impl->text);
    result.scope.reserve(points.size());
    for (const auto &point : points) {
        result.scope.push_back({point.x, point.y});
    }
    return result;
}

void RttyDecoder::reset()
{
    m_impl = std::make_unique<Impl>(m_impl->config);
}

} // namespace logger
