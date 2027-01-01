// SPDX-License-Identifier: GPL-3.0-only
#include "logger/rtty/rtty_decoder.h"
#include "logger/rtty/rtty_fsk_frame.h"
#include "logger/rtty/rtty_fsk_line_transmitter.h"
#include "logger/rtty/rtty_fsk_serial_line.h"
#include "logger/rtty/rtty_fsk_uart_transmitter.h"

#include <QtTest>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <limits>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

#ifdef __linux__
#include <fcntl.h>
#include <pty.h>
#include <termios.h>
#include <unistd.h>
#endif

namespace {

struct LineState {
    std::mutex mutex;
    std::condition_variable condition;
    std::vector<bool> writes;
    std::vector<std::chrono::steady_clock::time_point> times;
    int blockCall = 0;
    bool blocked = false;
    bool entered = false;
    bool release = false;
    int failCall = 0;
    bool failIdle = false;
};

class TestLine final : public logger::RttyFskLine {
public:
    explicit TestLine(std::shared_ptr<LineState> state) : m_state(std::move(state)) {}

    bool setMark(bool mark, std::string &error) override
    {
        std::unique_lock lock(m_state->mutex);
        m_state->writes.push_back(mark);
        m_state->times.push_back(std::chrono::steady_clock::now());
        const auto call = m_state->writes.size();
        if (call == 1) {
            m_state->entered = true;
            m_state->condition.notify_all();
        }
        if (call == static_cast<std::size_t>(m_state->blockCall)) {
            m_state->blocked = true;
            m_state->condition.notify_all();
            m_state->condition.wait(lock, [this] { return m_state->release; });
        }
        if (call == static_cast<std::size_t>(m_state->failCall)
            || (call > 1 && mark && m_state->failIdle)) {
            error = "test line failure";
            return false;
        }
        return true;
    }

private:
    std::shared_ptr<LineState> m_state;
};

std::vector<bool> lineWrites(const std::shared_ptr<LineState> &state)
{
    std::lock_guard lock(state->mutex);
    return state->writes;
}

struct SerialState {
    std::mutex mutex;
    std::vector<bool> asserted;
    int failCall = 0;
};

class TestSerialControl final : public logger::RttyFskSerialControl {
public:
    explicit TestSerialControl(std::shared_ptr<SerialState> state) : m_state(std::move(state)) {}
    bool setAsserted(bool asserted, std::string &error) override
    {
        std::lock_guard lock(m_state->mutex);
        m_state->asserted.push_back(asserted);
        if (m_state->asserted.size() == static_cast<std::size_t>(m_state->failCall)) {
            error = "test serial failure";
            return false;
        }
        return true;
    }

private:
    std::shared_ptr<SerialState> m_state;
};

std::vector<bool> serialWrites(const std::shared_ptr<SerialState> &state)
{
    std::lock_guard lock(state->mutex);
    return state->asserted;
}

struct UartState {
    std::mutex mutex;
    std::vector<std::uint8_t> codes;
    std::vector<std::chrono::steady_clock::time_point> times;
    std::atomic<bool> pending{false};
    std::atomic<bool> failWrite{false};
    std::atomic<bool> closed{false};
};

class TestUart final : public logger::RttyFskUartPort {
public:
    explicit TestUart(std::shared_ptr<UartState> state) : m_state(std::move(state)) {}
    bool writeCode(std::uint8_t code, std::string &error) override
    {
        std::lock_guard lock(m_state->mutex);
        m_state->codes.push_back(code);
        m_state->times.push_back(std::chrono::steady_clock::now());
        if (m_state->failWrite) { error = "uncertain UART write"; return false; }
        return true;
    }
    bool queued(std::size_t &bytes, std::string &) override
    {
        bytes = m_state->pending ? 1 : 0;
        return true;
    }
    std::string close() override { m_state->closed = true; return {}; }
private:
    std::shared_ptr<UartState> m_state;
};

std::size_t uartWrites(const std::shared_ptr<UartState> &state)
{
    std::lock_guard lock(state->mutex);
    return state->codes.size();
}

} // namespace

