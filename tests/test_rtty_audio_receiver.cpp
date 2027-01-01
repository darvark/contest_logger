// SPDX-License-Identifier: GPL-3.0-only
#include "logger/rtty/rtty_audio_receiver.h"
#include "rtty_audio_buffer.h"

#include "core/baudot.h"
#include "core/modem/rtty_modulator.h"

#include <QtTest>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>
#include <mutex>
#include <limits>
#include <vector>

namespace {

struct FakeAudioState {
    std::vector<float> samples;
    std::size_t position = 0;
    std::atomic<bool> failOpen{false};
    std::atomic<bool> failRead{false};
    std::atomic<bool> reportGap{false};
    std::atomic<bool> failClose{false};
    std::atomic<int> closes{0};
    std::mutex mutex;
    logger::RttyAudioInputConfig openedConfig;
};

class FakeAudioInput final : public logger::RttyAudioInput {
public:
    explicit FakeAudioInput(std::shared_ptr<FakeAudioState> state) : m_state(std::move(state)) {}

    bool open(const logger::RttyAudioInputConfig &config, double &sampleRate,
              std::string &error) override
    {
        if (m_state->failOpen) {
            error = "fake open failed";
            return false;
        }
        std::lock_guard lock(m_state->mutex);
        m_state->openedConfig = config;
        m_state->position = 0;
        sampleRate = 12000.0;
        return true;
    }

    bool openFailureMayBeRetried() const override { return true; }

    logger::RttyAudioReadResult read(float *samples, std::size_t capacity) override
    {
        if (m_state->failRead) return {0, 0, 0, "fake device disconnected"};
        if (m_state->reportGap.exchange(false)) return {0, 19, 1, {}};
        std::lock_guard lock(m_state->mutex);
        const auto count = std::min({capacity, std::size_t{377},
                                     m_state->samples.size() - m_state->position});
        if (count) std::copy_n(m_state->samples.data() + m_state->position, count, samples);
        m_state->position += count;
        return {count, 0, 0, {}};
    }

    std::string close() override
    {
        ++m_state->closes;
        return m_state->failClose ? "fake close failed" : "";
    }

private:
    std::shared_ptr<FakeAudioState> m_state;
};

std::vector<float> audioFor(const std::string &text, double baud = 45.45)
{
    gtty::RttyParams params;
    params.baud = baud;
    gtty::RttyModulator modulator(12000.0, params);
    modulator.setIdleMode(gtty::RttyModulator::Idle::Silence);
    gtty::BaudotEncoder encoder;
    for (int i = 0; i < 3; ++i) modulator.queueCode(gtty::baudot::LTRS);
    for (const auto code : encoder.encode(text)) modulator.queueCode(code);
    modulator.queueCode(gtty::baudot::LTRS);
    std::vector<float> result(3600, 0.0f);
    std::vector<float> block(512);
    while (modulator.pending() > 0 || modulator.busy()) {
        modulator.generate(block.data(), block.size());
        result.insert(result.end(), block.begin(), block.end());
    }
    return result;
}

} // namespace

class RttyAudioReceiverTest final : public QObject {
    Q_OBJECT
private slots:
    void decodesInputAndRestarts();
    void decodesIndependentEngines();
    void decodesIndependentParameters();
    void rejectsDuplicateDecoderProfiles();
    void reportsOpenAndDeviceFailures();
    void reportsDiscontinuities();
    void rejectsInvalidDecoderConfig();
    void rejectsNonFiniteSamples();
    void reportsMissingAudio();
    void reportsCloseFailure();
    void dropsQueuedAudioAtDiscontinuities();
    void rejectsInvalidInputConfig();
    void reportsUnavailableBackend();
};

