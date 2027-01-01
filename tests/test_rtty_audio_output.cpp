// SPDX-License-Identifier: GPL-3.0-only
#include "logger/rtty/rtty_audio_output.h"
#include "logger/rtty/rtty_audio_input.h"

#include <QtTest>

#include <limits>
#include <vector>

#ifdef LOGGER_TEST_PORTAUDIO
#include <portaudio.h>

namespace {
struct FakePortAudio {
    PaDeviceInfo device{2, "Audio", 0, 2, 2, 0.02, 0.02, 0.1, 0.1, 12000};
    PaHostApiInfo host{1, paALSA, "Host", 1, paNoDevice, 0};
    PaStreamInfo streamInfo{1, 0, 0.025, 12000};
    int initializeCount = 0;
    int terminateCount = 0;
    int starts = 0;
    int stops = 0;
    int aborts = 0;
    int closes = 0;
    int channels = 0;
    int deviceCount = 1;
    PaError writeResult = paNoError;
    PaError stopResult = paNoError;
    PaError openResult = paNoError;
    PaError startResult = paNoError;
    PaError closeResult = paNoError;
    PaError terminateResult = paNoError;
    std::vector<float> written;
};
FakePortAudio fake;
int streamObject;
}

extern "C" {
const char *Pa_GetErrorText(PaError) { return "fake error"; }
PaError Pa_Initialize() { ++fake.initializeCount; return paNoError; }
PaError Pa_Terminate() { ++fake.terminateCount; return fake.terminateResult; }
PaDeviceIndex Pa_GetDeviceCount() { return fake.deviceCount; }
PaDeviceIndex Pa_GetDefaultInputDevice() { return 0; }
PaDeviceIndex Pa_GetDefaultOutputDevice() { return 0; }
const PaDeviceInfo *Pa_GetDeviceInfo(PaDeviceIndex index)
{
    return index >= 0 && index < fake.deviceCount ? &fake.device : nullptr;
}
const PaHostApiInfo *Pa_GetHostApiInfo(PaHostApiIndex) { return &fake.host; }
PaError Pa_IsFormatSupported(const PaStreamParameters *, const PaStreamParameters *, double)
{
    return paFormatIsSupported;
}
PaError Pa_OpenStream(PaStream **stream, const PaStreamParameters *input,
                      const PaStreamParameters *output, double, unsigned long,
                      PaStreamFlags, PaStreamCallback *, void *)
{
    if (fake.openResult != paNoError) return fake.openResult;
    fake.channels = (output ? output : input)->channelCount;
    *stream = &streamObject;
    return paNoError;
}
const PaStreamInfo *Pa_GetStreamInfo(PaStream *) { return &fake.streamInfo; }
PaError Pa_StartStream(PaStream *) { ++fake.starts; return fake.startResult; }
PaError Pa_IsStreamActive(PaStream *) { return 1; }
PaError Pa_StopStream(PaStream *) { ++fake.stops; return fake.stopResult; }
PaError Pa_AbortStream(PaStream *) { ++fake.aborts; return paNoError; }
PaError Pa_CloseStream(PaStream *) { ++fake.closes; return fake.closeResult; }
PaError Pa_WriteStream(PaStream *, const void *buffer, unsigned long frames)
{
    const auto *samples = static_cast<const float *>(buffer);
    fake.written.assign(samples, samples + frames * static_cast<unsigned long>(fake.channels));
    return fake.writeResult;
}
}
#endif

class RttyAudioOutputTest final : public QObject {
    Q_OBJECT
private slots:
#ifdef LOGGER_TEST_PORTAUDIO
    void preparesAndRoutesSelectedChannel();
    void rejectsInvalidAndAmbiguousDevices();
    void reportsWriteAndDrainFailures();
    void classifiesInputOpenFailuresForRetry();
#else
    void reportsUnavailableBackend();
#endif
};

#ifdef LOGGER_TEST_PORTAUDIO
void RttyAudioOutputTest::preparesAndRoutesSelectedChannel()
{
    fake = {};
    auto output = logger::makeRttyAudioOutput();
    logger::RttyAudioOutputConfig config;
    config.deviceIndex = 0;
    config.deviceName = "Audio";
    config.hostApi = "Host";
    config.channel = 1;
    std::string error;
    double latency = 0;
    QVERIFY(output->open(config, latency, error));
    QVERIFY(error.empty());
    QCOMPARE(latency, 0.025);
    QCOMPARE(fake.starts, 0);
    const float samples[] = {0.25f, -0.5f};
    QVERIFY(!output->write(samples, 2, error));
    QVERIFY(output->start(error));
    QVERIFY(output->write(samples, 2, error));
    QVERIFY(fake.written == std::vector<float>({0, 0.25f, 0, -0.5f}));
    QVERIFY(output->drain().empty());
    QCOMPARE(fake.stops, 1);
    QVERIFY(output->close().empty());
    QCOMPARE(fake.aborts, 0);
    QCOMPARE(fake.closes, 1);
    QCOMPARE(fake.initializeCount, fake.terminateCount);
}

