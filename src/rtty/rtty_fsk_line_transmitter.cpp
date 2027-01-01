// SPDX-License-Identifier: GPL-3.0-only
#include "logger/rtty/rtty_fsk_line_transmitter.h"

#include <cmath>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace logger {

RttyFskLineTransmitter::RttyFskLineTransmitter(std::unique_ptr<RttyFskLine> line)
    : m_line(std::move(line))
{
    if (!m_line) throw std::invalid_argument("RTTY FSK line is required");
}

RttyFskLineTransmitter::RttyFskLineTransmitter(LineFactory factory)
    : m_factory(std::move(factory))
{
    if (!m_factory) throw std::invalid_argument("RTTY FSK line factory is required");
}

RttyFskLineTransmitter::~RttyFskLineTransmitter()
{
    stop();
}

bool RttyFskLineTransmitter::start(const RttyFskConfig &config, const std::string &text,
                                   double baud, std::chrono::nanoseconds maxLateness,
                                   std::string &error)
{
    return prepareImpl(config, text, baud, maxLateness, true, false, error);
}

bool RttyFskLineTransmitter::prepare(const RttyFskConfig &config, const std::string &text,
                                     double baud, std::chrono::nanoseconds maxLateness,
                                     std::string &error)
{
    return prepareImpl(config, text, baud, maxLateness, false, false, error);
}

bool RttyFskLineTransmitter::prepareDiddle(const RttyFskConfig &config, const std::string &text,
                                           double baud, std::chrono::nanoseconds maxLateness,
                                           std::string &error)
{
    return prepareImpl(config, text, baud, maxLateness, false, true, error);
}