class RttyFskFrameTest final : public QObject {
    Q_OBJECT
private slots:
    void encodesBaudotAndFrames_data();
    void encodesBaudotAndFrames();
    void respectsAlphabetAndUnshift();
    void decodesRenderedSymbols_data();
    void decodesRenderedSymbols();
    void rejectsInvalidInput();
    void preparesBeforeStarting();
    void cancelsPreparedLine();
    void cancelsBlockedPreparation_data();
    void cancelsBlockedPreparation();
    void keysTimedLine();
    void cancelsTimedLine();
    void reportsLineFailure();
    void stopsWhenLineCallBlocks();
    void rejectsInvalidTiming();
    void mapsSerialPolarity_data();
    void mapsSerialPolarity();
    void serialLineReportsFailure();
    void rejectsInvalidNativeSerialHandle();
    void rejectsSerialRtsFlowControl();
    void uartPacesAndDrains();
    void uartCancellationWaitsForOutstandingCode();
    void uartWriteFailureRequiresRecovery();
    void uartQueueTimeoutRequiresRecovery();
    void diddleQueueValidatesAndDrains();
    void diddleQueueRejectsFullAppendAtomically();
    void streamsDiddleOnLine();
    void streamsDiddleOnUart();
};

void RttyFskFrameTest::diddleQueueValidatesAndDrains()
{
    logger::RttyFskConfig config;
    config.preambleLetters = 1;
    logger::RttyFskDiddleQueue queue(config);
    QCOMPARE(queue.next().value(), std::uint8_t(31));
    QCOMPARE(queue.append("a1"), std::string("A1"));
    QVERIFY_EXCEPTION_THROWN(queue.append("$"), std::invalid_argument);
    QCOMPARE(queue.append("b"), std::string("B"));
    queue.requestFinish();
    QVERIFY_EXCEPTION_THROWN(queue.append("C"), std::logic_error);
    std::vector<std::uint8_t> codes;
    while (auto code = queue.next()) codes.push_back(*code);
    auto expected = logger::encodeRttyBaudot("a1", config.variant, true, 1).codes;
    const auto suffix = logger::encodeRttyBaudot("b", config.variant, true, 0).codes;
    expected.insert(expected.end(), suffix.begin(), suffix.end());
    QVERIFY(codes == expected);
}

void RttyFskFrameTest::diddleQueueRejectsFullAppendAtomically()
{
    logger::RttyFskConfig config;
    config.preambleLetters = 0;
    logger::RttyFskDiddleQueue queue(config);
    std::string text;
    for (int i = 0; i < 512; ++i) text += "1A";
    queue.append(text);
    queue.append(text);
    QVERIFY_EXCEPTION_THROWN(queue.append("E"), std::length_error);
    queue.requestFinish();
    auto expected = logger::encodeRttyBaudot(text, config.variant, true, 0).codes;
    const auto second = expected;
    expected.insert(expected.end(), second.begin(), second.end());
    std::vector<std::uint8_t> actual;
    while (auto code = queue.next()) actual.push_back(*code);
    QVERIFY(actual == expected);
}

void RttyFskFrameTest::streamsDiddleOnLine()
{
    auto state = std::make_shared<LineState>();
    logger::RttyFskLineTransmitter tx(std::make_unique<TestLine>(state));
    logger::RttyFskConfig config;
    config.preambleLetters = 0;
    std::string error, accepted;
    QVERIFY(tx.prepareDiddle(config, {}, 100, std::chrono::milliseconds(4), error));
    QTRY_COMPARE_WITH_TIMEOUT(tx.snapshot().state, logger::RttyFskLineState::Prepared, 1000);
    QVERIFY(tx.start(error));
    QTRY_VERIFY_WITH_TIMEOUT(lineWrites(state).size() >= 2, 1000);
    QVERIFY(tx.appendDiddleText("e", accepted, error));
    QCOMPARE(accepted, std::string("E"));
    QVERIFY(tx.finishDiddle(error));
    QVERIFY(!tx.appendDiddleText("X", accepted, error));
    QTRY_COMPARE_WITH_TIMEOUT(tx.snapshot().state, logger::RttyFskLineState::Finished, 2000);
    QVERIFY(lineWrites(state).back());
    QCOMPARE(tx.takeOutputText().text, std::string("E"));
    QVERIFY(tx.takeOutputText().text.empty());
}