void RttyAudioReceiverTest::decodesIndependentEngines()
{
    auto state = std::make_shared<FakeAudioState>();
    state->samples = audioFor("CQ SP6MI 599 123");
    state->samples.insert(state->samples.end(), 12000, 0.0f);
    logger::RttyAudioReceiver receiver(std::make_unique<FakeAudioInput>(state));
    logger::RttyAudioReceiverConfig config;
    config.additionalEngines = {logger::RttyDecoderEngine::MatchedNormal,
                                logger::RttyDecoderEngine::Correlator,
                                logger::RttyDecoderEngine::Ml};
    if (logger::rttyDecoderEngineAvailable(logger::RttyDecoderEngine::Codec2))
        config.additionalEngines.push_back(logger::RttyDecoderEngine::Codec2);
    std::string error;
    QVERIFY(receiver.start(config, error));
    std::string primary;
    std::vector<std::string> decoded(config.additionalEngines.size());
    const auto complete = [&] {
        const auto snapshot = receiver.takeSnapshot();
        primary += snapshot.text;
        if (snapshot.state == logger::RttyAudioReceiverState::Error) return true;
        for (std::size_t i = 0; i < snapshot.additional.size(); ++i) {
            if (snapshot.additional[i].engine != config.additionalEngines[i]) return true;
            decoded[i] += snapshot.additional[i].text;
        }
        return primary.find("CQ SP6MI 599 123") != std::string::npos
            && std::all_of(decoded.begin(), decoded.end(), [](const auto &text) {
                return text.find("CQ SP6MI 599 123") != std::string::npos;
            });
    };
    QTRY_VERIFY_WITH_TIMEOUT(complete(), 12000);
    QCOMPARE(receiver.takeSnapshot().state, logger::RttyAudioReceiverState::Running);
    QVERIFY(primary.find("CQ SP6MI 599 123") != std::string::npos);
    for (const auto &text : decoded)
        QVERIFY2(text.find("CQ SP6MI 599 123") != std::string::npos, text.c_str());
    receiver.stop();

    config.additionalEngines = {config.decoder.engine};
    QVERIFY(receiver.start(config, error));
    QTRY_COMPARE_WITH_TIMEOUT(receiver.takeSnapshot().state,
                              logger::RttyAudioReceiverState::Error, 3000);
    QVERIFY(receiver.takeSnapshot().error.find("unique") != std::string::npos);
}

void RttyAudioReceiverTest::decodesIndependentParameters()
{
    auto state = std::make_shared<FakeAudioState>();
    state->samples = audioFor("CQ SLOW", 45.45);
    state->samples.insert(state->samples.end(), 6000, 0.0f);
    const auto fast = audioFor("CQ FAST", 75);
    state->samples.insert(state->samples.end(), fast.begin(), fast.end());
    state->samples.insert(state->samples.end(), 12000, 0.0f);
    logger::RttyAudioReceiver receiver(std::make_unique<FakeAudioInput>(state));
    logger::RttyAudioReceiverConfig config;
    config.additionalEngines = {logger::RttyDecoderEngine::MatchedNormal};
    logger::RttyDecoderConfig profile;
    profile.engine = logger::RttyDecoderEngine::MatchedNormal;
    profile.baud = 75;
    profile.sampleRate = 48000; // The actual input rate must take precedence.
    config.additionalDecoderConfigs.push_back(profile);
    std::string error;
    QVERIFY(receiver.start(config, error));
    std::string primary;
    std::string additional;
    const auto collect = [&] {
        const auto snapshot = receiver.takeSnapshot();
        primary += snapshot.text;
        if (!snapshot.additional.empty()) additional += snapshot.additional[0].text;
        return snapshot.state == logger::RttyAudioReceiverState::Error
            || (primary.find("CQ SLOW") != std::string::npos
                && additional.find("CQ FAST") != std::string::npos);
    };
    QTRY_VERIFY_WITH_TIMEOUT(collect(), 12000);
    QCOMPARE(receiver.takeSnapshot().state, logger::RttyAudioReceiverState::Running);
    QVERIFY2(primary.find("CQ SLOW") != std::string::npos, primary.c_str());
    QVERIFY2(additional.find("CQ FAST") != std::string::npos, additional.c_str());
    receiver.stop();
}

void RttyAudioReceiverTest::rejectsDuplicateDecoderProfiles()
{
    auto state = std::make_shared<FakeAudioState>();
    logger::RttyAudioReceiver receiver(std::make_unique<FakeAudioInput>(state));
    logger::RttyAudioReceiverConfig config;
    logger::RttyDecoderConfig profile;
    profile.engine = logger::RttyDecoderEngine::Correlator;
    config.additionalDecoderConfigs = {profile, profile};
    std::string error;
    QVERIFY(receiver.start(config, error));
    QTRY_COMPARE_WITH_TIMEOUT(receiver.takeSnapshot().state,
                              logger::RttyAudioReceiverState::Error, 3000);
    QVERIFY(receiver.takeSnapshot().error.find("unique") != std::string::npos);
}

