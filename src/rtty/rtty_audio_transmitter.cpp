// SPDX-License-Identifier: GPL-3.0-only
#include "logger/rtty/rtty_audio_transmitter.h"

#include <array>
#include <cmath>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace logger {
namespace {
bool active(RttyAudioTransmitterState state)
{
    return state == RttyAudioTransmitterState::Preparing
        || state == RttyAudioTransmitterState::Prepared
        || state == RttyAudioTransmitterState::Starting
        || state == RttyAudioTransmitterState::Running
        || state == RttyAudioTransmitterState::Draining
        || state == RttyAudioTransmitterState::Stopping;
}

void appendError(std::string &error, const std::string &additional)
{
    if (additional.empty()) return;
    if (!error.empty()) error += "; ";
    error += additional;
}
} // namespace

RttyAudioTransmitter::RttyAudioTransmitter(std::unique_ptr<RttyAudioOutput> output)
    : m_output(std::move(output))
{
    if (!m_output) throw std::invalid_argument("RTTY audio output must not be null");
}

RttyAudioTransmitter::~RttyAudioTransmitter()
{
    stop();
}

bool RttyAudioTransmitter::prepare(const RttyAudioTransmitterConfig &config,
                                   const std::string &text, std::string &error)
{
    return prepareImpl(config, text, false, error);
}

bool RttyAudioTransmitter::prepareDiddle(const RttyAudioTransmitterConfig &config,
                                         const std::string &initialText, std::string &error)
{
    return prepareImpl(config, initialText, true, error);
}

bool RttyAudioTransmitter::prepareImpl(const RttyAudioTransmitterConfig &config,
                                       const std::string &text, bool diddle, std::string &error)
{
    error.clear();
    {
        std::lock_guard lock(m_mutex);
        if (active(m_snapshot.state)) {
            error = "RTTY audio transmitter is already active";
            return false;
        }
    }
    if (!std::isfinite(config.output.sampleRate)
        || config.output.sampleRate != config.waveform.sampleRate) {
        error = "RTTY waveform and output sample rates must match";
        return false;
    }
    std::unique_ptr<RttyAfskWaveform> waveform;
    std::unique_ptr<RttyAfskDiddleStream> stream;
    std::string accepted;
    try {
        if (diddle) {
            stream = std::make_unique<RttyAfskDiddleStream>(config.waveform);
            if (!text.empty()) accepted = stream->append(text);
        } else {
            waveform = std::make_unique<RttyAfskWaveform>(config.waveform, text);
            accepted = waveform->acceptedText();
        }
    } catch (const std::invalid_argument &exception) {
        error = exception.what();
        return false;
    } catch (const std::length_error &exception) {
        error = exception.what();
        return false;
    } catch (const std::runtime_error &exception) {
        error = exception.what();
        return false;
    }
    if (m_thread.joinable()) m_thread.join();
    m_stopRequested.store(false);
    {
        std::lock_guard lock(m_mutex);
        m_snapshot = {};
        m_snapshot.state = RttyAudioTransmitterState::Preparing;
        m_snapshot.acceptedText = std::move(accepted);
        m_diddle = std::move(stream);
        m_startRequested = false;
    }
    try {
        m_thread = std::thread(&RttyAudioTransmitter::run, this, config.output, std::move(waveform));
    } catch (const std::system_error &exception) {
        error = exception.what();
        std::lock_guard lock(m_mutex);
        m_snapshot.state = RttyAudioTransmitterState::Error;
        m_snapshot.error = error;
        return false;
    }
    return true;
}

bool RttyAudioTransmitter::appendDiddleText(const std::string &text, std::string &accepted,
                                             std::string &error)
{
    std::lock_guard lock(m_mutex);
    accepted.clear();
    error.clear();
    if (!m_diddle || !active(m_snapshot.state) || m_stopRequested.load()
        || m_snapshot.state == RttyAudioTransmitterState::Draining
        || m_snapshot.state == RttyAudioTransmitterState::Stopping) {
        error = "RTTY diddle output is not accepting text";
        return false;
    }
    try {
        accepted = m_diddle->append(text);
    } catch (const std::invalid_argument &exception) {
        error = exception.what();
        return false;
    } catch (const std::length_error &exception) {
        error = exception.what();
        return false;
    } catch (const std::logic_error &exception) {
        error = exception.what();
        return false;
    }
    return true;
}

