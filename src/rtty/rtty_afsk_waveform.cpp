// SPDX-License-Identifier: GPL-3.0-only
#include "logger/rtty/rtty_afsk_waveform.h"

#include "core/modem/rtty_modulator.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <stdexcept>
#include <utility>

namespace logger {
namespace {

class GeneratedText {
public:
    explicit GeneratedText(const RttyAfskConfig &config)
        : m_progress(config.variant, config.unshiftOnSpace) {}

    void collect(gtty::RttyModulator &modulator)
    {
        std::array<std::uint8_t, 64> codes{};
        for (auto count = modulator.takeSentCodes(codes.data(), codes.size()); count;
             count = modulator.takeSentCodes(codes.data(), codes.size())) {
            for (std::size_t i = 0; i < count; ++i) m_progress.record(codes[i]);
        }
    }

    RttyTextProgress take()
    {
        return m_progress.take();
    }

private:
    RttyBaudotProgress m_progress;
};

gtty::RttyParams paramsFor(const RttyAfskConfig &config)
{
    const double space = config.markHz + (config.reverse ? -config.shiftHz : config.shiftHz);
    if (!std::isfinite(config.sampleRate) || config.sampleRate < 4000 || config.sampleRate > 192000
        || !std::isfinite(config.baud) || config.baud < 30 || config.baud > 100
        || !std::isfinite(config.markHz) || !std::isfinite(config.shiftHz) || config.shiftHz <= 0
        || config.markHz <= 0 || space <= 0 || config.markHz >= config.sampleRate / 2
        || space >= config.sampleRate / 2
        || (config.stopBits != 1.0 && config.stopBits != 1.5 && config.stopBits != 2.0)
        || !std::isfinite(config.finalMarkBits)
        || config.finalMarkBits < 1.0 || config.finalMarkBits > 8.0
        || !std::isfinite(config.amplitude) || config.amplitude <= 0.0f || config.amplitude > 1.0f
        || config.preambleLetters < 0 || config.preambleLetters > 10
        || (config.variant != RttyBaudotVariant::Ita2
            && config.variant != RttyBaudotVariant::UsTty)) {
        throw std::invalid_argument("Invalid RTTY AFSK configuration");
    }
    gtty::RttyParams params;
    params.baud = config.baud;
    params.markFreq = config.markHz;
    params.shift = config.shiftHz;
    params.reverse = config.reverse;
    params.stopBits = config.stopBits;
    params.unshiftOnSpace = config.unshiftOnSpace;
    params.variant = config.variant == RttyBaudotVariant::Ita2
        ? gtty::BaudotVariant::ITA2 : gtty::BaudotVariant::USTTY;
    return params;
}

std::size_t generateDecay(gtty::RttyModulator &modulator, float *samples,
                          std::size_t capacity, std::size_t &remaining, std::size_t total)
{
    const auto count = std::min(capacity, remaining);
    modulator.generate(samples, count);
    for (std::size_t i = 0; i < count; ++i)
        samples[i] *= static_cast<float>(remaining - i - 1) / static_cast<float>(total);
    remaining -= count;
    return count;
}

} // namespace

class RttyAfskWaveform::Impl {
public:
    Impl(const RttyAfskConfig &config, const std::string &text)
        : params(paramsFor(config)), modulator(config.sampleRate, params), generated(config),
          bitSamples(static_cast<std::size_t>(config.sampleRate / config.baud)),
          markSamples(static_cast<std::size_t>(
              std::ceil(config.finalMarkBits * config.sampleRate / config.baud))),
          decaySamples(static_cast<std::size_t>(std::ceil(0.004 * config.sampleRate))),
          decayTotal(decaySamples)
    {
        auto message = encodeRttyBaudot(text, config.variant, config.unshiftOnSpace,
                                       config.preambleLetters);
        accepted = std::move(message.text);
        modulator.setAmplitude(config.amplitude);
        modulator.setIdleMode(gtty::RttyModulator::Idle::Mark);
        for (const auto code : message.codes) {
            if (!modulator.queueCode(code))
                throw std::runtime_error("RTTY modulation queue is full");
        }
    }

    enum class Stage { Message, FinalMark, Decay, Done };
    gtty::RttyParams params;
    gtty::RttyModulator modulator;
    GeneratedText generated;
    std::string accepted;
    Stage stage = Stage::Message;
    std::size_t bitSamples;
    std::size_t markSamples;
    std::size_t decaySamples;
    std::size_t decayTotal;
};

RttyAfskWaveform::RttyAfskWaveform(const RttyAfskConfig &config, const std::string &text)
    : m_impl(std::make_unique<Impl>(config, text))
{
}

RttyAfskWaveform::~RttyAfskWaveform() = default;

std::size_t RttyAfskWaveform::generate(float *samples, std::size_t capacity)
{
    if (!samples && capacity) throw std::invalid_argument("RTTY output buffer must not be null");
    std::size_t produced = 0;
    while (produced < capacity && m_impl->stage != Impl::Stage::Done) {
        if (m_impl->stage == Impl::Stage::Message) {
            const auto count = m_impl->modulator.pending() > 1
                ? std::min(capacity - produced, m_impl->bitSamples) : std::size_t{1};
            m_impl->modulator.generate(samples + produced, count);
            m_impl->generated.collect(m_impl->modulator);
            produced += count;
            if (m_impl->modulator.pending() == 0 && !m_impl->modulator.busy()) {
                --m_impl->markSamples;
                m_impl->stage = Impl::Stage::FinalMark;
            }
        } else if (m_impl->stage == Impl::Stage::FinalMark) {
            const auto count = std::min(capacity - produced, m_impl->markSamples);
            m_impl->modulator.generate(samples + produced, count);
            produced += count;
            m_impl->markSamples -= count;
            if (!m_impl->markSamples) {
                m_impl->stage = Impl::Stage::Decay;
            }
        } else {
            produced += generateDecay(m_impl->modulator, samples + produced, capacity - produced,
                                      m_impl->decaySamples, m_impl->decayTotal);
            if (!m_impl->decaySamples) m_impl->stage = Impl::Stage::Done;
        }
    }
    return produced;
}

bool RttyAfskWaveform::finished() const
{
    return m_impl->stage == Impl::Stage::Done;
}

RttyTextProgress RttyAfskWaveform::takeGeneratedText()
{
    return m_impl->generated.take();
}

const std::string &RttyAfskWaveform::acceptedText() const
{
    return m_impl->accepted;
}

class RttyAfskDiddleStream::Impl {
public:
    explicit Impl(const RttyAfskConfig &config)
        : config(config), params(paramsFor(config)), modulator(config.sampleRate, params), generated(config),
          bitSamples(static_cast<std::size_t>(config.sampleRate / config.baud)),
          flushSamples(static_cast<std::size_t>(
              std::ceil((6.0 + config.stopBits) * config.sampleRate / config.baud)) + 1),
          markSamples(static_cast<std::size_t>(
              std::ceil(config.finalMarkBits * config.sampleRate / config.baud))),
          decaySamples(static_cast<std::size_t>(std::ceil(0.004 * config.sampleRate))),
          decayTotal(decaySamples)
    {
        modulator.setAmplitude(config.amplitude);
        modulator.setIdleMode(gtty::RttyModulator::Idle::Diddle);
    }