bool RttyFskLineTransmitter::appendDiddleText(const std::string &text, std::string &accepted,
                                              std::string &error)
{
    std::lock_guard lock(m_mutex);
    accepted.clear();
    error.clear();
    if (!m_diddle || m_stopRequested || (m_snapshot.state != RttyFskLineState::Preparing
        && m_snapshot.state != RttyFskLineState::Prepared
        && m_snapshot.state != RttyFskLineState::Starting
        && m_snapshot.state != RttyFskLineState::Running)) {
        error = "RTTY FSK line is not accepting text";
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

bool RttyFskLineTransmitter::finishDiddle(std::string &error)
{
    std::lock_guard lock(m_mutex);
    error.clear();
    if (!m_diddle || m_stopRequested || (m_snapshot.state != RttyFskLineState::Preparing
        && m_snapshot.state != RttyFskLineState::Prepared
        && m_snapshot.state != RttyFskLineState::Starting
        && m_snapshot.state != RttyFskLineState::Running)) {
        error = "RTTY FSK line cannot be finished";
        return false;
    }
    m_diddle->requestFinish();
    return true;
}

bool RttyFskLineTransmitter::start(std::string &error)
{
    std::lock_guard lock(m_mutex);
    error.clear();
    if (m_snapshot.state != RttyFskLineState::Prepared || m_stopRequested) {
        error = "RTTY FSK line is not prepared";
        return false;
    }
    m_startRequested = true;
    m_snapshot.state = RttyFskLineState::Starting;
    m_condition.notify_one();
    return true;
}

bool RttyFskLineTransmitter::prepareImpl(const RttyFskConfig &config, const std::string &text,
                                         double baud, std::chrono::nanoseconds maxLateness,
                                         bool autoStart, bool diddle, std::string &error)
{
    error.clear();
    if (!std::isfinite(baud) || baud < 30.0 || baud > 100.0
        || maxLateness <= std::chrono::nanoseconds::zero()
        || std::chrono::duration<double>(maxLateness).count() >= 0.5 / baud) {
        error = "Invalid RTTY FSK timing";
        return false;
    }
    {
        std::lock_guard lock(m_mutex);
        if (m_snapshot.state == RttyFskLineState::Preparing
            || m_snapshot.state == RttyFskLineState::Prepared
            || m_snapshot.state == RttyFskLineState::Starting
            || m_snapshot.state == RttyFskLineState::Running) {
            error = "RTTY FSK line is already running";
            return false;
        }
        if (m_snapshot.state == RttyFskLineState::Error) {
            error = "RTTY FSK line requires recovery after an error";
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
        m_startRequested = autoStart;
        m_snapshot = {RttyFskLineState::Preparing, {}, std::move(accepted)};
        m_diddle = std::move(stream);
        if (m_progress) m_progress->reset(config.variant, config.unshiftOnSpace);
        else m_progress = std::move(progress);
    }
    try {
        m_thread = std::thread(&RttyFskLineTransmitter::run, this, std::move(frame),
                               baud, config.stopBits, maxLateness);
    } catch (const std::system_error &exception) {
        std::lock_guard lock(m_mutex);
        m_snapshot.state = RttyFskLineState::Stopped;
        error = exception.what();
        return false;
    }
    return true;
}

void RttyFskLineTransmitter::requestStop()
{
    {
        std::lock_guard lock(m_mutex);
        m_stopRequested = true;
    }
    m_condition.notify_all();
}

void RttyFskLineTransmitter::stop()
{
    requestStop();
    if (m_thread.joinable()) m_thread.join();
}

RttyFskLineSnapshot RttyFskLineTransmitter::snapshot()
{
    std::lock_guard lock(m_mutex);
    return m_snapshot;
}

RttyTextProgress RttyFskLineTransmitter::takeOutputText()
{
    std::lock_guard lock(m_mutex);
    return m_progress ? m_progress->take() : RttyTextProgress{};
}

void RttyFskLineTransmitter::run(std::unique_ptr<RttyFskFrame> frame, double baud, double stopBits,
                                 std::chrono::nanoseconds maxLateness)
{
    using Clock = std::chrono::steady_clock;
    {
        std::lock_guard lock(m_mutex);
        if (m_stopRequested) {
            m_snapshot.state = RttyFskLineState::Stopped;
            return;
        }
    }
    if (!m_line) {
        std::string openError;
        auto line = m_factory(openError);
        if (!line || !openError.empty()) {
            std::lock_guard lock(m_mutex);
            m_snapshot.state = RttyFskLineState::Error;
            m_snapshot.error = "RTTY FSK line open failed"
                + (openError.empty() ? std::string{} : ": " + openError);
            return;
        }
        m_line = std::move(line);
        std::lock_guard lock(m_mutex);
        if (m_stopRequested) {
            m_snapshot.state = RttyFskLineState::Stopped;
            return;
        }
    }
    std::string idleError;
    if (!m_line->setMark(true, idleError)) {
        std::lock_guard lock(m_mutex);
        m_snapshot.state = RttyFskLineState::Error;
        m_snapshot.error = "RTTY FSK idle mark failed"
            + (idleError.empty() ? std::string{} : ": " + idleError);
        return;
    }
    {
        std::unique_lock lock(m_mutex);
        if (!m_stopRequested && !m_startRequested) {
            m_snapshot.state = RttyFskLineState::Prepared;
            m_condition.wait(lock, [this] { return m_startRequested || m_stopRequested; });
        }
        if (m_stopRequested) {
            m_snapshot.state = RttyFskLineState::Stopped;
            return;
        }
        m_snapshot.state = RttyFskLineState::Running;
    }
    const auto start = Clock::now();
    std::string error;
    bool cancelled = false;
    bool currentMark = true;
    std::size_t halfBits = 0;
    std::size_t codeIndex = 0;
    std::optional<std::uint8_t> previous;

    for (;;) {
        const auto offset = std::chrono::duration_cast<Clock::duration>(
            std::chrono::duration<long double>(static_cast<long double>(halfBits) / (2 * baud)));
        const auto deadline = start + offset;
        std::optional<std::uint8_t> code;
        {
            std::unique_lock lock(m_mutex);
            if (m_condition.wait_until(lock, deadline, [this] { return m_stopRequested; })) {
                cancelled = true;
                break;
            }
            if (previous) m_progress->record(*previous);
            if (frame) {
                if (codeIndex < frame->serialCodes().size()) code = frame->serialCodes()[codeIndex++];
            } else {
                code = m_diddle->next();
            }
        }
        if (!code) break;
        const auto symbols = rttyFskCodeSymbols(*code, stopBits);
        for (const auto &symbol : symbols) {
            const auto symbolOffset = std::chrono::duration_cast<Clock::duration>(
                std::chrono::duration<long double>(static_cast<long double>(halfBits) / (2 * baud)));
            const auto symbolDeadline = start + symbolOffset;
            {
                std::unique_lock lock(m_mutex);
                if (m_condition.wait_until(lock, symbolDeadline, [this] { return m_stopRequested; })) {
                    cancelled = true;
                    break;
                }
            }
            if (Clock::now() - symbolDeadline > maxLateness) {
                error = "RTTY FSK timing deadline missed";
                break;
            }
            if (symbol.mark != currentMark || halfBits == 0) {
                std::string lineError;
                if (!m_line->setMark(symbol.mark, lineError)) {
                    error = "RTTY FSK line write failed";
                    if (!lineError.empty()) error += ": " + lineError;
                    break;
                }
                currentMark = symbol.mark;
                if (Clock::now() - symbolDeadline > maxLateness) {
                    error = "RTTY FSK timing deadline missed during line write";
                    break;
                }
            }
            halfBits += symbol.halfBits;
        }
        if (cancelled || !error.empty()) break;
        previous = *code;
    }
    if (cancelled || !error.empty()) {
        std::string lineError;
        if (!m_line->setMark(true, lineError)) {
            if (!error.empty()) error += "; ";
            error += "RTTY FSK idle mark failed";
            if (!lineError.empty()) error += ": " + lineError;
        }
    }
    {
        std::lock_guard lock(m_mutex);
        m_snapshot.error = std::move(error);
        m_snapshot.state = !m_snapshot.error.empty() ? RttyFskLineState::Error
            : cancelled ? RttyFskLineState::Stopped : RttyFskLineState::Finished;
    }
}

} // namespace logger