void RttyFskFrameTest::streamsDiddleOnUart()
{
    auto state = std::make_shared<UartState>();
    logger::RttyFskUartTransmitter tx([state](double, double, std::string &) {
        return std::make_unique<TestUart>(state);
    });
    logger::RttyFskConfig config;
    config.preambleLetters = 0;
    std::string error, accepted;
    QVERIFY(tx.prepareDiddle(config, {}, 100, error));
    QTRY_COMPARE_WITH_TIMEOUT(tx.snapshot().state, logger::RttyFskUartState::Prepared, 1000);
    QVERIFY(tx.start(error));
    QTRY_VERIFY_WITH_TIMEOUT(uartWrites(state) >= 1, 1000);
    QVERIFY(tx.appendDiddleText("e1", accepted, error));
    QCOMPARE(accepted, std::string("E1"));
    QVERIFY(tx.finishDiddle(error));
    QVERIFY(!tx.appendDiddleText("X", accepted, error));
    QTRY_COMPARE_WITH_TIMEOUT(tx.snapshot().state, logger::RttyFskUartState::Finished, 3000);
    QCOMPARE(tx.takeOutputText().text, std::string("E1"));
    std::lock_guard lock(state->mutex);
    QVERIFY(!state->codes.empty());
    QCOMPARE(state->codes.front(), std::uint8_t(31));
    const auto expected = logger::encodeRttyBaudot("e1", config.variant, true, 0).codes;
    QVERIFY(state->codes.size() >= expected.size() + 1);
    QVERIFY(std::equal(expected.begin(), expected.end(), state->codes.end() - expected.size()));
}

void RttyFskFrameTest::uartPacesAndDrains()
{
    auto state = std::make_shared<UartState>();
    logger::RttyFskUartTransmitter tx([state](double, double, std::string &) {
        return std::make_unique<TestUart>(state);
    });
    logger::RttyFskConfig config;
    config.preambleLetters = 0;
    std::string error;
    QVERIFY(tx.prepare(config, "A", 100, error));
    QTRY_COMPARE_WITH_TIMEOUT(tx.snapshot().state, logger::RttyFskUartState::Prepared, 1000);
    QCOMPARE(uartWrites(state), std::size_t(0));
    QVERIFY(tx.start(error));
    QTRY_COMPARE_WITH_TIMEOUT(tx.snapshot().state, logger::RttyFskUartState::Finished, 2000);
    QVERIFY(state->closed);
    std::lock_guard lock(state->mutex);
    QVERIFY(state->codes == logger::RttyFskFrame(config, "A").serialCodes());
    for (std::size_t i = 1; i < state->times.size(); ++i)
        QVERIFY(state->times[i] - state->times[i - 1] >= std::chrono::milliseconds(80));
    QVERIFY(std::chrono::steady_clock::now() - state->times.back() >= std::chrono::milliseconds(80));
}

void RttyFskFrameTest::uartCancellationWaitsForOutstandingCode()
{
    auto state = std::make_shared<UartState>();
    logger::RttyFskUartTransmitter tx([state](double, double, std::string &) {
        return std::make_unique<TestUart>(state);
    });
    logger::RttyFskConfig config;
    config.preambleLetters = 0;
    std::string error;
    QVERIFY(tx.prepare(config, "AB", 100, error));
    QTRY_COMPARE_WITH_TIMEOUT(tx.snapshot().state, logger::RttyFskUartState::Prepared, 1000);
    state->pending = true;
    QVERIFY(tx.start(error));
    QTRY_COMPARE_WITH_TIMEOUT(uartWrites(state), std::size_t(1), 1000);
    tx.requestStop();
    QTest::qWait(100);
    QCOMPARE(tx.snapshot().state, logger::RttyFskUartState::Running);
    QCOMPARE(uartWrites(state), std::size_t(1));
    state->pending = false;
    QTRY_COMPARE_WITH_TIMEOUT(tx.snapshot().state, logger::RttyFskUartState::Stopped, 1000);
    QVERIFY(state->closed);
    QCOMPARE(uartWrites(state), std::size_t(1));
}

void RttyFskFrameTest::uartWriteFailureRequiresRecovery()
{
    auto state = std::make_shared<UartState>();
    state->failWrite = true;
    logger::RttyFskUartTransmitter tx([state](double, double, std::string &) {
        return std::make_unique<TestUart>(state);
    });
    logger::RttyFskConfig config;
    std::string error;
    QVERIFY(tx.prepare(config, "A", 100, error));
    QTRY_COMPARE_WITH_TIMEOUT(tx.snapshot().state, logger::RttyFskUartState::Prepared, 1000);
    QVERIFY(tx.start(error));
    QTRY_COMPARE_WITH_TIMEOUT(tx.snapshot().state, logger::RttyFskUartState::Error, 1000);
    QVERIFY(state->closed);
    QVERIFY(tx.takeOutputText().text.empty());
    QVERIFY(!tx.snapshot().error.empty());
    QVERIFY(!tx.prepare(config, "A", 100, error));
}

