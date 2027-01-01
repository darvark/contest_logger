// SPDX-License-Identifier: GPL-3.0-only
#include "logger/rtty/rtty_audio_receiver.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <stdexcept>
#include <system_error>

namespace logger {
namespace {
constexpr std::size_t kMaxPendingText = 65536;
constexpr std::size_t kMaxScopePoints = 1024;
constexpr auto kNoAudioTimeout = std::chrono::seconds(3);
}

RttyAudioReceiver::RttyAudioReceiver(std::unique_ptr<RttyAudioInput> input)
    : m_input(std::move(input))
{
    if (!m_input) throw std::invalid_argument("RTTY audio input must not be null");
}

RttyAudioReceiver::~RttyAudioReceiver()
{
    stop();
}

bool RttyAudioReceiver::start(const RttyAudioReceiverConfig &config, std::string &error)
{
    error.clear();
    {
        std::lock_guard lock(m_mutex);
        if (m_snapshot.state == RttyAudioReceiverState::Starting
            || m_snapshot.state == RttyAudioReceiverState::Running
            || m_snapshot.state == RttyAudioReceiverState::Stopping) {
            error = "RTTY audio receiver is already active";
            return false;
        }
    }
    if (m_thread.joinable()) m_thread.join();
    m_stopRequested.store(false);
    {
        std::lock_guard lock(m_mutex);
        m_snapshot = {};
        m_snapshot.state = RttyAudioReceiverState::Starting;
    }
    try {
        m_thread = std::thread(&RttyAudioReceiver::run, this, config);
    } catch (const std::system_error &exception) {
        error = exception.what();
        fail(error);
        return false;
    }
    return true;
}

void RttyAudioReceiver::requestStop()
{
    m_stopRequested.store(true);
    std::lock_guard lock(m_mutex);
    if (m_snapshot.state == RttyAudioReceiverState::Starting
        || m_snapshot.state == RttyAudioReceiverState::Running) {
        m_snapshot.state = RttyAudioReceiverState::Stopping;
    }
}

void RttyAudioReceiver::stop()
{
    requestStop();
    if (m_thread.joinable()) m_thread.join();
}

RttyAudioReceiverSnapshot RttyAudioReceiver::takeSnapshot()
{
    std::lock_guard lock(m_mutex);
    RttyAudioReceiverSnapshot result;
    result.state = m_snapshot.state;
    result.failure = m_snapshot.failure;
    result.error = m_snapshot.error;
    result.sampleRate = m_snapshot.sampleRate;
    result.droppedSamples = m_snapshot.droppedSamples;
    result.discontinuities = m_snapshot.discontinuities;
    result.text.swap(m_snapshot.text);
    result.scope.swap(m_snapshot.scope);
    result.additional.reserve(m_snapshot.additional.size());
    for (auto &decoder : m_snapshot.additional) {
        result.additional.push_back({decoder.engine, {}});
        result.additional.back().text.swap(decoder.text);
    }
    return result;
}

void RttyAudioReceiver::fail(const std::string &error, RttyAudioReceiverFailure kind)
{
    std::lock_guard lock(m_mutex);
    m_snapshot.state = RttyAudioReceiverState::Error;
    m_snapshot.failure = kind;
    if (!m_snapshot.error.empty()) m_snapshot.error += "; ";
    m_snapshot.error += error;
}

void RttyAudioReceiver::run(RttyAudioReceiverConfig config)
{
    std::string error;
    std::string failure;
    auto failureKind = RttyAudioReceiverFailure::Other;
    double sampleRate = 0;
    if (!m_input->open(config.input, sampleRate, error)) {
        fail(error.empty() ? "Cannot open RTTY audio input" : error,
             m_input->openFailureMayBeRetried()
                 ? RttyAudioReceiverFailure::RetryableInput : RttyAudioReceiverFailure::Other);
        return;
    }
    config.decoder.sampleRate = sampleRate;
    std::vector<std::unique_ptr<RttyDecoder>> decoders;
    try {
        std::vector<RttyDecoderEngine> engines{config.decoder.engine};
        std::vector<RttyDecoderEngine> overridden;
        for (const auto &override : config.additionalDecoderConfigs) {
            if (override.engine == config.decoder.engine
                || std::find(overridden.begin(), overridden.end(), override.engine) != overridden.end())
                throw std::invalid_argument("RTTY decoder overrides must be unique and separate from the primary");
            switch (override.engine) {
            case RttyDecoderEngine::Matched:
            case RttyDecoderEngine::MatchedNormal:
            case RttyDecoderEngine::MatchedSelective:
            case RttyDecoderEngine::Correlator:
            case RttyDecoderEngine::Ml:
            case RttyDecoderEngine::Codec2: break;
            default: throw std::invalid_argument("Unsupported RTTY decoder override");
            }
            overridden.push_back(override.engine);
        }
        for (const auto engine : config.additionalEngines) {
            if (std::find(engines.begin(), engines.end(), engine) != engines.end())
                throw std::invalid_argument("RTTY decoder engines must be unique");
            engines.push_back(engine);
        }
        for (const auto engine : engines) {
            auto decoder = config.decoder;
            const auto override = std::find_if(config.additionalDecoderConfigs.begin(),
                                                config.additionalDecoderConfigs.end(),
                [engine](const RttyDecoderConfig &candidate) { return candidate.engine == engine; });
            if (override != config.additionalDecoderConfigs.end()) decoder = *override;
            decoder.engine = engine;
            decoder.sampleRate = sampleRate;
            decoders.push_back(std::make_unique<RttyDecoder>(decoder));
        }
    } catch (const std::invalid_argument &exception) {
        failure = exception.what();
    } catch (const std::runtime_error &exception) {
        failure = exception.what();
    }
    if (failure.empty()) {
        std::lock_guard lock(m_mutex);
        if (!m_stopRequested.load()) {
            m_snapshot.sampleRate = sampleRate;
            for (const auto engine : config.additionalEngines)
                m_snapshot.additional.push_back({engine, {}});
            m_snapshot.state = RttyAudioReceiverState::Running;
        }
    }

    std::array<float, 4096> samples;
    auto lastAudio = std::chrono::steady_clock::now();
    while (failure.empty() && !m_stopRequested.load()) {
        const auto read = m_input->read(samples.data(), samples.size());
        if (!read.error.empty()) {
            failure = read.error;
            failureKind = RttyAudioReceiverFailure::RetryableInput;
            break;
        }
        if (read.samples > samples.size()) {
            failure = "Audio input returned too many samples";
            break;
        }
        if (read.discontinuities || read.droppedSamples) {
            if (read.discontinuities) {
                try {
                    for (auto &decoder : decoders) decoder->reset();
                } catch (const std::invalid_argument &exception) {
                    failure = exception.what();
                    break;
                } catch (const std::runtime_error &exception) {
                    failure = exception.what();
                    break;
                }
            }
            std::lock_guard lock(m_mutex);
            m_snapshot.discontinuities += read.discontinuities;
            m_snapshot.droppedSamples += read.droppedSamples;
        }
        if (read.samples == 0) {
            if (std::chrono::steady_clock::now() - lastAudio >= kNoAudioTimeout) {
                failure = "RTTY audio input stopped delivering samples";
                failureKind = RttyAudioReceiverFailure::RetryableInput;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }
        lastAudio = std::chrono::steady_clock::now();
        std::vector<RttyDecodeResult> decoded;
        decoded.reserve(decoders.size());
        try {
            for (auto &decoder : decoders)
                decoded.push_back(decoder->process(samples.data(), read.samples));
        } catch (const std::invalid_argument &exception) {
            failure = exception.what();
            break;
        } catch (const std::runtime_error &exception) {
            failure = exception.what();
            break;
        }
        bool textOverflow = false;
        {
            std::lock_guard lock(m_mutex);
            if (decoded[0].text.size() > kMaxPendingText - m_snapshot.text.size()) {
                textOverflow = true;
            } else {
                m_snapshot.text += decoded[0].text;
            }
            if (!decoded[0].scope.empty()) {
                const auto keep = std::min(decoded[0].scope.size(), kMaxScopePoints);
                m_snapshot.scope.assign(decoded[0].scope.end() - static_cast<std::ptrdiff_t>(keep),
                                        decoded[0].scope.end());
            }
            for (std::size_t i = 1; i < decoded.size(); ++i) {
                auto &text = m_snapshot.additional[i - 1].text;
                if (decoded[i].text.size() > kMaxPendingText - text.size()) {
                    textOverflow = true;
                } else {
                    text += decoded[i].text;
                }
            }
        }
        if (textOverflow) {
            failure = "RTTY receive text buffer overflow; decoded text was lost";
            break;
        }
    }
    const std::string closeError = m_input->close();
    if (!closeError.empty()) {
        failureKind = RttyAudioReceiverFailure::Other;
        if (!failure.empty()) failure += "; ";
        failure += closeError;
    }
    if (!failure.empty()) {
        fail(failure, failureKind);
        return;
    }
    std::lock_guard lock(m_mutex);
    if (m_snapshot.state != RttyAudioReceiverState::Error)
        m_snapshot.state = RttyAudioReceiverState::Stopped;
}

} // namespace logger