void RttyAudioReceiverTest::decodesInputAndRestarts()
{
    auto state = std::make_shared<FakeAudioState>();
    state->samples = audioFor("CQ SP6MI 599 123");
    logger::RttyAudioReceiver receiver(std::make_unique<FakeAudioInput>(state));
    logger::RttyAudioReceiverConfig config;
    config.input.channel = 1;
    std::string error;
    for (int pass = 0; pass < 2; ++pass) {
        QVERIFY(receiver.start(config, error));
        QVERIFY(!receiver.start(config, error));
        std::string received;
        bool scope = false;
        const auto collect = [&] {
            const auto snapshot = receiver.takeSnapshot();
            received += snapshot.text;
            scope |= std::any_of(snapshot.scope.begin(), snapshot.scope.end(),
                                 [](const logger::RttyScopePoint &point) {
                                     return std::abs(point.x) > 0.01f
                                         || std::abs(point.y) > 0.01f;
                                 });
            return received.find("CQ SP6MI 599 123") != std::string::npos;
        };
        QTRY_VERIFY_WITH_TIMEOUT(collect(), 3000);
        QVERIFY(scope);
        const auto snapshot = receiver.takeSnapshot();
        QCOMPARE(snapshot.state, logger::RttyAudioReceiverState::Running);
        QCOMPARE(snapshot.sampleRate, 12000.0);
        receiver.requestStop();
        receiver.stop();
        QCOMPARE(receiver.takeSnapshot().state, logger::RttyAudioReceiverState::Stopped);
        QCOMPARE(state->closes.load(), pass + 1);
    }
    std::lock_guard lock(state->mutex);
    QCOMPARE(state->openedConfig.channel, 1);
}

void RttyAudioReceiverTest::reportsOpenAndDeviceFailures()
{
    auto state = std::make_shared<FakeAudioState>();
    state->failOpen = true;
    logger::RttyAudioReceiver receiver(std::make_unique<FakeAudioInput>(state));
    std::string error;
    QVERIFY(receiver.start({}, error));
    QTRY_COMPARE(receiver.takeSnapshot().state, logger::RttyAudioReceiverState::Error);
    QCOMPARE(receiver.takeSnapshot().error, std::string("fake open failed"));
    QCOMPARE(receiver.takeSnapshot().failure, logger::RttyAudioReceiverFailure::RetryableInput);
    receiver.stop();
    QCOMPARE(state->closes.load(), 0);

    state->failOpen = false;
    state->failRead = true;
    QVERIFY(receiver.start({}, error));
    QTRY_COMPARE(receiver.takeSnapshot().state, logger::RttyAudioReceiverState::Error);
    receiver.stop();
    QCOMPARE(receiver.takeSnapshot().error, std::string("fake device disconnected"));
    QCOMPARE(receiver.takeSnapshot().failure, logger::RttyAudioReceiverFailure::RetryableInput);
    QCOMPARE(state->closes.load(), 1);
}

void RttyAudioReceiverTest::reportsDiscontinuities()
{
    auto state = std::make_shared<FakeAudioState>();
    state->reportGap = true;
    logger::RttyAudioReceiver receiver(std::make_unique<FakeAudioInput>(state));
    std::string error;
    QVERIFY(receiver.start({}, error));
    QTRY_COMPARE(receiver.takeSnapshot().discontinuities, std::uint64_t{1});
    QCOMPARE(receiver.takeSnapshot().droppedSamples, std::uint64_t{19});
    receiver.stop();
}

void RttyAudioReceiverTest::rejectsInvalidDecoderConfig()
{
    auto state = std::make_shared<FakeAudioState>();
    logger::RttyAudioReceiver receiver(std::make_unique<FakeAudioInput>(state));
    logger::RttyAudioReceiverConfig config;
    config.decoder.baud = 0;
    std::string error;
    QVERIFY(receiver.start(config, error));
    QTRY_COMPARE(receiver.takeSnapshot().state, logger::RttyAudioReceiverState::Error);
    receiver.stop();
    QVERIFY(!receiver.takeSnapshot().error.empty());
    QCOMPARE(receiver.takeSnapshot().failure, logger::RttyAudioReceiverFailure::Other);
    QCOMPARE(state->closes.load(), 1);
}