void RttyFskFrameTest::uartQueueTimeoutRequiresRecovery()
{
    auto state = std::make_shared<UartState>();
    logger::RttyFskUartTransmitter tx([state](double, double, std::string &) {
        return std::make_unique<TestUart>(state);
    });
    logger::RttyFskConfig config;
    std::string error;
    QVERIFY(tx.prepare(config, "A", 100, error));
    QTRY_COMPARE_WITH_TIMEOUT(tx.snapshot().state, logger::RttyFskUartState::Prepared, 1000);
    state->pending = true;
    QVERIFY(tx.start(error));
    QTRY_COMPARE_WITH_TIMEOUT(tx.snapshot().state, logger::RttyFskUartState::Error, 3000);
    QVERIFY(tx.snapshot().error.find("did not drain") != std::string::npos);
    QCOMPARE(uartWrites(state), std::size_t(1));
    QVERIFY(state->closed);
}

void RttyFskFrameTest::encodesBaudotAndFrames_data()
{
    QTest::addColumn<double>("stopBits");
    QTest::addColumn<unsigned>("stopHalfBits");
    QTest::newRow("one") << 1.0 << 2u;
    QTest::newRow("one-and-half") << 1.5 << 3u;
    QTest::newRow("two") << 2.0 << 4u;
}

void RttyFskFrameTest::encodesBaudotAndFrames()
{
    QFETCH(double, stopBits);
    QFETCH(unsigned, stopHalfBits);
    logger::RttyFskConfig config;
    config.stopBits = stopBits;
    config.preambleLetters = 1;
    logger::RttyFskFrame frame(config, "a1 b\r\n");
    QCOMPARE(frame.acceptedText(), std::string("A1 B\n"));
    const std::vector<std::uint8_t> expected{31, 31, 3, 27, 23, 4, 25, 8, 2};
    QVERIFY(frame.serialCodes() == expected);
    const auto &symbols = frame.symbols();
    QCOMPARE(symbols.size(), expected.size() * 7);
    for (std::size_t i = 0; i < expected.size(); ++i) {
        QVERIFY(!symbols[i * 7].mark);
        QCOMPARE(symbols[i * 7].halfBits, 2u);
        for (unsigned bit = 0; bit < 5; ++bit) {
            QCOMPARE(symbols[i * 7 + 1 + bit].mark, (expected[i] & (1u << bit)) != 0);
            QCOMPARE(symbols[i * 7 + 1 + bit].halfBits, 2u);
        }
        QVERIFY(symbols[i * 7 + 6].mark);
        QCOMPARE(symbols[i * 7 + 6].halfBits, stopHalfBits);
    }
}

void RttyFskFrameTest::respectsAlphabetAndUnshift()
{
    logger::RttyFskConfig config;
    config.preambleLetters = 0;
    logger::RttyFskFrame usos(config, "1 1");
    QVERIFY(usos.serialCodes() == (std::vector<std::uint8_t>{27, 23, 4, 27, 23}));
    config.unshiftOnSpace = false;
    logger::RttyFskFrame noUsos(config, "1 1");
    QVERIFY(noUsos.serialCodes() == (std::vector<std::uint8_t>{27, 23, 4, 23}));
    QVERIFY_EXCEPTION_THROWN(logger::RttyFskFrame(config, "$"), std::invalid_argument);
    config.variant = logger::RttyBaudotVariant::UsTty;
    logger::RttyFskFrame us(config, "$");
    QVERIFY(us.serialCodes() == (std::vector<std::uint8_t>{27, 9}));
}

void RttyFskFrameTest::decodesRenderedSymbols_data()
{
    QTest::addColumn<bool>("reverse");
    QTest::addColumn<double>("baud");
    QTest::addColumn<double>("stopBits");
    QTest::newRow("45.45") << false << 45.45 << 1.5;
    QTest::newRow("75-reverse") << true << 75.0 << 1.5;
    QTest::newRow("50-two-stop") << false << 50.0 << 2.0;
}

