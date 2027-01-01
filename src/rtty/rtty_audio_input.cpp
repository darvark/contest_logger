// SPDX-License-Identifier: GPL-3.0-only
#include "logger/rtty/rtty_audio_input.h"

#ifdef LOGGER_WITH_PORTAUDIO
#include "rtty_audio_buffer.h"
#include "rtty_portaudio_shared.h"
#include <portaudio.h>

#include <algorithm>
#include <cmath>
#include <mutex>
#endif

namespace logger {

#ifdef LOGGER_WITH_PORTAUDIO
namespace {

std::string paError(const char *operation, PaError error)
{
    return std::string(operation) + ": " + Pa_GetErrorText(error);
}

class PortAudioInput final : public RttyAudioInput {
public:
    ~PortAudioInput() override { close(); }

    bool open(const RttyAudioInputConfig &config, double &sampleRate,
              std::string &error) override
    {
        std::lock_guard lock(portAudioMutex());
        error.clear();
        m_retryableOpenFailure = false;
        if (m_initialized) {
            error = "Audio input is already open";
            return false;
        }
        if (config.channel < -1 || config.deviceIndex < -1
            || !std::isfinite(config.sampleRate) || config.sampleRate < 0
            || (config.deviceIndex >= 0 && (config.deviceName.empty() || config.hostApi.empty()))) {
            error = "Invalid audio input configuration";
            return false;
        }
        PaError result = Pa_Initialize();
        if (result != paNoError) {
            error = paError("PortAudio initialization failed", result);
            return false;
        }
        m_initialized = true;
        const auto fail = [&](const std::string &message, bool retryable = false) {
            error = message;
            const std::string cleanup = closeLocked();
            m_retryableOpenFailure = retryable && cleanup.empty();
            if (!cleanup.empty()) error += "; " + cleanup;
            return false;
        };
        const int index = config.deviceIndex < 0 ? Pa_GetDefaultInputDevice() : config.deviceIndex;
        const int count = Pa_GetDeviceCount();
        if (count < 0) return fail(paError("Cannot enumerate audio devices", count));
        if (index < 0 || index >= count) return fail("Audio input device is unavailable", true);
        const PaDeviceInfo *device = Pa_GetDeviceInfo(index);
        if (!device || device->maxInputChannels <= 0) return fail("Audio device has no input channels");
        const PaHostApiInfo *host = Pa_GetHostApiInfo(device->hostApi);
        if (!host) return fail("Audio device host API is unavailable");
        if (config.deviceIndex >= 0
            && (config.deviceName != device->name || config.hostApi != host->name)) {
            return fail("Audio device list changed; select the input again");
        }
        if (config.deviceIndex >= 0) {
            int matches = 0;
            for (int i = 0; i < count; ++i) {
                const PaDeviceInfo *candidate = Pa_GetDeviceInfo(i);
                if (!candidate || candidate->maxInputChannels <= 0) continue;
                const PaHostApiInfo *candidateHost = Pa_GetHostApiInfo(candidate->hostApi);
                if (!candidateHost) return fail("Audio device host API is unavailable");
                if (config.deviceName == candidate->name && config.hostApi == candidateHost->name)
                    ++matches;
            }
            if (matches != 1)
                return fail("Audio input is ambiguous; identical device names share a host API");
        }
        if (config.channel >= device->maxInputChannels) return fail("Audio input channel is unavailable");
        m_channels = config.channel < 0 ? std::min(2, device->maxInputChannels)
                                        : config.channel + 1;
        m_channel = config.channel;
        sampleRate = config.sampleRate == 0 ? device->defaultSampleRate : config.sampleRate;
        PaStreamParameters input{};
        input.device = index;
        input.channelCount = m_channels;
        input.sampleFormat = paFloat32;
        input.suggestedLatency = device->defaultLowInputLatency;
        result = Pa_IsFormatSupported(&input, nullptr, sampleRate);
        if (result != paFormatIsSupported) return fail(paError("Unsupported audio input format", result));
        m_buffer.clear();
        result = Pa_OpenStream(&m_stream, &input, nullptr, sampleRate, paFramesPerBufferUnspecified,
                               paNoFlag, &PortAudioInput::callback, this);
        if (result != paNoError) return fail(paError("Cannot open audio input", result), true);
        result = Pa_StartStream(m_stream);
        if (result != paNoError) return fail(paError("Cannot start audio input", result), true);
        return true;
    }

    bool openFailureMayBeRetried() const override { return m_retryableOpenFailure; }

    RttyAudioReadResult read(float *samples, std::size_t capacity) override
    {
        RttyAudioReadResult result = m_buffer.read(samples, capacity);
        std::lock_guard lock(portAudioMutex());
        const PaError active = Pa_IsStreamActive(m_stream);
        if (active < 0) result.error = paError("Audio input failed", active);
        else if (active == 0) result.error = "Audio input stopped unexpectedly";
        return result;
    }

