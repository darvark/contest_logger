// SPDX-License-Identifier: GPL-3.0-only
#include "logger/rtty/rtty_fsk_uart_transmitter.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace logger {

RttyFskUartTransmitter::RttyFskUartTransmitter(PortFactory factory)
    : m_factory(std::move(factory))
{
    if (!m_factory) throw std::invalid_argument("RTTY FSK UART factory is required");
}

RttyFskUartTransmitter::~RttyFskUartTransmitter()
{
    stop();
}

bool RttyFskUartTransmitter::prepare(const RttyFskConfig &config, const std::string &text,
                                     double baud, std::string &error)
{
    return prepareImpl(config, text, baud, false, error);
}

bool RttyFskUartTransmitter::prepareDiddle(const RttyFskConfig &config, const std::string &text,
                                           double baud, std::string &error)
{
    return prepareImpl(config, text, baud, true, error);
}

bool RttyFskUartTransmitter::prepareImpl(const RttyFskConfig &config, const std::string &text,
                                         double baud, bool diddle, std::string &error)
{
    error.clear();
    if (!std::isfinite(baud) || baud < 30 || baud > 100) {
        error = "Invalid RTTY FSK UART baud rate";
        return false;
    }
    {
        std::lock_guard lock(m_mutex);
        if (m_snapshot.state == RttyFskUartState::Error) {
            error = "RTTY FSK UART requires recovery after an error";
            return false;
        }
        if (m_snapshot.state != RttyFskUartState::Stopped
            && m_snapshot.state != RttyFskUartState::Finished) {
            error = "RTTY FSK UART is already active";
            return false;
        }
    }
    std::unique_ptr<RttyFskFrame> frame;
    std::unique_ptr<RttyFskDiddleQueue> stream;
    std::unique_ptr<RttyBaudotProgress> progress;
    std::string accepted;
    try {
        if (diddle) {
            stream = std::make_unique<RttyFskDiddleQueue>(config);
            if (!text.empty()) accepted = stream->append(text);
        } else {
            frame = std::make_unique<RttyFskFrame>(config, text);
            accepted = frame->acceptedText();
        }
        progress = std::make_unique<RttyBaudotProgress>(config.variant, config.unshiftOnSpace);
    } catch (const std::invalid_argument &exception) {
        error = exception.what();
        return false;
    } catch (const std::length_error &exception) {
        error = exception.what();
        return false;
    }
    if (m_thread.joinable()) m_thread.join();
    {
        std::lock_guard lock(m_mutex);
        m_stopRequested = false;
        m_startRequested = false;
        m_snapshot = {RttyFskUartState::Preparing, {}, std::move(accepted)};
        m_diddle = std::move(stream);
        if (m_progress) m_progress->reset(config.variant, config.unshiftOnSpace);
        else m_progress = std::move(progress);
    }
    try {
        m_thread = std::thread(&RttyFskUartTransmitter::run, this, std::move(frame),
                               baud, config.stopBits);
    } catch (const std::system_error &exception) {
        error = exception.what();
        std::lock_guard lock(m_mutex);
        m_snapshot.state = RttyFskUartState::Stopped;
        return false;
    }
    return true;
}

bool RttyFskUartTransmitter::appendDiddleText(const std::string &text, std::string &accepted,
                                              std::string &error)
{
    std::lock_guard lock(m_mutex);
    accepted.clear();
    error.clear();
    if (!m_diddle || m_stopRequested || (m_snapshot.state != RttyFskUartState::Preparing
        && m_snapshot.state != RttyFskUartState::Prepared
        && m_snapshot.state != RttyFskUartState::Starting
        && m_snapshot.state != RttyFskUartState::Running)) {
        error = "RTTY FSK UART is not accepting text";
        return false;
    }
    try {
        accepted = m_diddle->append(text);
    } catch (const std::logic_error &exception) {
        error = exception.what();
        return false;
    }
    return true;
}

bool RttyFskUartTransmitter::finishDiddle(std::string &error)
{
    std::lock_guard lock(m_mutex);
    error.clear();
    if (!m_diddle || m_stopRequested || (m_snapshot.state != RttyFskUartState::Preparing
        && m_snapshot.state != RttyFskUartState::Prepared
        && m_snapshot.state != RttyFskUartState::Starting
        && m_snapshot.state != RttyFskUartState::Running)) {
        error = "RTTY FSK UART cannot be finished";
        return false;
    }
    m_diddle->requestFinish();
    return true;
}