void RttyFskFrameTest::decodesRenderedSymbols()
{
    QFETCH(bool, reverse);
    QFETCH(double, baud);
    QFETCH(double, stopBits);
    logger::RttyFskConfig frameConfig;
    frameConfig.stopBits = stopBits;
    logger::RttyFskFrame frame(frameConfig, "CQ SP6MI 599 123");
    constexpr double sampleRate = 12000;
    constexpr double pi = 3.14159265358979323846;
    std::vector<float> samples(3600, 0.0f);
    double phase = 0;
    std::size_t totalHalfBits = 0;
    std::size_t renderedSamples = 0;
    for (const auto &symbol : frame.symbols()) {
        const double frequency = symbol.mark ? 2125.0 : (reverse ? 1955.0 : 2295.0);
        totalHalfBits += symbol.halfBits;
        const auto end = static_cast<std::size_t>(std::llround(totalHalfBits * sampleRate / (2 * baud)));
        const auto count = end - renderedSamples;
        for (std::size_t i = 0; i < count; ++i) {
            samples.push_back(static_cast<float>(0.5 * std::sin(phase)));
            phase += 2 * pi * frequency / sampleRate;
        }
        renderedSamples = end;
    }
    samples.insert(samples.end(), 12000, 0.0f);
    logger::RttyDecoderConfig config;
    config.sampleRate = sampleRate;
    config.baud = baud;
    config.reverse = reverse;
    logger::RttyDecoder decoder(config);
    std::string text;
    for (std::size_t offset = 0; offset < samples.size(); offset += 377)
        text += decoder.process(samples.data() + offset,
                                std::min<std::size_t>(377, samples.size() - offset)).text;
    QCOMPARE(QString::fromStdString(text).trimmed(), QStringLiteral("CQ SP6MI 599 123"));
}

void RttyFskFrameTest::rejectsInvalidInput()
{
    logger::RttyFskConfig config;
    for (const double value : {0.0, 1.25, 3.0, std::numeric_limits<double>::quiet_NaN()}) {
        config.stopBits = value;
        QVERIFY_EXCEPTION_THROWN(logger::RttyFskFrame(config, "CQ"), std::invalid_argument);
    }
    config.stopBits = 1.5;
    QVERIFY_EXCEPTION_THROWN(logger::RttyFskFrame(config, ""), std::invalid_argument);
    QVERIFY_EXCEPTION_THROWN(logger::RttyFskFrame(config, std::string(1025, 'A')), std::invalid_argument);
    QVERIFY_EXCEPTION_THROWN(logger::RttyFskFrame(config, "A@B"), std::invalid_argument);
    QVERIFY_EXCEPTION_THROWN(logger::RttyFskFrame(config, "A\rB"), std::invalid_argument);
    QVERIFY_EXCEPTION_THROWN(logger::RttyFskFrame(config, "A\xc3\x84"), std::invalid_argument);
    config.preambleLetters = 11;
    QVERIFY_EXCEPTION_THROWN(logger::RttyFskFrame(config, "CQ"), std::invalid_argument);
    config.preambleLetters = 0;
    config.variant = static_cast<logger::RttyBaudotVariant>(-1);
    QVERIFY_EXCEPTION_THROWN(logger::RttyFskFrame(config, "CQ"), std::invalid_argument);
}

void RttyFskFrameTest::preparesBeforeStarting()
{
    auto state = std::make_shared<LineState>();
    logger::RttyFskLineTransmitter transmitter(std::make_unique<TestLine>(state));
    std::string error;
    QVERIFY(!transmitter.start(error));
    QVERIFY(transmitter.prepare({}, "e", 45.45, std::chrono::milliseconds(10), error));
    QTRY_COMPARE(transmitter.snapshot().state, logger::RttyFskLineState::Prepared);
    QCOMPARE(transmitter.snapshot().acceptedText, std::string("E"));
    QVERIFY(lineWrites(state) == (std::vector<bool>{true}));
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    QVERIFY(lineWrites(state) == (std::vector<bool>{true}));
    QVERIFY(!transmitter.prepare({}, "E", 45.45, std::chrono::milliseconds(10), error));
    QVERIFY(transmitter.start(error));
    QVERIFY(!transmitter.start(error));
    QTRY_COMPARE_WITH_TIMEOUT(transmitter.snapshot().state, logger::RttyFskLineState::Finished, 3000);
    QCOMPARE(transmitter.snapshot().acceptedText, std::string("E"));
    const auto writes = lineWrites(state);
    QVERIFY(writes.size() >= 2);
    QVERIFY(writes[0]);
    QVERIFY(!writes[1]);
}

void RttyFskFrameTest::cancelsPreparedLine()
{
    auto state = std::make_shared<LineState>();
    logger::RttyFskLineTransmitter transmitter(std::make_unique<TestLine>(state));
    std::string error;
    QVERIFY(transmitter.prepare({}, "CQ", 45.45, std::chrono::milliseconds(10), error));
    QTRY_COMPARE(transmitter.snapshot().state, logger::RttyFskLineState::Prepared);
    transmitter.requestStop();
    QVERIFY(!transmitter.start(error));
    QTRY_COMPARE(transmitter.snapshot().state, logger::RttyFskLineState::Stopped);
    QVERIFY(lineWrites(state) == (std::vector<bool>{true}));
    QVERIFY(transmitter.prepare({}, "CQ", 45.45, std::chrono::milliseconds(10), error));
    QTRY_COMPARE(transmitter.snapshot().state, logger::RttyFskLineState::Prepared);
    transmitter.requestStop();
    QTRY_COMPARE(transmitter.snapshot().state, logger::RttyFskLineState::Stopped);
    QVERIFY(lineWrites(state) == (std::vector<bool>{true, true}));
}

