// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace logger {

struct RttyInputDevice {
    int index = -1;
    std::string name;
    std::string hostApi;
    int inputChannels = 0;
    double defaultSampleRate = 0;
    bool isDefault = false;
};

struct RttyAudioInputConfig {
    // -1 explicitly selects the system default. Other indices must include
    // the name and host API from the same device enumeration.
    int deviceIndex = -1;
    std::string deviceName;
    std::string hostApi;
    // -1 mixes the first two channels, or uses mono when only one is available.
    int channel = -1;
    // Zero selects the device's default sample rate.
    double sampleRate = 0;
};

struct RttyAudioReadResult {
    std::size_t samples = 0;
    std::uint64_t droppedSamples = 0;
    std::uint64_t discontinuities = 0;
    std::string error;
};

class RttyAudioInput {
public:
    virtual ~RttyAudioInput() = default;
    virtual bool open(const RttyAudioInputConfig &config, double &sampleRate,
                      std::string &error) = 0;
    // True only when the last failed open left no resources needing cleanup
    // and a later attempt with the same configuration may succeed.
    virtual bool openFailureMayBeRetried() const { return false; }
    virtual RttyAudioReadResult read(float *samples, std::size_t capacity) = 0;
    virtual std::string close() = 0;
};

// Indices are valid only for the current device enumeration, not persistent IDs.
std::vector<RttyInputDevice> rttyInputDevices(std::string &error);
std::unique_ptr<RttyAudioInput> makeRttyAudioInput();

} // namespace logger