bool RttyFskUartTransmitter::start(std::string &error)
{
    std::lock_guard lock(m_mutex);
    error.clear();
    if (m_snapshot.state != RttyFskUartState::Prepared || m_stopRequested) {
        error = "RTTY FSK UART is not prepared";
        return false;
    }
    m_startRequested = true;
    m_snapshot.state = RttyFskUartState::Starting;
    m_condition.notify_one();
    return true;
}

void RttyFskUartTransmitter::requestStop()
{
    {
        std::lock_guard lock(m_mutex);
        m_stopRequested = true;
    }
    m_condition.notify_all();
}

void RttyFskUartTransmitter::stop()
{
    requestStop();
    if (m_thread.joinable()) m_thread.join();
}

RttyFskUartSnapshot RttyFskUartTransmitter::snapshot()
{
    std::lock_guard lock(m_mutex);
    return m_snapshot;
}

RttyTextProgress RttyFskUartTransmitter::takeOutputText()
{
    std::lock_guard lock(m_mutex);
    return m_progress ? m_progress->take() : RttyTextProgress{};
}

void RttyFskUartTransmitter::run(std::unique_ptr<RttyFskFrame> frame, double baud, double stopBits)
{
    using Clock = std::chrono::steady_clock;
    {
        std::lock_guard lock(m_mutex);
        if (m_stopRequested) {
            m_snapshot.state = RttyFskUartState::Stopped;
            return;
        }
    }
    std::string error;
    auto port = m_factory(baud, stopBits, error);
    if (!port && error.empty()) error = "Cannot open RTTY FSK UART";
    bool cancelled = false;
    if (port && error.empty()) {
        std::size_t queued = 0;
        if (!port->queued(queued, error) && error.empty()) error = "Cannot inspect RTTY FSK UART queue";
        if (error.empty() && queued) error = "RTTY FSK UART output queue is not empty";
    }
    if (port && error.empty()) {
        std::unique_lock lock(m_mutex);
        if (!m_stopRequested) {
            m_snapshot.state = RttyFskUartState::Prepared;
            m_condition.wait(lock, [this] { return m_startRequested || m_stopRequested; });
        }
        cancelled = m_stopRequested;
        if (!cancelled) m_snapshot.state = RttyFskUartState::Running;
    }
    if (port && error.empty() && !cancelled) {
        // The slowest of the requested and integer UART rate, and a full two
        // stop bits where 1.5/2 framing differs between UART implementations.
        const auto frameTime = std::chrono::duration_cast<Clock::duration>(
            std::chrono::duration<double>((stopBits == 1.0 ? 7.0 : 8.0)
                                           / std::min(baud, std::round(baud))));
        std::size_t nextCode = 0;
        for (;;) {
            std::optional<std::uint8_t> code;
            {
                std::lock_guard lock(m_mutex);
                if (m_stopRequested) { cancelled = true; break; }
                if (frame) {
                    if (nextCode < frame->serialCodes().size()) code = frame->serialCodes()[nextCode++];
                } else {
                    code = m_diddle->next();
                }
            }
            if (!code) break;
            if (!port->writeCode(*code, error)) {
                if (error.empty()) error = "RTTY FSK UART write failed";
                break;
            }
            {
                std::lock_guard lock(m_mutex);
                m_progress->record(*code);
            }
            auto deadline = Clock::now() + frameTime;
            const auto queueTimeout = Clock::now() + std::chrono::seconds(2);
            bool sawQueued = false;
            for (;;) {
                std::size_t queued = 0;
                if (!port->queued(queued, error)) {
                    if (error.empty()) error = "Cannot inspect RTTY FSK UART queue";
                    break;
                }
                if (queued) {
                    sawQueued = true;
                } else if (sawQueued) {
                    deadline = Clock::now() + frameTime;
                    sawQueued = false;
                }
                if (!queued && Clock::now() >= deadline) break;
                if (queued && Clock::now() >= queueTimeout) {
                    error = "RTTY FSK UART output queue did not drain";
                    break;
                }
                std::unique_lock lock(m_mutex);
                m_condition.wait_for(lock, std::chrono::milliseconds(5));
            }
            if (!error.empty()) break;
        }
        std::lock_guard lock(m_mutex);
        cancelled |= m_stopRequested;
    }
    if (port) {
        const std::string closeError = port->close();
        if (!closeError.empty()) {
            if (!error.empty()) error += "; ";
            error += closeError;
        }
    }
    std::lock_guard lock(m_mutex);
    m_snapshot.error = std::move(error);
    m_snapshot.state = !m_snapshot.error.empty() ? RttyFskUartState::Error
        : cancelled || m_stopRequested ? RttyFskUartState::Stopped : RttyFskUartState::Finished;
}

} // namespace logger
