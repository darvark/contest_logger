// SPDX-License-Identifier: GPL-3.0-only
#include "logger/rtty/rtty_audio_transmitter.h"
#include "logger/rtty/rtty_decoder.h"

#include <QtTest>

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace {
struct FakeOutputState {
    std::atomic<int> starts{0};
    std::atomic<int> writes{0};
    std::atomic<int> drains{0};
    std::atomic<int> aborts{0};
    std::atomic<int> closes{0};
    std::atomic<bool> failOpen{false};
    std::atomic<bool> failWrite{false};
    std::atomic<bool> failClose{false};
    std::atomic<bool> blockWrite{false};
    std::mutex mutex;
    std::vector<float> samples;
};

class FakeOutput final : public logger::RttyAudioOutput {
public:
    explicit FakeOutput(std::shared_ptr<FakeOutputState> state) : m_state(std::move(state)) {}
    bool open(const logger::RttyAudioOutputConfig &, double &latency, std::string &error) override
    {
        if (m_state->failOpen) {
            error = "fake open failure";
            return false;
        }
        latency = 0.05;
        return true;
    }
    bool start(std::string &) override { ++m_state->starts; return true; }
    bool write(const float *samples, std::size_t count, std::string &error) override
    {
        ++m_state->writes;
        while (m_state->blockWrite.load()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        if (m_state->failWrite) {
            error = "fake write failure";
            return false;
        }
        std::lock_guard lock(m_state->mutex);
        m_state->samples.insert(m_state->samples.end(), samples, samples + count);
        return true;
    }
    std::string drain() override { ++m_state->drains; return {}; }
    std::string abort() override { ++m_state->aborts; return {}; }
    std::string close() override
    {
        ++m_state->closes;
        return m_state->failClose ? "fake close failure" : "";
    }
private:
    std::shared_ptr<FakeOutputState> m_state;
};
} // namespace

class RttyAudioTransmitterTest final : public QObject {
    Q_OBJECT
private slots:
    void preparesBeforePlayingAndDrains();
    void cancelsPreparedOrBlockedOutput();
    void reportsFailuresAndInvalidInput();
    void streamsDiddleAndDrains();
    void cancelsBlockedDiddleOutput();
    void retainsUnreadTextAcrossTransmissions();
};

void RttyAudioTransmitterTest::retainsUnreadTextAcrossTransmissions()
{
    auto state = std::make_shared<FakeOutputState>();
    logger::RttyAudioTransmitter transmitter(std::make_unique<FakeOutput>(state));
    logger::RttyAudioTransmitterConfig config;
    std::string error;
    QVERIFY(transmitter.prepare(config, "E", error));
    QTRY_COMPARE_WITH_TIMEOUT(transmitter.snapshot().state,
                              logger::RttyAudioTransmitterState::Prepared, 3000);
    QVERIFY(transmitter.start(error));
    QTRY_COMPARE_WITH_TIMEOUT(transmitter.snapshot().state,
                              logger::RttyAudioTransmitterState::Finished, 3000);
    QVERIFY(transmitter.prepare(config, "1", error));
    QTRY_COMPARE_WITH_TIMEOUT(transmitter.snapshot().state,
                              logger::RttyAudioTransmitterState::Prepared, 3000);
    QVERIFY(transmitter.start(error));
    QTRY_COMPARE_WITH_TIMEOUT(transmitter.snapshot().state,
                              logger::RttyAudioTransmitterState::Finished, 3000);
    const auto progress = transmitter.takeSubmittedText();
    QCOMPARE(progress.text, std::string("E1"));
    QCOMPARE(progress.droppedCharacters, std::size_t(0));
}

void RttyAudioTransmitterTest::streamsDiddleAndDrains()
{
    auto state = std::make_shared<FakeOutputState>();
    state->blockWrite = true;
    logger::RttyAudioTransmitter transmitter(std::make_unique<FakeOutput>(state));
    struct ReleaseWrite {
        std::shared_ptr<FakeOutputState> state;
        ~ReleaseWrite() { state->blockWrite = false; }
    } release{state};
    logger::RttyAudioTransmitterConfig config;
    config.waveform.baud = 75;
    config.waveform.unshiftOnSpace = false;
    std::string error;
    std::string accepted;
    QVERIFY(transmitter.prepareDiddle(config, "1", error));
    QTRY_COMPARE_WITH_TIMEOUT(transmitter.snapshot().state,
                              logger::RttyAudioTransmitterState::Prepared, 3000);
    QCOMPARE(state->starts.load(), 0);
    QCOMPARE(state->writes.load(), 0);
    QCOMPARE(transmitter.snapshot().acceptedText, std::string("1"));
    QVERIFY(transmitter.start(error));
    QTRY_VERIFY_WITH_TIMEOUT(state->writes.load() > 0, 3000);
    QVERIFY(!transmitter.appendDiddleText("@", accepted, error));
    QVERIFY(!error.empty());
    QVERIFY(transmitter.appendDiddleText("2", accepted, error));
    QCOMPARE(accepted, std::string("2"));
    const auto start = std::chrono::steady_clock::now();
    QVERIFY(transmitter.finishDiddle(error));
    QVERIFY(std::chrono::steady_clock::now() - start < std::chrono::milliseconds(100));
    QVERIFY(!transmitter.appendDiddleText("3", accepted, error));
    QVERIFY(!error.empty());
    QCOMPARE(state->drains.load(), 0);
    state->blockWrite = false;
    QTRY_COMPARE_WITH_TIMEOUT(transmitter.snapshot().state,
                              logger::RttyAudioTransmitterState::Finished, 3000);
    QCOMPARE(state->drains.load(), 1);
    QCOMPARE(state->closes.load(), 1);
    QCOMPARE(state->aborts.load(), 0);
    const auto submitted = transmitter.takeSubmittedText();
    QCOMPARE(submitted.text, std::string("12"));
    QCOMPARE(submitted.droppedCharacters, std::size_t(0));
    std::lock_guard lock(state->mutex);
    state->samples.insert(state->samples.end(), 12000, 0.0f);
    logger::RttyDecoderConfig decoderConfig;
    decoderConfig.baud = 75;
    decoderConfig.unshiftOnSpace = false;
    decoderConfig.squelch = 0.1f;
    logger::RttyDecoder decoder(decoderConfig);
    const auto decoded = decoder.process(state->samples.data(), state->samples.size());
    QCOMPARE(QString::fromStdString(decoded.text).trimmed(), QStringLiteral("12"));
}

void RttyAudioTransmitterTest::cancelsBlockedDiddleOutput()
{
    auto state = std::make_shared<FakeOutputState>();
    state->blockWrite = true;
    logger::RttyAudioTransmitter transmitter(std::make_unique<FakeOutput>(state));
    struct ReleaseWrite {
        std::shared_ptr<FakeOutputState> state;
        ~ReleaseWrite() { state->blockWrite = false; }
    } release{state};
    std::string error;
    std::string accepted;
    QVERIFY(transmitter.prepareDiddle({}, {}, error));
    QTRY_COMPARE_WITH_TIMEOUT(transmitter.snapshot().state,
                              logger::RttyAudioTransmitterState::Prepared, 3000);
    QVERIFY(transmitter.start(error));
    QTRY_VERIFY_WITH_TIMEOUT(state->writes.load() > 0, 3000);
    transmitter.requestStop();
    QVERIFY(!transmitter.appendDiddleText("CQ", accepted, error));
    QVERIFY(!transmitter.finishDiddle(error));
    state->blockWrite = false;
    QTRY_COMPARE_WITH_TIMEOUT(transmitter.snapshot().state,
                              logger::RttyAudioTransmitterState::Stopped, 3000);
    QCOMPARE(state->drains.load(), 0);
    QCOMPARE(state->aborts.load(), 1);
    QCOMPARE(state->closes.load(), 1);
    QVERIFY(transmitter.prepare({}, "CQ", error));
    QTRY_COMPARE_WITH_TIMEOUT(transmitter.snapshot().state,
                              logger::RttyAudioTransmitterState::Prepared, 3000);
    QVERIFY(!transmitter.appendDiddleText("CQ", accepted, error));
    QVERIFY(!transmitter.finishDiddle(error));
    transmitter.requestStop();
    QTRY_COMPARE_WITH_TIMEOUT(transmitter.snapshot().state,
                              logger::RttyAudioTransmitterState::Stopped, 3000);
}

void RttyAudioTransmitterTest::preparesBeforePlayingAndDrains()
{
    auto state = std::make_shared<FakeOutputState>();
    logger::RttyAudioTransmitter transmitter(std::make_unique<FakeOutput>(state));
    logger::RttyAudioTransmitterConfig config;
    std::string error;
    QVERIFY(transmitter.prepare(config, "cq sp6mi 599", error));
    QTRY_COMPARE_WITH_TIMEOUT(transmitter.snapshot().state,
                              logger::RttyAudioTransmitterState::Prepared, 3000);
    QCOMPARE(state->starts.load(), 0);
    QCOMPARE(state->writes.load(), 0);
    QCOMPARE(transmitter.snapshot().outputLatencySeconds, 0.05);
    QCOMPARE(transmitter.snapshot().acceptedText, std::string("CQ SP6MI 599"));
    QVERIFY(transmitter.takeSubmittedText().text.empty());
    QVERIFY(!transmitter.prepare(config, "CQ", error));
    QVERIFY(transmitter.start(error));
    QTRY_COMPARE_WITH_TIMEOUT(transmitter.snapshot().state,
                              logger::RttyAudioTransmitterState::Finished, 3000);
    QCOMPARE(state->starts.load(), 1);
    QCOMPARE(state->drains.load(), 1);
    QCOMPARE(state->closes.load(), 1);
    QCOMPARE(state->aborts.load(), 0);
    const auto submitted = transmitter.takeSubmittedText();
    QCOMPARE(submitted.text, std::string("CQ SP6MI 599"));
    QCOMPARE(submitted.droppedCharacters, std::size_t(0));
    QVERIFY(transmitter.takeSubmittedText().text.empty());
    std::lock_guard lock(state->mutex);
    logger::RttyDecoder decoder(logger::RttyDecoderConfig{});
    const auto decoded = decoder.process(state->samples.data(), state->samples.size());
    QCOMPARE(QString::fromStdString(decoded.text).trimmed(), QStringLiteral("CQ SP6MI 599"));
}

void RttyAudioTransmitterTest::cancelsPreparedOrBlockedOutput()
{
    auto state = std::make_shared<FakeOutputState>();
    logger::RttyAudioTransmitter transmitter(std::make_unique<FakeOutput>(state));
    struct ReleaseWrite {
        std::shared_ptr<FakeOutputState> state;
        ~ReleaseWrite() { state->blockWrite = false; }
    } release{state};
    logger::RttyAudioTransmitterConfig config;
    std::string error;
    QVERIFY(transmitter.prepare(config, "CQ", error));
    QTRY_COMPARE_WITH_TIMEOUT(transmitter.snapshot().state,
                              logger::RttyAudioTransmitterState::Prepared, 3000);
    transmitter.requestStop();
    QTRY_COMPARE_WITH_TIMEOUT(transmitter.snapshot().state,
                              logger::RttyAudioTransmitterState::Stopped, 3000);
    QCOMPARE(state->starts.load(), 0);
    QCOMPARE(state->writes.load(), 0);
    QVERIFY(!transmitter.start(error));

    state->blockWrite = true;
    QVERIFY(transmitter.prepare(config, "CQ", error));
    QTRY_COMPARE_WITH_TIMEOUT(transmitter.snapshot().state,
                              logger::RttyAudioTransmitterState::Prepared, 3000);
    QVERIFY(transmitter.start(error));
    QTRY_VERIFY_WITH_TIMEOUT(state->writes.load() > 0, 3000);
    transmitter.requestStop();
    QCOMPARE(transmitter.snapshot().state, logger::RttyAudioTransmitterState::Stopping);
    state->blockWrite = false;
    QTRY_COMPARE_WITH_TIMEOUT(transmitter.snapshot().state,
                              logger::RttyAudioTransmitterState::Stopped, 3000);
    QCOMPARE(state->drains.load(), 0);
    QCOMPARE(state->aborts.load(), 2);
    QCOMPARE(state->closes.load(), 2);
}

void RttyAudioTransmitterTest::reportsFailuresAndInvalidInput()
{
    auto state = std::make_shared<FakeOutputState>();
    logger::RttyAudioTransmitter transmitter(std::make_unique<FakeOutput>(state));
    logger::RttyAudioTransmitterConfig config;
    std::string error;
    QVERIFY(!transmitter.prepare(config, "ABC@", error));
    QVERIFY(!error.empty());
    config.output.sampleRate = 48000;
    QVERIFY(!transmitter.prepare(config, "CQ", error));
    config.output.sampleRate = 12000;
    state->failOpen = true;
    QVERIFY(transmitter.prepare(config, "CQ", error));
    QTRY_COMPARE_WITH_TIMEOUT(transmitter.snapshot().state,
                              logger::RttyAudioTransmitterState::Error, 3000);
    QVERIFY(transmitter.snapshot().error.find("fake open") != std::string::npos);
    state->failOpen = false;
    state->failWrite = true;
    state->failClose = true;
    QVERIFY(transmitter.prepare(config, "CQ", error));
    QTRY_COMPARE_WITH_TIMEOUT(transmitter.snapshot().state,
                              logger::RttyAudioTransmitterState::Prepared, 3000);
    QVERIFY(transmitter.start(error));
    QTRY_COMPARE_WITH_TIMEOUT(transmitter.snapshot().state,
                              logger::RttyAudioTransmitterState::Error, 3000);
    const auto message = transmitter.snapshot().error;
    QVERIFY(message.find("fake write") != std::string::npos);
    QVERIFY(message.find("fake close") != std::string::npos);
    QVERIFY(transmitter.takeSubmittedText().text.empty());
    QCOMPARE(state->drains.load(), 0);
    QCOMPARE(state->aborts.load(), 1);
}

QTEST_GUILESS_MAIN(RttyAudioTransmitterTest)
#include "test_rtty_audio_transmitter.moc"