    std::string close() override
    {
        std::lock_guard lock(portAudioMutex());
        return closeLocked();
    }

private:
    std::string closeLocked()
    {
        std::string error;
        if (m_stream) {
            const PaError stopped = Pa_AbortStream(m_stream);
            if (stopped != paNoError && stopped != paStreamIsStopped)
                error = paError("Cannot stop audio input", stopped);
            const PaError closed = Pa_CloseStream(m_stream);
            if (closed != paNoError) {
                if (!error.empty()) error += "; ";
                error += paError("Cannot close audio input", closed);
            }
            m_stream = nullptr;
        }
        if (m_initialized) {
            const PaError terminated = Pa_Terminate();
            if (terminated != paNoError) {
                if (!error.empty()) error += "; ";
                error += paError("Cannot terminate PortAudio", terminated);
            }
            m_initialized = false;
        }
        return error;
    }

    static int callback(const void *input, void *, unsigned long frames,
                        const PaStreamCallbackTimeInfo *, PaStreamCallbackFlags flags, void *user)
    {
        auto &self = *static_cast<PortAudioInput *>(user);
        if (flags & paInputOverflow) self.m_buffer.discontinuity();
        if (!input) {
            self.m_buffer.discard(frames);
            self.m_buffer.discontinuity();
            return paContinue;
        }
        const auto *data = static_cast<const float *>(input);
        float mono[512];
        for (unsigned long offset = 0; offset < frames;) {
            const auto n = std::min<unsigned long>(512, frames - offset);
            for (unsigned long i = 0; i < n; ++i) {
                const float *frame = data + (offset + i) * self.m_channels;
                mono[i] = self.m_channel >= 0 ? frame[self.m_channel]
                    : self.m_channels == 1 ? frame[0] : (frame[0] + frame[1]) * 0.5f;
            }
            const std::size_t written = self.m_buffer.push(mono, n);
            if (written != n) {
                self.m_buffer.discard(frames - offset - n);
                return paContinue;
            }
            offset += n;
        }
        return paContinue;
    }

    PaStream *m_stream = nullptr;
    bool m_initialized = false;
    bool m_retryableOpenFailure = false;
    int m_channels = 0;
    int m_channel = -1;
    RttyAudioBuffer m_buffer{1 << 17};
};

} // namespace

std::vector<RttyInputDevice> rttyInputDevices(std::string &error)
{
    std::lock_guard lock(portAudioMutex());
    error.clear();
    std::vector<RttyInputDevice> devices;
    const PaError initialized = Pa_Initialize();
    if (initialized != paNoError) {
        error = paError("PortAudio initialization failed", initialized);
        return devices;
    }
    const int count = Pa_GetDeviceCount();
    if (count < 0) {
        error = paError("Cannot enumerate audio devices", count);
    } else {
        const int defaultDevice = Pa_GetDefaultInputDevice();
        for (int i = 0; i < count; ++i) {
            const PaDeviceInfo *device = Pa_GetDeviceInfo(i);
            if (!device || device->maxInputChannels <= 0) continue;
            const PaHostApiInfo *host = Pa_GetHostApiInfo(device->hostApi);
            if (!host) {
                error = "Audio device host API is unavailable";
                devices.clear();
                break;
            }
            devices.push_back({i, device->name, host->name, device->maxInputChannels,
                               device->defaultSampleRate, i == defaultDevice});
        }
    }
    const PaError terminated = Pa_Terminate();
    if (terminated != paNoError) {
        if (!error.empty()) error += "; ";
        error += paError("Cannot terminate PortAudio", terminated);
        devices.clear();
    }
    return devices;
}

std::unique_ptr<RttyAudioInput> makeRttyAudioInput()
{
    return std::make_unique<PortAudioInput>();
}

#else
namespace {
class UnavailableAudioInput final : public RttyAudioInput {
public:
    bool open(const RttyAudioInputConfig &, double &, std::string &error) override
    {
        error = "Native RTTY audio input was built without PortAudio";
        return false;
    }
    RttyAudioReadResult read(float *, std::size_t) override
    {
        return {0, 0, 0, "Native RTTY audio input is unavailable"};
    }
    std::string close() override { return {}; }
};
} // namespace

std::vector<RttyInputDevice> rttyInputDevices(std::string &error)
{
    error = "Native RTTY audio input was built without PortAudio";
    return {};
}

std::unique_ptr<RttyAudioInput> makeRttyAudioInput()
{
    return std::make_unique<UnavailableAudioInput>();
}
#endif

} // namespace logger