void RttyAudioOutputTest::rejectsInvalidAndAmbiguousDevices()
{
    fake = {};
    auto output = logger::makeRttyAudioOutput();
    logger::RttyAudioOutputConfig config;
    std::string error;
    double latency = 0;
    config.sampleRate = std::numeric_limits<double>::quiet_NaN();
    QVERIFY(!output->open(config, latency, error));
    QVERIFY(!error.empty());
    QCOMPARE(fake.initializeCount, 0);
    config.sampleRate = 12000;
    config.deviceIndex = 0;
    config.deviceName = "wrong";
    config.hostApi = "Host";
    QVERIFY(!output->open(config, latency, error));
    QVERIFY(!error.empty());
    config.deviceName = "Audio";
    fake.deviceCount = 2;
    QVERIFY(!output->open(config, latency, error));
    QVERIFY(error.find("ambiguous") != std::string::npos);
    QCOMPARE(fake.initializeCount, fake.terminateCount);
}

void RttyAudioOutputTest::reportsWriteAndDrainFailures()
{
    fake = {};
    auto output = logger::makeRttyAudioOutput();
    logger::RttyAudioOutputConfig config;
    std::string error;
    double latency = 0;
    QVERIFY(output->open(config, latency, error));
    QVERIFY(output->start(error));
    const float invalid[] = {std::numeric_limits<float>::quiet_NaN()};
    QVERIFY(!output->write(invalid, 1, error));
    QVERIFY(fake.written.empty());
    const float sample = 0.2f;
    fake.writeResult = paOutputUnderflowed;
    QVERIFY(!output->write(&sample, 1, error));
    QVERIFY(!error.empty());
    fake.stopResult = paUnanticipatedHostError;
    QVERIFY(!output->drain().empty());
    QVERIFY(output->close().empty());
    QCOMPARE(fake.aborts, 1);
    QCOMPARE(fake.initializeCount, fake.terminateCount);
}

void RttyAudioOutputTest::classifiesInputOpenFailuresForRetry()
{
    fake = {};
    auto input = logger::makeRttyAudioInput();
    logger::RttyAudioInputConfig config;
    config.deviceIndex = 0;
    config.deviceName = "Audio";
    config.hostApi = "Host";
    std::string error;
    double rate = 0;

    fake.deviceCount = 0;
    QVERIFY(!input->open(config, rate, error));
    QVERIFY(input->openFailureMayBeRetried());
    fake.terminateResult = paUnanticipatedHostError;
    QVERIFY(!input->open(config, rate, error));
    QVERIFY(!input->openFailureMayBeRetried());
    QVERIFY(error.find("terminate") != std::string::npos);

    fake.terminateResult = paNoError;
    fake.deviceCount = 1;
    config.deviceName = "Other";
    QVERIFY(!input->open(config, rate, error));
    QVERIFY(!input->openFailureMayBeRetried());
    config.deviceName = "Audio";
    fake.openResult = paUnanticipatedHostError;
    QVERIFY(!input->open(config, rate, error));
    QVERIFY(input->openFailureMayBeRetried());

    fake.openResult = paNoError;
    fake.startResult = paUnanticipatedHostError;
    fake.closeResult = paUnanticipatedHostError;
    QVERIFY(!input->open(config, rate, error));
    QVERIFY(!input->openFailureMayBeRetried());
    QVERIFY(error.find("close") != std::string::npos);
    fake.startResult = paNoError;
    fake.closeResult = paNoError;
    QVERIFY(input->open(config, rate, error));
    QVERIFY(!input->openFailureMayBeRetried());
    QVERIFY(input->close().empty());
}
#else
void RttyAudioOutputTest::reportsUnavailableBackend()
{
    auto output = logger::makeRttyAudioOutput();
    std::string error;
    double latency = 0;
    QVERIFY(!output->open({}, latency, error));
    QVERIFY(!error.empty());
    QVERIFY(logger::rttyOutputDevices(error).empty());
    QVERIFY(!error.empty());
}
#endif

QTEST_APPLESS_MAIN(RttyAudioOutputTest)
#include "test_rtty_audio_output.moc"
