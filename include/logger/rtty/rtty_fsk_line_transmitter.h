// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "logger/rtty/rtty_fsk_diddle_queue.h"

#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace logger {

// Logical mark/space only. The implementation owns electrical polarity and
// must return failures rather than throw, including an unknown driver result.
class RttyFskLine {
public:
    virtual ~RttyFskLine() = default;
    virtual bool setMark(bool mark, std::string &error) = 0;
};

enum class RttyFskLineState { Stopped, Preparing, Prepared, Starting, Running, Finished, Error };

struct RttyFskLineSnapshot {
    RttyFskLineState state = RttyFskLineState::Stopped;
    std::string error;
    std::string acceptedText;
};

// Does not open a port or operate PTT. Not connected to the application TX
// path. The caller must exclusively own the line and coordinate radio safety.
class RttyFskLineTransmitter final {
public:
    using LineFactory = std::function<std::unique_ptr<RttyFskLine>(std::string &error)>;
    explicit RttyFskLineTransmitter(std::unique_ptr<RttyFskLine> line);
    // Called on the worker during preparation. It must report driver errors
    // through error rather than throw, and must not operate PTT.
    explicit RttyFskLineTransmitter(LineFactory factory);
    ~RttyFskLineTransmitter();
    RttyFskLineTransmitter(const RttyFskLineTransmitter &) = delete;
    RttyFskLineTransmitter &operator=(const RttyFskLineTransmitter &) = delete;

    // Control methods belong to one thread. prepare() asynchronously sets
    // idle mark but does not send data. The caller must wait for Prepared
    // before start(). Even preparation can change the physical line.
    // maxLateness must be positive and less than half a bit.
    bool prepare(const RttyFskConfig &config, const std::string &text, double baud,
                 std::chrono::nanoseconds maxLateness, std::string &error);
    // Streaming TX must be supervised by a separate PTT time limit.
    bool prepareDiddle(const RttyFskConfig &config, const std::string &initialText, double baud,
                       std::chrono::nanoseconds maxLateness, std::string &error);
    bool appendDiddleText(const std::string &text, std::string &accepted, std::string &error);
    bool finishDiddle(std::string &error);
    bool start(std::string &error);
    // Compatibility shortcut: prepares and starts automatically.
    bool start(const RttyFskConfig &config, const std::string &text, double baud,
               std::chrono::nanoseconds maxLateness, std::string &error);
    // A driver call may block. A write scheduled before requestStop() may
    // start or finish after it returns; it cannot interrupt a driver call.
    void requestStop();
    void stop(); // Joins the worker and can block on the driver.
    RttyFskLineSnapshot snapshot();
    // Text whose complete frame timing elapsed, not proof of physical output.
    RttyTextProgress takeOutputText();

private:
    bool prepareImpl(const RttyFskConfig &config, const std::string &text, double baud,
                     std::chrono::nanoseconds maxLateness, bool autoStart, bool diddle,
                     std::string &error);
    void run(std::unique_ptr<RttyFskFrame> frame, double baud, double stopBits,
             std::chrono::nanoseconds maxLateness);

    std::unique_ptr<RttyFskLine> m_line;
    LineFactory m_factory;
    std::thread m_thread;
    std::mutex m_mutex;
    std::condition_variable m_condition;
    bool m_stopRequested = false;
    bool m_startRequested = false;
    RttyFskLineSnapshot m_snapshot;
    std::unique_ptr<RttyFskDiddleQueue> m_diddle;
    std::unique_ptr<RttyBaudotProgress> m_progress;
};

} // namespace logger
