// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "logger/rtty/rtty_audio_input.h"
#include "logger/rtty/rtty_decoder.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace logger {

struct RttyAudioReceiverConfig {
    RttyAudioInputConfig input;
    RttyDecoderConfig decoder;
    std::vector<RttyDecoderEngine> additionalEngines;
    // Overrides are keyed by engine; the input's actual sample rate is shared.
    // An override can be retained while its engine is disabled.
    std::vector<RttyDecoderConfig> additionalDecoderConfigs;
};

enum class RttyAudioReceiverState { Stopped, Starting, Running, Stopping, Error };

enum class RttyAudioReceiverFailure { None, RetryableInput, Other };

struct RttyAdditionalDecoderSnapshot {
    RttyDecoderEngine engine = RttyDecoderEngine::Matched;
    std::string text;
};

struct RttyAudioReceiverSnapshot {
    RttyAudioReceiverState state = RttyAudioReceiverState::Stopped;
    RttyAudioReceiverFailure failure = RttyAudioReceiverFailure::None;
    std::string error;
    std::string text;
    std::vector<RttyScopePoint> scope;
    std::vector<RttyAdditionalDecoderSnapshot> additional;
    double sampleRate = 0;
    std::uint64_t droppedSamples = 0;
    std::uint64_t discontinuities = 0;
};

class RttyAudioReceiver final {
public:
    explicit RttyAudioReceiver(std::unique_ptr<RttyAudioInput> input = makeRttyAudioInput());
    ~RttyAudioReceiver();
    RttyAudioReceiver(const RttyAudioReceiver &) = delete;
    RttyAudioReceiver &operator=(const RttyAudioReceiver &) = delete;

    // start(), stop() and destruction belong to one controller thread.
    // requestStop() does not wait; stop() and destruction wait for input cleanup.
    bool start(const RttyAudioReceiverConfig &config, std::string &error);
    void requestStop();
    void stop();
    // Returns and clears accumulated text and the latest scope, but retains status.
    RttyAudioReceiverSnapshot takeSnapshot();

private:
    void run(RttyAudioReceiverConfig config);
    void fail(const std::string &error,
              RttyAudioReceiverFailure kind = RttyAudioReceiverFailure::Other);

    std::unique_ptr<RttyAudioInput> m_input;
    std::thread m_thread;
    std::atomic<bool> m_stopRequested{false};
    std::mutex m_mutex;
    RttyAudioReceiverSnapshot m_snapshot;
};

} // namespace logger
