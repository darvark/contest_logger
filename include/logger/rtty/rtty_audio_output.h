// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace logger {

struct RttyOutputDevice {
    int index = -1;
    std::string name;
    std::string hostApi;
    int outputChannels = 0;
    double defaultSampleRate = 0;
    bool isDefault = false;
};

struct RttyAudioOutputConfig {
    // Explicit indices must be accompanied by the name and host API.
    int deviceIndex = -1;
    std::string deviceName;
    std::string hostApi;
    int channel = 0;
    double sampleRate = 12000;
};

bool validateRttyAudioOutputConfig(const RttyAudioOutputConfig &config, std::string &error);

class RttyAudioOutput {
public:
    virtual ~RttyAudioOutput() = default;
    // All operations belong to one worker thread and may block in the driver.
    // open() prepares the stream but does not start audio; failure cleans up.
    virtual bool open(const RttyAudioOutputConfig &config, double &latencySeconds,
                      std::string &error) = 0;
    virtual bool start(std::string &error) = 0;
    // Writes at most 4096 mono frames to the configured output channel.
    virtual bool write(const float *samples, std::size_t count, std::string &error) = 0;
    // drain() is not hardware confirmation that the last sample was emitted.
    virtual std::string drain() = 0;
    virtual std::string abort() = 0;
    virtual std::string close() = 0;
};

// Indices are valid only for the current device enumeration, not persistent IDs.
std::vector<RttyOutputDevice> rttyOutputDevices(std::string &error);
std::unique_ptr<RttyAudioOutput> makeRttyAudioOutput();

} // namespace logger