void RttyFskFrameTest::cancelsBlockedPreparation_data()
{
    QTest::addColumn<bool>("fail");
    QTest::newRow("successful idle") << false;
    QTest::newRow("failed idle") << true;
}

void RttyFskFrameTest::cancelsBlockedPreparation()
{
    QFETCH(bool, fail);
    auto state = std::make_shared<LineState>();
    state->blockCall = 1;
    state->failCall = fail ? 1 : 0;
    logger::RttyFskLineTransmitter transmitter(std::make_unique<TestLine>(state));
    std::string error;
    QVERIFY(transmitter.prepare({}, "CQ", 45.45, std::chrono::milliseconds(10), error));
    bool blocked;
    {
        std::unique_lock lock(state->mutex);
        blocked = state->condition.wait_for(lock, std::chrono::seconds(2),
                                             [&] { return state->blocked; });
        if (!blocked) state->release = true;
    }
    if (!blocked) state->condition.notify_all();
    QVERIFY(blocked);
    const bool startedWhilePreparing = transmitter.start(error);
    const auto before = std::chrono::steady_clock::now();
    transmitter.requestStop();
    const bool prompt = std::chrono::steady_clock::now() - before < std::chrono::milliseconds(100);
    const bool startedAfterCancel = transmitter.start(error);
    {
        std::lock_guard lock(state->mutex);
        state->release = true;
    }
    state->condition.notify_all();
    QVERIFY(!startedWhilePreparing);
    QVERIFY(prompt);
    QVERIFY(!startedAfterCancel);
    const auto expected = fail ? logger::RttyFskLineState::Error : logger::RttyFskLineState::Stopped;
    QTRY_COMPARE(transmitter.snapshot().state, expected);
    if (fail) QVERIFY(transmitter.snapshot().error.find("idle mark failed") != std::string::npos);
    QVERIFY(lineWrites(state) == (std::vector<bool>{true}));
}

void RttyFskFrameTest::keysTimedLine()
{
    auto state = std::make_shared<LineState>();
    logger::RttyFskLineTransmitter transmitter(std::make_unique<TestLine>(state));
    logger::RttyFskConfig config;
    config.preambleLetters = 0;
    const logger::RttyFskFrame frame(config, "E");
    std::string error;
    const auto started = std::chrono::steady_clock::now();
    QVERIFY2(transmitter.start(config, "E", 45.45, std::chrono::milliseconds(10), error),
             error.c_str());
    const auto timeout = started + std::chrono::seconds(3);
    while (transmitter.snapshot().state != logger::RttyFskLineState::Finished
           && transmitter.snapshot().state != logger::RttyFskLineState::Error
           && std::chrono::steady_clock::now() < timeout)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    const auto completed = std::chrono::steady_clock::now();
    const auto snapshot = transmitter.snapshot();
    QVERIFY2(snapshot.state == logger::RttyFskLineState::Finished, snapshot.error.c_str());
    const auto elapsed = completed - started;
    QVERIFY(elapsed >= std::chrono::duration<double>(15.0 / 45.45));

    std::vector<bool> expected{true};
    std::vector<std::size_t> transitionHalfBits;
    std::size_t halfBits = 0;
    bool mark = true;
    for (const auto &symbol : frame.symbols()) {
        if (symbol.mark != mark || halfBits == 0) {
            expected.push_back(symbol.mark);
            transitionHalfBits.push_back(halfBits);
            mark = symbol.mark;
        }
        halfBits += symbol.halfBits;
    }
    QVERIFY(lineWrites(state) == expected);
    {
        std::lock_guard lock(state->mutex);
        QCOMPARE(state->times.size(), transitionHalfBits.size() + 1);
        for (std::size_t i = 0; i < transitionHalfBits.size(); ++i) {
            const auto actual = std::chrono::duration<double>(state->times[i + 1] - state->times[1]).count();
            const double expectedTime = static_cast<double>(transitionHalfBits[i]) / (2 * 45.45);
            QVERIFY(std::abs(actual - expectedTime) < 0.020);
        }
        QVERIFY(completed - state->times.back() >= std::chrono::duration<double>(1.5 / 45.45 - 0.010));
    }
}