void RttyAudioReceiverTest::reportsCloseFailure()
{
    auto state = std::make_shared<FakeAudioState>();
    state->failClose = true;
    logger::RttyAudioReceiver receiver(std::make_unique<FakeAudioInput>(state));
    std::string error;
    QVERIFY(receiver.start({}, error));
    QTRY_COMPARE(receiver.takeSnapshot().state, logger::RttyAudioReceiverState::Running);
    receiver.stop();
    const auto snapshot = receiver.takeSnapshot();
    QCOMPARE(snapshot.state, logger::RttyAudioReceiverState::Error);
    QCOMPARE(snapshot.error, std::string("fake close failed"));
    QCOMPARE(snapshot.failure, logger::RttyAudioReceiverFailure::Other);
}

void RttyAudioReceiverTest::rejectsNonFiniteSamples()
{
    auto state = std::make_shared<FakeAudioState>();
    state->samples = {std::numeric_limits<float>::quiet_NaN()};
    logger::RttyAudioReceiver receiver(std::make_unique<FakeAudioInput>(state));
    std::string error;
    QVERIFY(receiver.start({}, error));
    QTRY_COMPARE(receiver.takeSnapshot().state, logger::RttyAudioReceiverState::Error);
    receiver.stop();
    QVERIFY(!receiver.takeSnapshot().error.empty());
    QCOMPARE(state->closes.load(), 1);
}

void RttyAudioReceiverTest::reportsMissingAudio()
{
    auto state = std::make_shared<FakeAudioState>();
    logger::RttyAudioReceiver receiver(std::make_unique<FakeAudioInput>(state));
    std::string error;
    QVERIFY(receiver.start({}, error));
    QTRY_COMPARE_WITH_TIMEOUT(receiver.takeSnapshot().state,
                              logger::RttyAudioReceiverState::Error, 5000);
    receiver.stop();
    QVERIFY(receiver.takeSnapshot().error.find("stopped delivering samples") != std::string::npos);
    QCOMPARE(state->closes.load(), 1);
}

void RttyAudioReceiverTest::dropsQueuedAudioAtDiscontinuities()
{
    logger::RttyAudioBuffer buffer(4);
    const float input[] = {1, 2, 3, 4};
    float output[4] = {};
    QCOMPARE(buffer.push(input, 4), std::size_t{4});
    QCOMPARE(buffer.read(output, 2).samples, std::size_t{2});
    QCOMPARE(buffer.push(input, 4), std::size_t{2});
    QCOMPARE(buffer.push(input, 4), std::size_t{0});
    const auto overflow = buffer.read(output, 4);
    QCOMPARE(overflow.discontinuities, std::uint64_t{1});
    QCOMPARE(overflow.droppedSamples, std::uint64_t{10});
    QCOMPARE(overflow.samples, std::size_t{0});

    QCOMPARE(buffer.push(input, 4), std::size_t{4});
    const auto recovered = buffer.read(output, 4);
    QCOMPARE(recovered.samples, std::size_t{4});
    QCOMPARE(recovered.discontinuities, std::uint64_t{0});
    QCOMPARE(output[0], 1.0f);
    buffer.discontinuity();
    const auto hardwareGap = buffer.read(output, 4);
    QCOMPARE(hardwareGap.discontinuities, std::uint64_t{1});
    QCOMPARE(hardwareGap.droppedSamples, std::uint64_t{0});
}

void RttyAudioReceiverTest::rejectsInvalidInputConfig()
{
#ifdef LOGGER_TEST_PORTAUDIO
    auto input = logger::makeRttyAudioInput();
    logger::RttyAudioInputConfig config;
    config.deviceIndex = 0;
    double rate = 0;
    std::string error;
    QVERIFY(!input->open(config, rate, error));
    QVERIFY(!error.empty());
    config.deviceIndex = -1;
    config.channel = -2;
    QVERIFY(!input->open(config, rate, error));
    QVERIFY(!error.empty());
#else
    QSKIP("PortAudio is unavailable");
#endif
}

void RttyAudioReceiverTest::reportsUnavailableBackend()
{
#ifdef LOGGER_TEST_NO_PORTAUDIO
    std::string error;
    QVERIFY(logger::rttyInputDevices(error).empty());
    QVERIFY(!error.empty());
    logger::RttyAudioReceiver receiver;
    QVERIFY(receiver.start({}, error));
    QTRY_COMPARE(receiver.takeSnapshot().state, logger::RttyAudioReceiverState::Error);
    QVERIFY(receiver.takeSnapshot().error.find("without PortAudio") != std::string::npos);
    receiver.stop();
#else
    QSKIP("PortAudio is enabled");
#endif
}

QTEST_APPLESS_MAIN(RttyAudioReceiverTest)
#include "test_rtty_audio_receiver.moc"