    enum class Stage { Running, FlushingDiddle, FinalMark, Decay, Done };
    static constexpr std::size_t maxPendingCodes = 4096;
    RttyAfskConfig config;
    gtty::RttyParams params;
    gtty::RttyModulator modulator;
    GeneratedText generated;
    std::deque<std::uint8_t> waiting;
    Stage stage = Stage::Running;
    bool finishRequested = false;
    bool hasText = false;
    std::size_t bitSamples;
    std::size_t flushSamples;
    std::size_t markSamples;
    std::size_t decaySamples;
    std::size_t decayTotal;
};

RttyAfskDiddleStream::RttyAfskDiddleStream(const RttyAfskConfig &config)
    : m_impl(std::make_unique<Impl>(config))
{
}

RttyAfskDiddleStream::~RttyAfskDiddleStream() = default;

std::string RttyAfskDiddleStream::append(const std::string &text)
{
    if (m_impl->finishRequested) throw std::logic_error("RTTY diddle stream is finishing");
    const auto &config = m_impl->config;
    auto message = encodeRttyBaudot(text, config.variant, config.unshiftOnSpace,
                                   m_impl->hasText ? 0 : config.preambleLetters);
    const auto pending = m_impl->waiting.size() + m_impl->modulator.pending();
    if (message.codes.size() > Impl::maxPendingCodes - pending)
        throw std::length_error("RTTY diddle stream queue is full");
    auto waiting = m_impl->waiting;
    waiting.insert(waiting.end(), message.codes.begin(), message.codes.end());
    m_impl->waiting.swap(waiting);
    m_impl->hasText = true;
    return message.text;
}

void RttyAfskDiddleStream::requestFinish()
{
    m_impl->finishRequested = true;
}

std::size_t RttyAfskDiddleStream::generate(float *samples, std::size_t capacity)
{
    if (!samples && capacity) throw std::invalid_argument("RTTY output buffer must not be null");
    std::size_t produced = 0;
    while (produced < capacity && m_impl->stage != Impl::Stage::Done) {
        if (m_impl->stage == Impl::Stage::Running) {
            while (!m_impl->waiting.empty()
                   && m_impl->modulator.queueCode(m_impl->waiting.front()))
                m_impl->waiting.pop_front();
            if (m_impl->finishRequested && m_impl->waiting.empty()
                && m_impl->modulator.pending() == 0 && !m_impl->modulator.busy()) {
                m_impl->modulator.setIdleMode(gtty::RttyModulator::Idle::Mark);
                m_impl->stage = Impl::Stage::FlushingDiddle;
                continue;
            }
            const auto count = m_impl->finishRequested ? std::size_t{1}
                : m_impl->waiting.empty() && m_impl->modulator.pending() == 0
                    ? capacity - produced : std::min(capacity - produced, m_impl->bitSamples);
            m_impl->modulator.generate(samples + produced, count);
            m_impl->generated.collect(m_impl->modulator);
            produced += count;
        } else if (m_impl->stage == Impl::Stage::FlushingDiddle) {
            const auto count = std::min(capacity - produced, m_impl->flushSamples);
            m_impl->modulator.generate(samples + produced, count);
            produced += count;
            m_impl->flushSamples -= count;
            if (!m_impl->flushSamples) m_impl->stage = Impl::Stage::FinalMark;
        } else if (m_impl->stage == Impl::Stage::FinalMark) {
            const auto count = std::min(capacity - produced, m_impl->markSamples);
            m_impl->modulator.generate(samples + produced, count);
            produced += count;
            m_impl->markSamples -= count;
            if (!m_impl->markSamples) m_impl->stage = Impl::Stage::Decay;
        } else {
            produced += generateDecay(m_impl->modulator, samples + produced, capacity - produced,
                                      m_impl->decaySamples, m_impl->decayTotal);
            if (!m_impl->decaySamples) m_impl->stage = Impl::Stage::Done;
        }
    }
    return produced;
}

bool RttyAfskDiddleStream::finished() const
{
    return m_impl->stage == Impl::Stage::Done;
}

RttyTextProgress RttyAfskDiddleStream::takeGeneratedText()
{
    return m_impl->generated.take();
}

} // namespace logger
