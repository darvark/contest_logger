// SPDX-License-Identifier: GPL-3.0-only
#include "logger/rtty/rtty_audio_output.h"

#include <cmath>

#ifdef LOGGER_WITH_PORTAUDIO
#include "rtty_portaudio_shared.h"
#include <portaudio.h>

#include <algorithm>
#include <mutex>
#include <vector>
#endif

namespace logger {

bool validateRttyAudioOutputConfig(const RttyAudioOutputConfig &config, std::string &error)
{
    error.clear();
    if (config.deviceIndex < -1 || config.channel < 0 || config.channel >= 32
        || !std::isfinite(config.sampleRate) || config.sampleRate < 4000
        || config.sampleRate > 192000
        || (config.deviceIndex >= 0 && (config.deviceName.empty() || config.hostApi.empty()))) {
        error = "Invalid audio output configuration";
        return false;
    }
    return true;
}

#ifdef LOGGER_WITH_PORTAUDIO
namespace {

std::string paError(const char *operation, PaError error)
{
    return std::string(operation) + ": " + Pa_GetErrorText(error);
}

class PortAudioOutput final : public RttyAudioOutput {
public:
    ~PortAudioOutput() override { close(); }

    bool open(const RttyAudioOutputConfig &config, double &latencySeconds,
              std::string &error) override
    {
        std::lock_guard lock(portAudioMutex());
        error.clear();
        latencySeconds = 0;
        if (m_initialized) {
            error = "Audio output is already open";
            return false;
        }
        if (!validateRttyAudioOutputConfig(config, error)) return false;
        const PaError initialized = Pa_Initialize();
        if (initialized != paNoError) {
            error = paError("PortAudio initialization failed", initialized);
            return false;
        }
        m_initialized = true;
        const auto fail = [&](const std::string &message) {
            error = message;
            const auto cleanup = closeLocked();
            if (!cleanup.empty()) error += "; " + cleanup;
            return false;
        };
        const int count = Pa_GetDeviceCount();
        if (count < 0) return fail(paError("Cannot enumerate audio devices", count));
        const int index = config.deviceIndex < 0 ? Pa_GetDefaultOutputDevice() : config.deviceIndex;
        if (index < 0 || index >= count) return fail("Audio output device is unavailable");
        const PaDeviceInfo *device = Pa_GetDeviceInfo(index);
        if (!device || device->maxOutputChannels <= 0) return fail("Audio device has no output channels");
        const PaHostApiInfo *host = Pa_GetHostApiInfo(device->hostApi);
        if (!host) return fail("Audio device host API is unavailable");
        if (config.deviceIndex >= 0
            && (config.deviceName != device->name || config.hostApi != host->name))
            return fail("Audio device list changed; select the output again");
        if (config.deviceIndex >= 0) {
            int matches = 0;
            for (int i = 0; i < count; ++i) {
                const PaDeviceInfo *candidate = Pa_GetDeviceInfo(i);
                if (!candidate || candidate->maxOutputChannels <= 0) continue;
                const PaHostApiInfo *candidateHost = Pa_GetHostApiInfo(candidate->hostApi);
                if (!candidateHost) return fail("Audio device host API is unavailable");
                if (config.deviceName == candidate->name && config.hostApi == candidateHost->name)
                    ++matches;
            }
            if (matches != 1)
                return fail("Audio output is ambiguous; identical device names share a host API");
        }
        if (config.channel >= device->maxOutputChannels)
            return fail("Audio output channel is unavailable");
        m_channel = config.channel;
        m_channels = std::max(config.channel + 1, std::min(2, device->maxOutputChannels));
        PaStreamParameters output{};
        output.device = index;
        output.channelCount = m_channels;
        output.sampleFormat = paFloat32;
        output.suggestedLatency = device->defaultLowOutputLatency;
        PaError result = Pa_IsFormatSupported(nullptr, &output, config.sampleRate);
        if (result != paFormatIsSupported) return fail(paError("Unsupported audio output format", result));
        result = Pa_OpenStream(&m_stream, nullptr, &output, config.sampleRate,
                               paFramesPerBufferUnspecified, paNoFlag, nullptr, nullptr);
        if (result != paNoError) return fail(paError("Cannot open audio output", result));
        const PaStreamInfo *info = Pa_GetStreamInfo(m_stream);
        if (!info || !std::isfinite(info->outputLatency) || info->outputLatency < 0)
            return fail("Audio output latency is unavailable");
        latencySeconds = info->outputLatency;
        m_interleaved.resize(4096 * static_cast<std::size_t>(m_channels));
        return true;
    }