void RttyFskFrameTest::reportsLineFailure()
{
    auto state = std::make_shared<LineState>();
    state->failCall = 2;
    state->failIdle = true;
    logger::RttyFskLineTransmitter transmitter(std::make_unique<TestLine>(state));
    std::string error;
    QVERIFY(transmitter.start({}, "CQ", 45.45, std::chrono::milliseconds(10), error));
    QTRY_COMPARE(transmitter.snapshot().state, logger::RttyFskLineState::Error);
    const auto snapshot = transmitter.snapshot();
    QVERIFY(snapshot.error.find("line write failed") != std::string::npos);
    QVERIFY(snapshot.error.find("idle mark failed") != std::string::npos);
    QCOMPARE(snapshot.acceptedText, std::string("CQ"));
    QVERIFY(lineWrites(state) == (std::vector<bool>{true, false, true}));
    QVERIFY(!transmitter.start({}, "CQ", 45.45, std::chrono::milliseconds(10), error));
    QVERIFY(error.find("recovery") != std::string::npos);

    auto later = std::make_shared<LineState>();
    later->failCall = 3;
    logger::RttyFskLineTransmitter other(std::make_unique<TestLine>(later));
    QVERIFY(other.start({}, "CQ", 45.45, std::chrono::milliseconds(10), error));
    QTRY_COMPARE(other.snapshot().state, logger::RttyFskLineState::Error);
    QVERIFY(other.snapshot().error.find("line write failed") != std::string::npos);
    QVERIFY(lineWrites(later) == (std::vector<bool>{true, false, true, true}));
}

void RttyFskFrameTest::cancelsTimedLine()
{
    auto state = std::make_shared<LineState>();
    logger::RttyFskLineTransmitter transmitter(std::make_unique<TestLine>(state));
    std::string error;
    QVERIFY(transmitter.start({}, "CQ TEST", 45.45, std::chrono::milliseconds(10), error));
    bool entered;
    {
        std::unique_lock lock(state->mutex);
        entered = state->condition.wait_for(lock, std::chrono::seconds(2),
                                            [&] { return state->entered; });
    }
    QVERIFY(entered);
    QTRY_VERIFY_WITH_TIMEOUT(lineWrites(state).size() >= 2, 3000);
    QVERIFY(!transmitter.start({}, "CQ", 45.45, std::chrono::milliseconds(10), error));
    QVERIFY(error.find("already running") != std::string::npos);
    transmitter.requestStop();
    QTRY_COMPARE(transmitter.snapshot().state, logger::RttyFskLineState::Stopped);
    const auto writes = lineWrites(state);
    QVERIFY(!writes.empty());
    QVERIFY(writes.front());
    QVERIFY(!writes[1]);
    QVERIFY(writes.back());
}

void RttyFskFrameTest::stopsWhenLineCallBlocks()
{
    auto state = std::make_shared<LineState>();
    state->blockCall = 2;
    logger::RttyFskLineTransmitter transmitter(std::make_unique<TestLine>(state));
    std::string error;
    QVERIFY(transmitter.start({}, "CQ", 45.45, std::chrono::milliseconds(10), error));
    bool entered;
    {
        std::unique_lock lock(state->mutex);
        entered = state->condition.wait_for(lock, std::chrono::seconds(2),
                                            [&] { return state->blocked; });
        if (!entered) state->release = true;
    }
    if (!entered) state->condition.notify_all();
    QVERIFY(entered);
    const auto before = std::chrono::steady_clock::now();
    transmitter.requestStop();
    const bool prompt = std::chrono::steady_clock::now() - before < std::chrono::milliseconds(100);
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    {
        std::lock_guard lock(state->mutex);
        state->release = true;
    }
    state->condition.notify_all();
    QVERIFY(prompt);
    QTRY_COMPARE(transmitter.snapshot().state, logger::RttyFskLineState::Error);
    QVERIFY(transmitter.snapshot().error.find("timing deadline missed") != std::string::npos);
    QVERIFY(lineWrites(state) == (std::vector<bool>{true, false, true}));
}

void RttyFskFrameTest::rejectsInvalidTiming()
{
    auto state = std::make_shared<LineState>();
    logger::RttyFskLineTransmitter transmitter(std::make_unique<TestLine>(state));
    std::string error;
    QVERIFY(!transmitter.start({}, "CQ", 0, std::chrono::milliseconds(1), error));
    QVERIFY(!error.empty());
    QVERIFY(!transmitter.start({}, "CQ", 100, std::chrono::milliseconds(5), error));
    QVERIFY(!error.empty());
    QVERIFY(!transmitter.start({}, "A@B", 45.45, std::chrono::milliseconds(1), error));
    QVERIFY(!error.empty());
    QVERIFY(lineWrites(state).empty());
    QCOMPARE(transmitter.snapshot().state, logger::RttyFskLineState::Stopped);
}