bool RttyAudioTransmitter::finishDiddle(std::string &error)
{
    std::lock_guard lock(m_mutex);
    error.clear();
    if (!m_diddle || !active(m_snapshot.state) || m_stopRequested.load()
        || m_snapshot.state == RttyAudioTransmitterState::Draining
        || m_snapshot.state == RttyAudioTransmitterState::Stopping) {
        error = "RTTY diddle output cannot be finished";
        return false;
    }
    m_diddle->requestFinish();
    return true;
}

bool RttyAudioTransmitter::start(std::string &error)
{
    std::lock_guard lock(m_mutex);
    error.clear();
    if (m_snapshot.state != RttyAudioTransmitterState::Prepared || m_stopRequested.load()) {
        error = "RTTY audio output is not prepared";
        return false;
    }
    m_startRequested = true;
    m_snapshot.state = RttyAudioTransmitterState::Starting;
    m_condition.notify_one();
    return true;
}

void RttyAudioTransmitter::requestStop()
{
    m_stopRequested.store(true);
    std::lock_guard lock(m_mutex);
    if (active(m_snapshot.state)) m_snapshot.state = RttyAudioTransmitterState::Stopping;
    m_condition.notify_one();
}

void RttyAudioTransmitter::stop()
{
    requestStop();
    if (m_thread.joinable()) m_thread.join();
}

RttyAudioTransmitterSnapshot RttyAudioTransmitter::snapshot()
{
    std::lock_guard lock(m_mutex);
    return m_snapshot;
}

RttyTextProgress RttyAudioTransmitter::takeSubmittedText()
{
    std::lock_guard lock(m_mutex);
    return std::exchange(m_submittedText, {});
}

void RttyAudioTransmitter::run(RttyAudioOutputConfig config,
                               std::unique_ptr<RttyAfskWaveform> waveform)
{
    std::string error;
    double latency = 0;
    bool opened = m_output->open(config, latency, error);
    bool started = false;
    bool completed = false;
    if (!opened && error.empty()) error = "Cannot open RTTY audio output";
    if (opened) {
        std::unique_lock lock(m_mutex);
        if (!m_stopRequested.load()) {
            m_snapshot.outputLatencySeconds = latency;
            m_snapshot.state = RttyAudioTransmitterState::Prepared;
            m_condition.wait(lock, [this] { return m_startRequested || m_stopRequested.load(); });
        }
        lock.unlock();
        if (!m_stopRequested.load()) {
            started = m_output->start(error);
            if (!started && error.empty()) error = "Cannot start RTTY audio output";
        }
        if (started && !m_stopRequested.load()) {
            {
                std::lock_guard statusLock(m_mutex);
                if (!m_stopRequested.load()) m_snapshot.state = RttyAudioTransmitterState::Running;
            }
            std::array<float, 256> samples;
            bool finished = false;
            while (!finished && !m_stopRequested.load()) {
                std::size_t count = 0;
                RttyTextProgress progress;
                if (waveform) {
                    count = waveform->generate(samples.data(), samples.size());
                    finished = waveform->finished();
                    progress = waveform->takeGeneratedText();
                } else {
                    std::lock_guard statusLock(m_mutex);
                    count = m_diddle->generate(samples.data(), samples.size());
                    finished = m_diddle->finished();
                    progress = m_diddle->takeGeneratedText();
                }
                if (m_stopRequested.load()) break;
                if (count && !m_output->write(samples.data(), count, error)) {
                    if (error.empty()) error = "Cannot write RTTY audio output";
                    break;
                }
                if (count) {
                    std::lock_guard statusLock(m_mutex);
                    constexpr std::size_t maxCharacters = 4096;
                    const auto available = maxCharacters - m_submittedText.text.size();
                    m_submittedText.text.append(progress.text, 0, available);
                    m_submittedText.droppedCharacters += progress.droppedCharacters
                        + (progress.text.size() > available ? progress.text.size() - available : 0);
                }
            }
            if (error.empty() && !m_stopRequested.load() && finished) {
                {
                    std::lock_guard statusLock(m_mutex);
                    if (!m_stopRequested.load()) m_snapshot.state = RttyAudioTransmitterState::Draining;
                }
                if (!m_stopRequested.load()) {
                    error = m_output->drain();
                    completed = error.empty();
                }
            }
        }
        if (!completed) appendError(error, m_output->abort());
        appendError(error, m_output->close());
    }
    std::lock_guard lock(m_mutex);
    m_snapshot.error = error;
    m_snapshot.state = !error.empty() ? RttyAudioTransmitterState::Error
        : completed && !m_stopRequested.load() ? RttyAudioTransmitterState::Finished
                                               : RttyAudioTransmitterState::Stopped;
}

} // namespace logger
