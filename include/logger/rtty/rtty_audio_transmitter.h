// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "logger/rtty/rtty_afsk_waveform.h"
#include "logger/rtty/rtty_audio_output.h"

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace logger {

struct RttyAudioTransmitterConfig {
    RttyAudioOutputConfig output;
    RttyAfskConfig waveform;
};

enum class RttyAudioTransmitterState {
    Stopped, Preparing, Prepared, Starting, Running, Draining, Stopping, Finished, Error
};

struct RttyAudioTransmitterSnapshot {
    RttyAudioTransmitterState state = RttyAudioTransmitterState::Stopped;
    std::string error;
    std::string acceptedText;
    double outputLatencySeconds = 0;
};

// Audio only: the caller must independently coordinate PTT and radio safety.
class RttyAudioTransmitter final {
public:
    explicit RttyAudioTransmitter(std::unique_ptr<RttyAudioOutput> output = makeRttyAudioOutput());
    ~RttyAudioTransmitter();
    RttyAudioTransmitter(const RttyAudioTransmitter &) = delete;
    RttyAudioTransmitter &operator=(const RttyAudioTransmitter &) = delete;

    // Control methods belong to one thread. prepare() validates and opens without
    // playing; start() permits audio only after Prepared. requestStop() does not
    // wait; stop() and destruction may wait indefinitely for a blocked driver.
    bool prepare(const RttyAudioTransmitterConfig &config, const std::string &text,
                 std::string &error);
    // Experimental indefinite diddle mode. The caller must enforce a TX time
    // limit independently, coordinate PTT, and stop on loss of control.
    // initialText may be empty; accepted text is not proof of playback.
    bool prepareDiddle(const RttyAudioTransmitterConfig &config, const std::string &initialText,
                       std::string &error);
    bool appendDiddleText(const std::string &text, std::string &accepted, std::string &error);
    bool finishDiddle(std::string &error);
    bool start(std::string &error);
    void requestStop();
    void stop();
    RttyAudioTransmitterSnapshot snapshot();
    // Text whose generated samples were accepted by output->write().
    // It may not have played and is not confirmation of RF transmission.
    RttyTextProgress takeSubmittedText();

private:
    bool prepareImpl(const RttyAudioTransmitterConfig &config, const std::string &text,
                     bool diddle, std::string &error);
    void run(RttyAudioOutputConfig config, std::unique_ptr<RttyAfskWaveform> waveform);

    std::unique_ptr<RttyAudioOutput> m_output;
    std::thread m_thread;
    std::atomic<bool> m_stopRequested{false};
    std::mutex m_mutex;
    std::condition_variable m_condition;
    RttyAudioTransmitterSnapshot m_snapshot;
    RttyTextProgress m_submittedText;
    std::unique_ptr<RttyAfskDiddleStream> m_diddle;
    bool m_startRequested = false;
};

} // namespace logger
