// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "logger/rtty/rtty_fsk_diddle_queue.h"

#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace logger {

// Driver results describe host operations, not the physical state of TXD.
class RttyFskUartPort {
public:
    virtual ~RttyFskUartPort() = default;
    virtual bool writeCode(std::uint8_t code, std::string &error) = 0;
    virtual bool queued(std::size_t &bytes, std::string &error) = 0;
    virtual std::string close() = 0;
};

enum class RttyFskUartState { Stopped, Preparing, Prepared, Starting, Running, Finished, Error };

struct RttyFskUartSnapshot {
    RttyFskUartState state = RttyFskUartState::Stopped;
    std::string error;
    std::string acceptedText;
};

// Audio and PTT are controlled separately. Factory and port methods run on the
// worker and report failures, including uncertain writes, without throwing.
class RttyFskUartTransmitter final {
public:
    using PortFactory = std::function<std::unique_ptr<RttyFskUartPort>(
        double baud, double stopBits, std::string &error)>;
    explicit RttyFskUartTransmitter(PortFactory factory);
    ~RttyFskUartTransmitter();
    RttyFskUartTransmitter(const RttyFskUartTransmitter &) = delete;
    RttyFskUartTransmitter &operator=(const RttyFskUartTransmitter &) = delete;

    bool prepare(const RttyFskConfig &config, const std::string &text, double baud,
                 std::string &error);
    // Streaming TX must be supervised by a separate PTT time limit.
    bool prepareDiddle(const RttyFskConfig &config, const std::string &initialText,
                       double baud, std::string &error);
    bool appendDiddleText(const std::string &text, std::string &accepted, std::string &error);
    bool finishDiddle(std::string &error);
    bool start(std::string &error);
    void requestStop();
    void stop();
    RttyFskUartSnapshot snapshot();
    // Text whose code was accepted by the host UART write, not proof of TX.
    RttyTextProgress takeOutputText();

private:
    bool prepareImpl(const RttyFskConfig &config, const std::string &text, double baud,
                     bool diddle, std::string &error);
    void run(std::unique_ptr<RttyFskFrame> frame, double baud, double stopBits);

    PortFactory m_factory;
    std::thread m_thread;
    std::mutex m_mutex;
    std::condition_variable m_condition;
    bool m_stopRequested = false;
    bool m_startRequested = false;
    RttyFskUartSnapshot m_snapshot;
    std::unique_ptr<RttyFskDiddleQueue> m_diddle;
    std::unique_ptr<RttyBaudotProgress> m_progress;
};

} // namespace logger