    bool start(std::string &error) override
    {
        std::lock_guard lock(portAudioMutex());
        error.clear();
        if (!m_stream || m_started) {
            error = "Audio output is not prepared or is already started";
            return false;
        }
        const PaError result = Pa_StartStream(m_stream);
        if (result != paNoError) {
            error = paError("Cannot start audio output", result);
            return false;
        }
        m_started = true;
        return true;
    }

    bool write(const float *samples, std::size_t count, std::string &error) override
    {
        error.clear();
        if (!m_started || !samples || count == 0 || count > 4096) {
            error = "Invalid audio output write";
            return false;
        }
        for (std::size_t i = 0; i < count; ++i) {
            if (!std::isfinite(samples[i]) || std::abs(samples[i]) > 1.0f) {
                error = "Invalid audio output sample";
                return false;
            }
        }
        std::fill_n(m_interleaved.begin(), count * static_cast<std::size_t>(m_channels), 0.0f);
        for (std::size_t i = 0; i < count; ++i)
            m_interleaved[i * static_cast<std::size_t>(m_channels) + m_channel] = samples[i];
        const PaError result = Pa_WriteStream(m_stream, m_interleaved.data(),
                                              static_cast<unsigned long>(count));
        if (result != paNoError) {
            error = paError("Audio output write failed", result);
            return false;
        }
        return true;
    }

    std::string drain() override
    {
        if (!m_started) return "Audio output is not started";
        const PaError result = Pa_StopStream(m_stream);
        if (result != paNoError) return paError("Cannot drain audio output", result);
        m_started = false;
        return {};
    }

    std::string abort() override
    {
        if (!m_started) return {};
        const PaError result = Pa_AbortStream(m_stream);
        if (result != paNoError && result != paStreamIsStopped)
            return paError("Cannot abort audio output", result);
        m_started = false;
        return {};
    }

    std::string close() override
    {
        std::lock_guard lock(portAudioMutex());
        return closeLocked();
    }

private:
    std::string closeLocked()
    {
        std::string error = abort();
        if (m_stream) {
            const PaError result = Pa_CloseStream(m_stream);
            if (result != paNoError) {
                if (!error.empty()) error += "; ";
                error += paError("Cannot close audio output", result);
            }
            m_stream = nullptr;
            m_started = false;
        }
        if (m_initialized) {
            const PaError result = Pa_Terminate();
            if (result != paNoError) {
                if (!error.empty()) error += "; ";
                error += paError("Cannot terminate PortAudio", result);
            }
            m_initialized = false;
        }
        return error;
    }

    PaStream *m_stream = nullptr;
    bool m_initialized = false;
    bool m_started = false;
    int m_channel = 0;
    int m_channels = 0;
    std::vector<float> m_interleaved;
};

} // namespace

std::vector<RttyOutputDevice> rttyOutputDevices(std::string &error)
{
    std::lock_guard lock(portAudioMutex());
    error.clear();
    std::vector<RttyOutputDevice> devices;
    const PaError initialized = Pa_Initialize();
    if (initialized != paNoError) {
        error = paError("PortAudio initialization failed", initialized);
        return devices;
    }
    const int count = Pa_GetDeviceCount();
    if (count < 0) {
        error = paError("Cannot enumerate audio devices", count);
    } else {
        const int defaultDevice = Pa_GetDefaultOutputDevice();
        for (int i = 0; i < count; ++i) {
            const PaDeviceInfo *device = Pa_GetDeviceInfo(i);
            if (!device || device->maxOutputChannels <= 0) continue;
            const PaHostApiInfo *host = Pa_GetHostApiInfo(device->hostApi);
            if (!host) {
                error = "Audio device host API is unavailable";
                devices.clear();
                break;
            }
            devices.push_back({i, device->name, host->name, device->maxOutputChannels,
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

std::unique_ptr<RttyAudioOutput> makeRttyAudioOutput()
{
    return std::make_unique<PortAudioOutput>();
}

#else
namespace {
class UnavailableAudioOutput final : public RttyAudioOutput {
public:
    bool open(const RttyAudioOutputConfig &, double &, std::string &error) override
    {
        error = "Native RTTY audio output was built without PortAudio";
        return false;
    }
    bool start(std::string &error) override { error = "Native RTTY audio output is unavailable"; return false; }
    bool write(const float *, std::size_t, std::string &error) override
    {
        error = "Native RTTY audio output is unavailable";
        return false;
    }
    std::string drain() override { return "Native RTTY audio output is unavailable"; }
    std::string abort() override { return {}; }
    std::string close() override { return {}; }
};
} // namespace

std::vector<RttyOutputDevice> rttyOutputDevices(std::string &error)
{
    error = "Native RTTY audio output was built without PortAudio";
    return {};
}

std::unique_ptr<RttyAudioOutput> makeRttyAudioOutput()
{
    return std::make_unique<UnavailableAudioOutput>();
}
#endif

} // namespace logger