void RttyFskFrameTest::mapsSerialPolarity_data()
{
    QTest::addColumn<bool>("markAsserted");
    QTest::newRow("mark-deasserted") << false;
    QTest::newRow("mark-asserted") << true;
}

void RttyFskFrameTest::mapsSerialPolarity()
{
    QFETCH(bool, markAsserted);
    auto state = std::make_shared<SerialState>();
    logger::RttyFskSerialLine line(std::make_unique<TestSerialControl>(state), markAsserted);
    std::string error = "stale error";
    QVERIFY(line.setMark(true, error));
    QVERIFY(error.empty());
    QVERIFY(line.setMark(false, error));
    QVERIFY(serialWrites(state) == (std::vector<bool>{markAsserted, !markAsserted}));
    QVERIFY_EXCEPTION_THROWN(logger::RttyFskSerialLine(nullptr, true), std::invalid_argument);
}

void RttyFskFrameTest::serialLineReportsFailure()
{
    auto state = std::make_shared<SerialState>();
    state->failCall = 1;
    auto line = std::make_unique<logger::RttyFskSerialLine>(
        std::make_unique<TestSerialControl>(state), false);
    logger::RttyFskLineTransmitter transmitter(std::move(line));
    std::string error;
    QVERIFY(transmitter.prepare({}, "CQ", 45.45, std::chrono::milliseconds(10), error));
    QTRY_COMPARE(transmitter.snapshot().state, logger::RttyFskLineState::Error);
    QVERIFY(!transmitter.start(error));
    QVERIFY(transmitter.snapshot().error.find("test serial failure") != std::string::npos);
    QVERIFY(serialWrites(state) == (std::vector<bool>{false}));
}

void RttyFskFrameTest::rejectsInvalidNativeSerialHandle()
{
    std::string error;
    QVERIFY(!logger::makeRttyFskNativeSerialControl(-1, logger::RttyFskSerialPin::Dtr, error));
    QVERIFY(!error.empty());
    QVERIFY(!logger::makeRttyFskNativeSerialControl(
        -1, static_cast<logger::RttyFskSerialPin>(-1), error));
    QVERIFY(error.find("pin") != std::string::npos);
#ifdef __linux__
    const int readOnly = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
    QVERIFY(readOnly >= 0);
    const auto readonlyPort = logger::makeRttyFskNativeSerialControl(
        readOnly, logger::RttyFskSerialPin::Dtr, error);
    const int readOnlyClosed = ::close(readOnly);
    QVERIFY(!readonlyPort);
    QVERIFY(error.find("not writable") != std::string::npos);
    QCOMPARE(readOnlyClosed, 0);
    const int fd = ::open("/dev/null", O_RDWR | O_CLOEXEC);
    QVERIFY(fd >= 0);
    const auto port = logger::makeRttyFskNativeSerialControl(fd, logger::RttyFskSerialPin::Rts, error);
    const bool stillOpen = ::fcntl(fd, F_GETFD) >= 0;
    const int closed = ::close(fd);
    QVERIFY(!port);
    QVERIFY(!error.empty());
    QVERIFY(stillOpen);
    QCOMPARE(closed, 0);
#endif
}

void RttyFskFrameTest::rejectsSerialRtsFlowControl()
{
#ifdef __linux__
    int master = -1;
    int slave = -1;
    QVERIFY(::openpty(&master, &slave, nullptr, nullptr, nullptr) == 0);
    struct CloseHandles {
        int master;
        int slave;
        ~CloseHandles() { ::close(master); ::close(slave); }
    } handles{master, slave};
    termios options{};
    QVERIFY(::tcgetattr(slave, &options) == 0);
    options.c_cflag |= CRTSCTS;
    QVERIFY(::tcsetattr(slave, TCSANOW, &options) == 0);
    std::string error;
    QVERIFY(!logger::makeRttyFskNativeSerialControl(slave, logger::RttyFskSerialPin::Rts, error));
    QVERIFY(error.find("hardware flow control") != std::string::npos);
    termios after{};
    QVERIFY(::tcgetattr(slave, &after) == 0);
    QVERIFY(after.c_cflag & CRTSCTS);
#else
    QSKIP("Linux pseudo-terminal test");
#endif
}

QTEST_APPLESS_MAIN(RttyFskFrameTest)
#include "test_rtty_fsk_frame.moc"
