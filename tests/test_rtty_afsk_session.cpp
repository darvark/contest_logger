// SPDX-License-Identifier: GPL-3.0-only
#include "logger/rtty/rtty_afsk_session.h"
#include "logger/serial/rtty_fsk_serial_port.h"
#include "logger/serial/rtty_fsk_uart_port.h"

#include <QSignalSpy>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QtTest>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

namespace {

qint64 nowMicroseconds()
{
    return std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

struct TestState {
    QTemporaryDir safetyDirectory;
    std::mutex mutex;
    std::vector<std::string> events;
    QString mode = QStringLiteral("LSB");
    qint64 frequency = 14080000;
    std::atomic<bool> ignoreMode{false};
    std::atomic<bool> blockMode{false};
    std::atomic<bool> enteredMode{false};
    std::atomic<bool> blockOn{false};
    std::atomic<bool> enteredOn{false};
    std::atomic<bool> blockTune{false};
    std::atomic<bool> enteredTune{false};
    std::atomic<bool> blockWrite{false};
    std::atomic<bool> enteredWrite{false};
    std::atomic<bool> blockOpen{false};
    std::atomic<bool> enteredOpen{false};
    std::atomic<bool> failOpen{false};
    std::atomic<bool> failWrite{false};
    std::atomic<bool> onAcknowledged{false};
    std::atomic<bool> audioBeforePtt{false};
    std::atomic<int> starts{0};
    std::atomic<int> writes{0};
    std::atomic<int> drains{0};
    std::atomic<int> offs{0};
    std::atomic<qint64> onTime{0};
    std::atomic<qint64> audioStartTime{0};
    std::atomic<qint64> drainTime{0};
    std::atomic<qint64> lastFskWriteTime{0};
    std::atomic<qint64> offTime{0};
    std::atomic<logger::RadioCommandOutcome> offOutcome{logger::RadioCommandOutcome::Acknowledged};
};

std::unique_ptr<logger::RttyTxSafetyGuard> makeSafety(const std::shared_ptr<TestState> &state)
{
    if (!state->safetyDirectory.isValid()) throw std::runtime_error("Cannot create safety test directory");
    auto guard = std::make_unique<logger::RttyTxSafetyGuard>(state->safetyDirectory.path());
    QString error;
    if (!guard->acknowledgePhysicalSafety(error)) throw std::runtime_error(error.toStdString());
    return guard;
}

class TestRadio final : public logger::RadioWorker::Backend {
public:
    explicit TestRadio(std::shared_ptr<TestState> state) : m_state(std::move(state)) {}
    bool open(const logger::RadioConfig &, QString *) override { return true; }
    void close() override {}
    bool read(logger::RadioSnapshot &snapshot, QString *) override
    {
        std::lock_guard lock(m_state->mutex);
        snapshot.frequencyHz = m_state->frequency;
        snapshot.mode = m_state->mode;
        snapshot.vfos = {{QStringLiteral("A"), 0, m_state->frequency,
                          m_state->mode, logger::ConnectionState::Connected}};
        return true;
    }
    bool setFrequency(qint64 frequency, int, QString *) override
    {
        m_state->enteredTune = true;
        while (m_state->blockTune) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        std::lock_guard lock(m_state->mutex);
        m_state->frequency = frequency;
        return true;
    }
    bool setVfoFocus(int, QString *) override { return true; }
    bool setMode(logger::RadioMode mode, int, QString *) override
    {
        {
            std::lock_guard lock(m_state->mutex);
            m_state->events.push_back("mode");
        }
        m_state->enteredMode = true;
        while (m_state->blockMode) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        if (!m_state->ignoreMode) {
            std::lock_guard lock(m_state->mutex);
            switch (mode) {
            case logger::RadioMode::Usb: m_state->mode = QStringLiteral("USB"); break;
            case logger::RadioMode::Rtty: m_state->mode = QStringLiteral("RTTY"); break;
            case logger::RadioMode::RttyReverse: m_state->mode = QStringLiteral("RTTYR"); break;
            default: m_state->mode = QStringLiteral("LSB"); break;
            }
        }
        return true;
    }
    logger::RadioCommandOutcome setPtt(bool on, QString *error) override
    {
        {
            std::lock_guard lock(m_state->mutex);
            m_state->events.push_back(on ? "on" : "off");
        }
        if (on) {
            m_state->enteredOn = true;
            while (m_state->blockOn) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            m_state->onTime = nowMicroseconds();
            m_state->onAcknowledged = true;
            return logger::RadioCommandOutcome::Acknowledged;
        }
        ++m_state->offs;
        m_state->offTime = nowMicroseconds();
        const auto outcome = m_state->offOutcome.load();
        if (outcome != logger::RadioCommandOutcome::Acknowledged)
            *error = QStringLiteral("fake PTT OFF failure");
        return outcome;
    }
private:
    std::shared_ptr<TestState> m_state;
};

class TestOutput final : public logger::RttyAudioOutput {
public:
    explicit TestOutput(std::shared_ptr<TestState> state) : m_state(std::move(state)) {}
    bool open(const logger::RttyAudioOutputConfig &, double &latency, std::string &error) override
    {
        m_state->enteredOpen = true;
        while (m_state->blockOpen) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        if (m_state->failOpen) {
            error = "fake open failure";
            return false;
        }
        latency = 0.02;
        return true;
    }
    bool start(std::string &) override
    {
        ++m_state->starts;
        m_state->audioStartTime = nowMicroseconds();
        if (!m_state->onAcknowledged) m_state->audioBeforePtt = true;
        return true;
    }
    bool write(const float *, std::size_t, std::string &error) override
    {
        ++m_state->writes;
        m_state->enteredWrite = true;
        while (m_state->blockWrite) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        if (m_state->failWrite) {
            error = "fake write failure";
            return false;
        }
        return true;
    }
    std::string drain() override
    {
        ++m_state->drains;
        m_state->drainTime = nowMicroseconds();
        return {};
    }
    std::string abort() override { return {}; }
    std::string close() override { return {}; }
private:
    std::shared_ptr<TestState> m_state;
};

class TestFskLine final : public logger::RttyFskLine {
public:
    explicit TestFskLine(std::shared_ptr<TestState> state) : m_state(std::move(state)) {}
    bool setMark(bool mark, std::string &error) override
    {
        const int call = ++m_state->writes;
        if (call > 1) {
            m_state->enteredWrite = true;
            if (!m_state->onAcknowledged) m_state->audioBeforePtt = true;
            if (call == 2) m_state->audioStartTime = nowMicroseconds();
            while (m_state->blockWrite) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            if (m_state->failWrite) {
                error = "fake FSK line failure";
                return false;
            }
        }
        m_state->lastFskWriteTime = nowMicroseconds();
        std::lock_guard lock(m_state->mutex);
        m_state->events.push_back(mark ? "mark" : "space");
        return true;
    }
private:
    std::shared_ptr<TestState> m_state;
};

class TestFskUart final : public logger::RttyFskUartPort {
public:
    explicit TestFskUart(std::shared_ptr<TestState> state) : m_state(std::move(state)) {}
    bool writeCode(std::uint8_t, std::string &error) override
    {
        ++m_state->writes;
        m_state->enteredWrite = true;
        if (!m_state->onAcknowledged) m_state->audioBeforePtt = true;
        if (m_state->writes == 1) m_state->audioStartTime = nowMicroseconds();
        m_state->lastFskWriteTime = nowMicroseconds();
        if (m_state->failWrite) { error = "fake UART failure"; return false; }
        return true;
    }
    bool queued(std::size_t &bytes, std::string &) override { bytes = 0; return true; }
    std::string close() override { return {}; }
private:
    std::shared_ptr<TestState> m_state;
};

struct Unblock {
    std::shared_ptr<TestState> state;
    ~Unblock()
    {
        state->blockOn = false;
        state->blockWrite = false;
        state->blockOpen = false;
        state->blockMode = false;
        state->blockTune = false;
    }
};

logger::RttyAfskSessionConfig sessionConfig()
{
    logger::RttyAfskSessionConfig config;
    config.leadMs = 20;
    config.tailMs = 20;
    config.commandTimeoutMs = 1000;
    config.maxPttMs = 5000;
    return config;
}

void connectRadio(logger::RadioController &radio)
{
    logger::RadioConfig config;
    config.enableCatPtt = true;
    radio.connectRadio(config);
}

void simulateFrequencyChange(const std::shared_ptr<TestState> &state,
                             logger::RadioController &radio, const QSignalSpy &snapshots)
{
    {
        std::lock_guard lock(state->mutex);
        state->frequency = 14081000;
    }
    auto snapshot = qvariant_cast<logger::RadioSnapshot>(snapshots.last().first());
    snapshot.frequencyHz = 14081000;
    snapshot.vfos[0].frequencyHz = 14081000;
    radio.snapshotChanged(snapshot);
}

} // namespace

class RttyAfskSessionTest final : public QObject {
    Q_OBJECT
private slots:
    void safetyGuardFailsClosed();
    void safetyGuardSurvivesProcessExit();
    void safetyGuardPersistsUncertainSession();
    void sessionRejectsUninitializedSafety();
    void startsWhenCreatedAfterRadioConnect();
    void rejectsStartAfterDisconnectRequested();
    void operatorGateBlocksLegacyUntilSettled();
    void operatorGateLatchesUncertainCleanup();
    void operatorGateRejectsPriorLegacyUse();
    void operatorGateLatchesMissingSafetyState();
    void operatorGateRejectsParallelSession();
    void operatorGateLatchesDestroyedSession();
    void sessionRejectsFailedSafetyCommit();
    void sessionKeepsUnsafeStateIfReservationIsLost();
    void destroyingSessionKeepsSafetyBlocked();
    void ignoresOtherClientsReplies();
    void arbitratesControllerAndHonorsEmergencyOff();
    void waitsForInFlightRadioCommands();
    void timesOutInFlightRadioCommand();
    void externalOffCancelsInFlightOn();
    void rejectsSecondSessionOnSameController();
    void rejectsAlreadyKeyedRadio();
    void detectsEarlierInFlightTune();
    void sequencesModePttAndAudio();
    void streamsDiddleUntilFinished();
    void limitsDiddlePttTime();
    void abortDoesNotWaitForAudio();
    void cancelsBlockedPttOn();
    void rejectsUnverifiedRadioMode();
    void rejectsChangedFrequency();
    void blocksAfterPttOffFailure();
    void rejectsFrequencyChangeDuringPreparation();
    void retriesAudioPreparationFailure();
    void blocksAfterAudioWriteFailure();
    void timesOutBlockedPtt();
    void cancelsBlockedModeChange();
    void enforcesPttTimeLimit();
    void rejectsInsufficientPttBudget();
    void sequencesFskWithRadio();
    void abortsFskDuringBlockedLine();
    void rejectsInvalidFskModeAndOutput();
    void blocksAfterFskLineFailure();
    void abortsFskWhileOpeningPort();
    void rejectsUnconfirmedFskPort();
    void arbitratesFskAgainstAfskAndTimesOut();
    void sequencesUartWithRadio_data();
    void sequencesUartWithRadio();
    void rejectsUnconfirmedUart();
    void streamsFskDiddle_data();
    void streamsFskDiddle();
    void limitsFskDiddlePtt_data();
    void limitsFskDiddlePtt();
};

void RttyAfskSessionTest::streamsFskDiddle_data()
{
    QTest::addColumn<bool>("uart");
    QTest::newRow("line") << false;
    QTest::newRow("uart") << true;
}

void RttyAfskSessionTest::streamsFskDiddle()
{
    QFETCH(bool, uart);
    auto state = std::make_shared<TestState>();
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    std::unique_ptr<logger::RttyTxSession> session;
    if (uart) {
        logger::RttyFskUartTransmitter::PortFactory factory =
            [state](double, double, std::string &) { return std::make_unique<TestFskUart>(state); };
        session = std::make_unique<logger::RttyTxSession>(radio, makeSafety(state), std::move(factory));
    } else {
        session = std::make_unique<logger::RttyTxSession>(
            radio, makeSafety(state), std::make_unique<TestFskLine>(state));
    }
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    logger::RttyFskSessionConfig config;
    config.frame.preambleLetters = 0;
    config.baud = 75;
    config.maxLateness = std::chrono::milliseconds(6);
    config.leadMs = config.tailMs = 20;
    config.maxPttMs = 5000;
    QString error, accepted;
    QVERIFY2(session->beginFskDiddle(config, {}, error), qPrintable(error));
    QTRY_VERIFY_WITH_TIMEOUT(state->enteredWrite.load(), 3000);
    QVERIFY2(session->appendDiddleText("e", accepted, error), qPrintable(error));
    QCOMPARE(accepted, QStringLiteral("E"));
    QVERIFY2(session->finishDiddle(error), qPrintable(error));
    QVERIFY(!session->appendDiddleText("X", accepted, error));
    QTRY_COMPARE_WITH_TIMEOUT(session->snapshot().state, logger::RttyTxSessionState::Finished, 4000);
    QVERIFY2(session->beginFsk(config, "1", error), qPrintable(error));
    QTRY_COMPARE_WITH_TIMEOUT(session->snapshot().state, logger::RttyTxSessionState::Finished, 4000);
    const auto outputText = session->takeOutputText();
    QCOMPARE(outputText.text, std::string("E1"));
    QCOMPARE(outputText.droppedCharacters, std::size_t(0));
    QVERIFY(session->takeOutputText().text.empty());
    QVERIFY(!state->audioBeforePtt);
    QCOMPARE(state->offs.load(), 2);
    QVERIFY(state->offTime.load() - state->lastFskWriteTime.load() >= 20000);
}

void RttyAfskSessionTest::limitsFskDiddlePtt_data()
{
    streamsFskDiddle_data();
}

void RttyAfskSessionTest::limitsFskDiddlePtt()
{
    QFETCH(bool, uart);
    auto state = std::make_shared<TestState>();
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    std::unique_ptr<logger::RttyTxSession> session;
    if (uart) {
        logger::RttyFskUartTransmitter::PortFactory factory =
            [state](double, double, std::string &) { return std::make_unique<TestFskUart>(state); };
        session = std::make_unique<logger::RttyTxSession>(radio, makeSafety(state), std::move(factory));
    } else {
        session = std::make_unique<logger::RttyTxSession>(
            radio, makeSafety(state), std::make_unique<TestFskLine>(state));
    }
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    logger::RttyFskSessionConfig config;
    config.baud = 75;
    config.maxLateness = std::chrono::milliseconds(6);
    config.leadMs = config.tailMs = 20;
    config.maxPttMs = 300;
    QString error;
    QVERIFY2(session->beginFskDiddle(config, {}, error), qPrintable(error));
    QTRY_COMPARE_WITH_TIMEOUT(session->snapshot().state,
                              logger::RttyTxSessionState::RecoveryRequired, 3000);
    QCOMPARE(state->offs.load(), 1);
    QVERIFY(session->snapshot().error.contains(QStringLiteral("time limit")));
    QVERIFY(!session->beginFskDiddle(config, {}, error));
}

void RttyAfskSessionTest::rejectsUnconfirmedUart()
{
    logger::RttyFskUartPortConfig config;
    auto factory = logger::makeRttyFskUartPortFactory(config);
    std::string error;
    QVERIFY(!factory(45.45, 1.5, error));
    QVERIFY(!error.empty());
    config.confirmedNoPttWiring = true;
    factory = logger::makeRttyFskUartPortFactory(config);
    QVERIFY(!factory(45.45, 1.5, error));
    QVERIFY(!error.empty());
}

void RttyAfskSessionTest::sequencesUartWithRadio_data()
{
    QTest::addColumn<bool>("fail");
    QTest::newRow("normal") << false;
    QTest::newRow("uncertain-write") << true;
}

void RttyAfskSessionTest::sequencesUartWithRadio()
{
    QFETCH(bool, fail);
    auto state = std::make_shared<TestState>();
    state->failWrite = fail;
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    logger::RttyFskUartTransmitter::PortFactory factory =
        [state](double, double, std::string &) { return std::make_unique<TestFskUart>(state); };
    logger::RttyTxSession session(radio, makeSafety(state), std::move(factory));
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    logger::RttyFskSessionConfig config;
    config.frame.preambleLetters = 0;
    config.baud = 100;
    config.leadMs = 20;
    config.tailMs = 20;
    config.maxPttMs = 5000;
    QString error;
    QVERIFY2(session.beginFsk(config, "E", error), qPrintable(error));
    QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state,
        fail ? logger::RttyTxSessionState::RecoveryRequired : logger::RttyTxSessionState::Finished, 4000);
    QVERIFY(!state->audioBeforePtt);
    QCOMPARE(state->offs.load(), 1);
    QVERIFY(state->audioStartTime.load() - state->onTime.load() >= 20000);
    if (!fail)
        QVERIFY(state->offTime.load() - state->lastFskWriteTime.load() >= 100000);
    else
        QVERIFY(session.snapshot().error.contains(QStringLiteral("UART")));
}

void RttyAfskSessionTest::safetyGuardFailsClosed()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    logger::RttyTxSafetyGuard first(directory.path());
    QString error;
    QVERIFY(!first.acquire(error));
    QVERIFY(!error.isEmpty());
    QVERIFY(first.acknowledgePhysicalSafety(error));
    QVERIFY(first.acquire(error));
    {
        logger::RttyTxSafetyGuard second(directory.path());
        QVERIFY(!second.acquire(error));
        QVERIFY(!second.acknowledgePhysicalSafety(error));
        QVERIFY(first.finishClean(error));
        QVERIFY(second.acquire(error));
    }
    QVERIFY(!first.acquire(error));
    QVERIFY(first.acknowledgePhysicalSafety(error));
    QVERIFY(first.acquire(error));
    QVERIFY(first.finishClean(error));

    QFile file(directory.filePath(QStringLiteral("rtty-tx-safety.state")));
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(file.write("RTTY-TX-CLEAN-1\ncorrupt"), qint64(23));
    file.close();
    QVERIFY(!first.acquire(error));
    QVERIFY(!error.isEmpty());

    QTemporaryDir failedDirectory;
    QVERIFY(failedDirectory.isValid());
    {
        logger::RttyTxSafetyGuard held(failedDirectory.path());
        logger::RttyTxSafetyGuard other(failedDirectory.path());
        QVERIFY(held.acknowledgePhysicalSafety(error));
        QVERIFY(held.acquire(error));
        const auto statePath = failedDirectory.filePath(QStringLiteral("rtty-tx-safety.state"));
        QVERIFY(QFile::remove(statePath));
        QVERIFY(QDir().mkdir(statePath));
        QVERIFY(!held.finishClean(error));
        QVERIFY(!error.isEmpty());
        QVERIFY(!other.acknowledgePhysicalSafety(error));
    }
    logger::RttyTxSafetyGuard other(failedDirectory.path());
    QVERIFY(!other.acquire(error));
}

void RttyAfskSessionTest::safetyGuardSurvivesProcessExit()
{
    const QString childDirectory = qEnvironmentVariable("LOGGER_RTTY_GUARD_TEST_DIR");
    if (!childDirectory.isEmpty()) {
        logger::RttyTxSafetyGuard guard(childDirectory);
        QString error;
        std::_Exit(guard.acquire(error) ? 0 : 1);
    }
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    logger::RttyTxSafetyGuard guard(directory.path());
    QString error;
    QVERIFY(guard.acknowledgePhysicalSafety(error));
    QProcess child;
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("LOGGER_RTTY_GUARD_TEST_DIR"), directory.path());
    child.setProcessEnvironment(environment);
    child.start(QCoreApplication::applicationFilePath(),
                {QStringLiteral("safetyGuardSurvivesProcessExit")});
    QVERIFY(child.waitForFinished(10000));
    QCOMPARE(child.exitStatus(), QProcess::NormalExit);
    QCOMPARE(child.exitCode(), 0);
    QVERIFY(!guard.acquire(error));
    QVERIFY(!error.isEmpty());
    QVERIFY(guard.acknowledgePhysicalSafety(error));
    QVERIFY(guard.acquire(error));
    QVERIFY(guard.finishClean(error));
}

void RttyAfskSessionTest::safetyGuardPersistsUncertainSession()
{
    auto state = std::make_shared<TestState>();
    state->blockOn = true;
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    logger::RttyTxSafetyGuard other(state->safetyDirectory.path());
    QString error;
    {
        logger::RttyAfskSession session(radio, makeSafety(state), std::make_unique<TestOutput>(state));
        Unblock unblock{state};
        QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
        connectRadio(radio);
        QTRY_VERIFY(!snapshots.isEmpty()
            && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
                == logger::ConnectionState::Connected);
        QVERIFY(session.begin(sessionConfig(), "CQ", error));
        QTRY_VERIFY_WITH_TIMEOUT(state->enteredOn.load(), 3000);
        QVERIFY(!other.acquire(error));
        session.abort();
        state->blockOn = false;
        QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state,
                                  logger::RttyAfskSessionState::RecoveryRequired, 3000);
        QVERIFY(!other.acknowledgePhysicalSafety(error));
    }
    QVERIFY(!other.acquire(error));
    QVERIFY(other.acknowledgePhysicalSafety(error));
    QVERIFY(other.acquire(error));
    QVERIFY(other.finishClean(error));
}

void RttyAfskSessionTest::operatorGateBlocksLegacyUntilSettled()
{
    auto state = std::make_shared<TestState>();
    state->blockWrite = true;
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    connectRadio(radio);
    QTRY_VERIFY_WITH_TIMEOUT(radio.snapshot().state == logger::ConnectionState::Connected, 2000);
    logger::RttyTxGate gate;
    logger::RttyTxSession session(radio, makeSafety(state), std::make_unique<TestOutput>(state));
    Unblock unblock{state};
    QString error;
    QVERIFY(session.setOperatorGate(gate, error));
    QVERIFY2(session.begin(sessionConfig(), "CQ", error), qPrintable(error));
    QTRY_VERIFY_WITH_TIMEOUT(state->enteredWrite.load(), 3000);
    QVERIFY(!gate.noteLegacyUse(error));
    QVERIFY(!error.isEmpty());
    session.abort();
    QVERIFY(!gate.noteLegacyUse(error));
    state->blockWrite = false;
    QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state, logger::RttyTxSessionState::Cancelled, 3000);
    QVERIFY2(gate.noteLegacyUse(error), qPrintable(error));
    QVERIFY(!session.begin(sessionConfig(), "CQ", error));
}

void RttyAfskSessionTest::operatorGateLatchesUncertainCleanup()
{
    auto state = std::make_shared<TestState>();
    state->blockOn = true;
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    connectRadio(radio);
    QTRY_VERIFY_WITH_TIMEOUT(radio.snapshot().state == logger::ConnectionState::Connected, 2000);
    logger::RttyTxGate gate;
    {
        logger::RttyTxSession session(radio, makeSafety(state), std::make_unique<TestOutput>(state));
        Unblock unblock{state};
        QString error;
        QVERIFY(session.setOperatorGate(gate, error));
        auto config = sessionConfig();
        config.commandTimeoutMs = 500;
        QVERIFY(session.begin(config, "CQ", error));
        QTRY_VERIFY_WITH_TIMEOUT(state->enteredOn.load(), 3000);
        session.abort();
        QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state,
                                  logger::RttyTxSessionState::RecoveryRequired, 3000);
        QVERIFY(!gate.noteLegacyUse(error));
        state->blockOn = false;
        QTRY_VERIFY_WITH_TIMEOUT(state->offs.load() > 0, 3000);
    }
    QString error;
    QVERIFY(!gate.noteLegacyUse(error));
    QVERIFY(!gate.acquireNative(42, error));
}

void RttyAfskSessionTest::operatorGateRejectsPriorLegacyUse()
{
    auto state = std::make_shared<TestState>();
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    connectRadio(radio);
    QTRY_VERIFY_WITH_TIMEOUT(radio.snapshot().state == logger::ConnectionState::Connected, 2000);
    logger::RttyTxGate gate;
    QString error;
    QVERIFY(gate.noteLegacyUse(error));
    logger::RttyTxSession session(radio, makeSafety(state), std::make_unique<TestOutput>(state));
    QVERIFY(session.setOperatorGate(gate, error));
    QVERIFY(!session.begin(sessionConfig(), "CQ", error));
    QVERIFY(!error.isEmpty());
    QCOMPARE(state->starts.load(), 0);
}

void RttyAfskSessionTest::operatorGateLatchesMissingSafetyState()
{
    auto state = std::make_shared<TestState>();
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    connectRadio(radio);
    QTRY_VERIFY_WITH_TIMEOUT(radio.snapshot().state == logger::ConnectionState::Connected, 2000);
    logger::RttyTxGate gate;
    auto guard = std::make_unique<logger::RttyTxSafetyGuard>(state->safetyDirectory.path());
    logger::RttyTxSession session(radio, std::move(guard), std::make_unique<TestOutput>(state));
    QString error;
    QVERIFY(session.setOperatorGate(gate, error));
    QVERIFY(!session.begin(sessionConfig(), "CQ", error));
    QVERIFY(!error.isEmpty());
    QCOMPARE(session.snapshot().state, logger::RttyTxSessionState::RecoveryRequired);
    QVERIFY(!gate.legacyAllowed(error));
    QVERIFY(!gate.acquireNative(42, error));
    QVERIFY(!state->enteredOpen);
    QVERIFY(!state->enteredMode);
}

void RttyAfskSessionTest::operatorGateRejectsParallelSession()
{
    auto firstState = std::make_shared<TestState>();
    auto secondState = std::make_shared<TestState>();
    firstState->blockWrite = true;
    logger::RadioController radio(nullptr, [firstState](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(firstState);
    });
    connectRadio(radio);
    QTRY_VERIFY_WITH_TIMEOUT(radio.snapshot().state == logger::ConnectionState::Connected, 2000);
    logger::RttyTxGate gate;
    logger::RttyTxSession first(radio, makeSafety(firstState), std::make_unique<TestOutput>(firstState));
    logger::RttyTxSession second(radio, makeSafety(secondState), std::make_unique<TestOutput>(secondState));
    Unblock unblock{firstState};
    QString error;
    QVERIFY(first.setOperatorGate(gate, error));
    QVERIFY(second.setOperatorGate(gate, error));
    QVERIFY(first.begin(sessionConfig(), "CQ", error));
    QTRY_VERIFY_WITH_TIMEOUT(firstState->enteredWrite.load(), 3000);
    QVERIFY(!second.begin(sessionConfig(), "CQ", error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!secondState->enteredOpen);
    first.abort();
    firstState->blockWrite = false;
    QTRY_COMPARE_WITH_TIMEOUT(first.snapshot().state, logger::RttyTxSessionState::Cancelled, 3000);
    QVERIFY2(second.begin(sessionConfig(), "CQ", error), qPrintable(error));
    QTRY_COMPARE_WITH_TIMEOUT(second.snapshot().state, logger::RttyTxSessionState::Finished, 4000);
}

void RttyAfskSessionTest::operatorGateLatchesDestroyedSession()
{
    auto state = std::make_shared<TestState>();
    state->blockOn = true;
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    Unblock unblock{state};
    connectRadio(radio);
    QTRY_VERIFY_WITH_TIMEOUT(radio.snapshot().state == logger::ConnectionState::Connected, 2000);
    logger::RttyTxGate gate;
    QString error;
    {
        logger::RttyTxSession session(radio, makeSafety(state), std::make_unique<TestOutput>(state));
        QVERIFY(session.setOperatorGate(gate, error));
        QVERIFY(session.begin(sessionConfig(), "CQ", error));
        QTRY_VERIFY_WITH_TIMEOUT(state->enteredOn.load(), 3000);
    }
    QVERIFY(!gate.legacyAllowed(error));
    QVERIFY(!gate.acquireNative(42, error));
    state->blockOn = false;
    QTRY_VERIFY_WITH_TIMEOUT(state->offs.load() > 0, 3000);
    QVERIFY(!gate.legacyAllowed(error));
}

void RttyAfskSessionTest::startsWhenCreatedAfterRadioConnect()
{
    auto state = std::make_shared<TestState>();
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    connectRadio(radio);
    QTRY_VERIFY_WITH_TIMEOUT(radio.snapshot().state == logger::ConnectionState::Connected, 2000);
    logger::RttyAfskSession session(radio, makeSafety(state), std::make_unique<TestOutput>(state));
    QString error;
    QVERIFY2(session.begin(sessionConfig(), "CQ", error), qPrintable(error));
    QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state,
                              logger::RttyAfskSessionState::Finished, 4000);
}

void RttyAfskSessionTest::rejectsStartAfterDisconnectRequested()
{
    auto state = std::make_shared<TestState>();
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    logger::RttyTxSession session(radio, makeSafety(state), std::make_unique<TestOutput>(state));
    connectRadio(radio);
    QTRY_VERIFY_WITH_TIMEOUT(radio.snapshot().state == logger::ConnectionState::Connected, 2000);
    radio.disconnectRadio();
    QString error;
    QVERIFY(!session.begin(sessionConfig(), "CQ", error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!state->enteredOpen);
    QVERIFY(!state->enteredMode);
}

void RttyAfskSessionTest::sessionRejectsUninitializedSafety()
{
    auto state = std::make_shared<TestState>();
    state->blockOn = true;
    QVERIFY(state->safetyDirectory.isValid());
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    auto guard = std::make_unique<logger::RttyTxSafetyGuard>(state->safetyDirectory.path());
    logger::RttyAfskSession session(radio, std::move(guard), std::make_unique<TestOutput>(state));
    Unblock unblock{state};
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    QSignalSpy results(&radio, &logger::RadioController::pttCompleted);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    radio.setPtt(900, true);
    QTRY_VERIFY_WITH_TIMEOUT(state->enteredOn.load(), 1000);
    QString error;
    QVERIFY(!session.begin(sessionConfig(), "CQ", error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!state->enteredOpen);
    QVERIFY(!state->enteredMode);
    QCOMPARE(state->starts.load(), 0);
    state->blockOn = false;
    QTRY_COMPARE_WITH_TIMEOUT(results.size(), 1, 1000);
    QCOMPARE(qvariant_cast<logger::RadioPttResult>(results.first().first()).outcome,
             logger::RadioCommandOutcome::Acknowledged);
    radio.setPtt(901, false);
    QTRY_VERIFY_WITH_TIMEOUT(state->offs.load() > 0, 1000);
}

void RttyAfskSessionTest::sessionRejectsFailedSafetyCommit()
{
    auto state = std::make_shared<TestState>();
    state->blockWrite = true;
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    logger::RttyAfskSession session(radio, makeSafety(state), std::make_unique<TestOutput>(state));
    Unblock unblock{state};
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    QString error;
    QVERIFY(session.begin(sessionConfig(), "CQ", error));
    QTRY_VERIFY_WITH_TIMEOUT(state->enteredWrite.load(), 3000);
    const auto path = state->safetyDirectory.filePath(QStringLiteral("rtty-tx-safety.state"));
    QVERIFY(QFile::remove(path));
    QVERIFY(QDir().mkdir(path));
    state->blockWrite = false;
    QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state,
                              logger::RttyAfskSessionState::RecoveryRequired, 4000);
    QVERIFY(session.snapshot().error.contains(QStringLiteral("safety state")));
    QSignalSpy rejected(&radio, &logger::RadioController::controlRejected);
    radio.setFrequency(14081000);
    QCOMPARE(rejected.size(), 1);
    logger::RttyTxSafetyGuard other(state->safetyDirectory.path());
    QVERIFY(!other.acknowledgePhysicalSafety(error));
}

void RttyAfskSessionTest::sessionKeepsUnsafeStateIfReservationIsLost()
{
    auto state = std::make_shared<TestState>();
    state->blockWrite = true;
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    Unblock unblock{state};
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    QSignalSpy modes(&radio, &logger::RadioController::modeRequested);
    QString error;
    {
        logger::RttyAfskSession session(radio, makeSafety(state), std::make_unique<TestOutput>(state));
        connectRadio(radio);
        QTRY_VERIFY(!snapshots.isEmpty()
            && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
                == logger::ConnectionState::Connected);
        QVERIFY(session.begin(sessionConfig(), "CQ", error));
        QTRY_VERIFY_WITH_TIMEOUT(state->enteredWrite.load(), 3000);
        QCOMPARE(modes.size(), 1);
        QVERIFY(radio.releaseTx(modes.first().at(4).toULongLong(), error));
        state->blockWrite = false;
        QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state,
                                  logger::RttyAfskSessionState::RecoveryRequired, 4000);
        QVERIFY(!session.snapshot().error.isEmpty());
    }
    logger::RttyTxSafetyGuard other(state->safetyDirectory.path());
    QVERIFY(!other.acquire(error));
}

void RttyAfskSessionTest::destroyingSessionKeepsSafetyBlocked()
{
    auto state = std::make_shared<TestState>();
    state->blockOn = true;
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    Unblock unblock{state};
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    QString error;
    {
        logger::RttyAfskSession session(radio, makeSafety(state), std::make_unique<TestOutput>(state));
        connectRadio(radio);
        QTRY_VERIFY(!snapshots.isEmpty()
            && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
                == logger::ConnectionState::Connected);
        QVERIFY(session.begin(sessionConfig(), "CQ", error));
        QTRY_VERIFY_WITH_TIMEOUT(state->enteredOn.load(), 3000);
    }
    logger::RttyTxSafetyGuard other(state->safetyDirectory.path());
    QVERIFY(!other.acquire(error));
    state->blockOn = false;
    QTRY_VERIFY_WITH_TIMEOUT(state->offs.load() > 0, 1000);
    QVERIFY(!other.acquire(error));
}

void RttyAfskSessionTest::ignoresOtherClientsReplies()
{
    auto state = std::make_shared<TestState>();
    state->blockMode = true;
    state->blockOn = true;
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    logger::RttyAfskSession session(radio, makeSafety(state), std::make_unique<TestOutput>(state));
    Unblock unblock{state};
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    QSignalSpy modes(&radio, &logger::RadioController::modeRequested);
    QSignalSpy ptt(&radio, &logger::RadioController::pttRequested);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    QString error;
    QVERIFY(session.begin(sessionConfig(), "CQ", error));
    QTRY_VERIFY_WITH_TIMEOUT(state->enteredMode.load(), 3000);
    QCOMPARE(modes.size(), 1);
    const auto modeRequest = modes.first().at(0).toULongLong();
    const auto client = modes.first().at(4).toULongLong();
    QVERIFY(client != 0);
    radio.modeCompleted({modeRequest, 0, logger::RadioMode::Usb,
                         logger::RadioCommandOutcome::Acknowledged, {}, 0});
    radio.modeCompleted({modeRequest, 1, logger::RadioMode::Usb,
                         logger::RadioCommandOutcome::Acknowledged, {}, client});
    auto changed = qvariant_cast<logger::RadioSnapshot>(snapshots.last().first());
    changed.vfos[0].mode = QStringLiteral("USB");
    radio.snapshotChanged(changed);
    QTest::qWait(80);
    QCOMPARE(session.snapshot().state, logger::RttyAfskSessionState::SettingMode);
    QVERIFY(ptt.isEmpty());

    state->blockMode = false;
    QTRY_VERIFY_WITH_TIMEOUT(state->enteredOn.load(), 3000);
    QCOMPARE(ptt.size(), 1);
    const auto onRequest = ptt.first().at(0).toULongLong();
    QCOMPARE(ptt.first().at(3).toULongLong(), client);
    radio.pttCompleted({onRequest, true, logger::RadioCommandOutcome::Acknowledged, {}, 0});
    radio.pttCompleted({onRequest, false, logger::RadioCommandOutcome::Acknowledged, {}, client});
    QTest::qWait(80);
    QCOMPARE(session.snapshot().state, logger::RttyAfskSessionState::Keying);
    QCOMPARE(state->starts.load(), 0);
    state->blockOn = false;
    QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state, logger::RttyAfskSessionState::Finished, 4000);
}

void RttyAfskSessionTest::arbitratesControllerAndHonorsEmergencyOff()
{
    auto state = std::make_shared<TestState>();
    state->blockWrite = true;
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    logger::RttyAfskSession session(radio, makeSafety(state), std::make_unique<TestOutput>(state));
    Unblock unblock{state};
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    QSignalSpy rejected(&radio, &logger::RadioController::controlRejected);
    QSignalSpy modes(&radio, &logger::RadioController::modeCompleted);
    QSignalSpy ptt(&radio, &logger::RadioController::pttCompleted);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    QString error;
    QVERIFY(session.begin(sessionConfig(), "CQ", error));
    QTRY_VERIFY_WITH_TIMEOUT(state->enteredWrite.load(), 3000);
    radio.setFrequency(14081000);
    radio.setVfoFocus(1);
    radio.connectRadio({});
    radio.disconnectRadio();
    QCOMPARE(rejected.size(), 4);
    radio.setMode(100, logger::RadioMode::Lsb, 0);
    QCOMPARE(qvariant_cast<logger::RadioModeResult>(modes.last().first()).outcome,
             logger::RadioCommandOutcome::Rejected);
    radio.setPtt(101, true);
    QCOMPARE(qvariant_cast<logger::RadioPttResult>(ptt.last().first()).outcome,
             logger::RadioCommandOutcome::Rejected);
    radio.setPtt(102, false);
    QTRY_VERIFY_WITH_TIMEOUT(state->offs.load() > 0, 1000);
    state->blockWrite = false;
    QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state, logger::RttyAfskSessionState::Failed, 3000);
    QVERIFY(session.snapshot().error.contains(QStringLiteral("external PTT OFF")));
    radio.setFrequency(14081000);
    QTRY_VERIFY_WITH_TIMEOUT(qvariant_cast<logger::RadioSnapshot>(snapshots.last().first())
                                 .frequencyHz == 14081000, 3000);
}

void RttyAfskSessionTest::waitsForInFlightRadioCommands()
{
    auto state = std::make_shared<TestState>();
    state->blockOn = true;
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    logger::RttyAfskSession session(radio, makeSafety(state), std::make_unique<TestOutput>(state));
    Unblock unblock{state};
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    QSignalSpy ptt(&radio, &logger::RadioController::pttRequested);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    radio.setPtt(99, true);
    QTRY_VERIFY_WITH_TIMEOUT(state->enteredOn.load(), 1000);
    QString error;
    QVERIFY(session.begin(sessionConfig(), "CQ", error));
    QTest::qWait(100);
    QCOMPARE(session.snapshot().state, logger::RttyAfskSessionState::Preparing);
    QCOMPARE(ptt.size(), 1);
    QCOMPARE(state->starts.load(), 0);
    state->blockOn = false;
    QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state,
                              logger::RttyAfskSessionState::RecoveryRequired, 3000);
    QVERIFY(state->offs.load() > 0);
    QCOMPARE(ptt.size(), 1);
    QCOMPARE(state->starts.load(), 0);
}

void RttyAfskSessionTest::timesOutInFlightRadioCommand()
{
    auto state = std::make_shared<TestState>();
    state->blockOn = true;
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    logger::RttyAfskSession session(radio, makeSafety(state), std::make_unique<TestOutput>(state));
    Unblock unblock{state};
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    QSignalSpy rejected(&radio, &logger::RadioController::controlRejected);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    radio.setPtt(99, true);
    QTRY_VERIFY_WITH_TIMEOUT(state->enteredOn.load(), 1000);
    auto config = sessionConfig();
    config.commandTimeoutMs = 150;
    QString error;
    QVERIFY(session.begin(config, "CQ", error));
    QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state,
                              logger::RttyAfskSessionState::RecoveryRequired, 2000);
    QCOMPARE(state->starts.load(), 0);
    radio.setFrequency(14081000);
    QCOMPARE(rejected.size(), 1);
    logger::RttyTxSafetyGuard other(state->safetyDirectory.path());
    QVERIFY(!other.acknowledgePhysicalSafety(error));
    state->blockOn = false;
    QTRY_VERIFY_WITH_TIMEOUT(state->offs.load() > 0, 1000);
}

void RttyAfskSessionTest::externalOffCancelsInFlightOn()
{
    auto state = std::make_shared<TestState>();
    state->blockOn = true;
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    logger::RttyAfskSession session(radio, makeSafety(state), std::make_unique<TestOutput>(state));
    Unblock unblock{state};
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    QSignalSpy requests(&radio, &logger::RadioController::pttRequested);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    QString error;
    QVERIFY(session.begin(sessionConfig(), "CQ", error));
    QTRY_VERIFY_WITH_TIMEOUT(state->enteredOn.load(), 3000);
    radio.setPtt(900, false);
    QCOMPARE(requests.size(), 3);
    QVERIFY(!requests.at(1).at(1).toBool());
    QVERIFY(!requests.at(2).at(1).toBool());
    QCOMPARE(state->starts.load(), 0);
    state->blockOn = false;
    QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state,
                              logger::RttyAfskSessionState::RecoveryRequired, 3000);
    QVERIFY(state->offs.load() > 0);
    QCOMPARE(state->starts.load(), 0);
}

void RttyAfskSessionTest::rejectsSecondSessionOnSameController()
{
    auto state = std::make_shared<TestState>();
    auto secondSafety = std::make_shared<TestState>();
    state->blockWrite = true;
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    logger::RttyAfskSession first(radio, makeSafety(state), std::make_unique<TestOutput>(state));
    logger::RttyAfskSession second(radio, makeSafety(secondSafety), std::make_unique<TestOutput>(state));
    Unblock unblock{state};
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    QString error;
    QVERIFY(first.begin(sessionConfig(), "CQ", error));
    QTRY_VERIFY_WITH_TIMEOUT(state->enteredWrite.load(), 3000);
    QVERIFY(!second.begin(sessionConfig(), "CQ", error));
    QVERIFY(!error.isEmpty());
    state->blockWrite = false;
    QTRY_COMPARE_WITH_TIMEOUT(first.snapshot().state, logger::RttyAfskSessionState::Finished, 4000);
    QVERIFY2(second.begin(sessionConfig(), "CQ", error), qPrintable(error));
    QTRY_COMPARE_WITH_TIMEOUT(second.snapshot().state, logger::RttyAfskSessionState::Finished, 4000);
}

void RttyAfskSessionTest::rejectsAlreadyKeyedRadio()
{
    auto state = std::make_shared<TestState>();
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    logger::RttyAfskSession session(radio, makeSafety(state), std::make_unique<TestOutput>(state));
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    QSignalSpy results(&radio, &logger::RadioController::pttCompleted);
    QSignalSpy requests(&radio, &logger::RadioController::pttRequested);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    radio.setPtt(99, true);
    QTRY_COMPARE_WITH_TIMEOUT(results.size(), 1, 1000);
    QCOMPARE(qvariant_cast<logger::RadioPttResult>(results.first().first()).outcome,
             logger::RadioCommandOutcome::Acknowledged);
    QString error;
    QVERIFY(session.begin(sessionConfig(), "CQ", error));
    QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state,
                              logger::RttyAfskSessionState::RecoveryRequired, 3000);
    QCOMPARE(requests.size(), 1);
    QCOMPARE(state->starts.load(), 0);
    radio.setPtt(100, false);
    QTRY_VERIFY_WITH_TIMEOUT(state->offs.load() > 0, 1000);
}

void RttyAfskSessionTest::detectsEarlierInFlightTune()
{
    auto state = std::make_shared<TestState>();
    state->blockTune = true;
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    logger::RttyAfskSession session(radio, makeSafety(state), std::make_unique<TestOutput>(state));
    Unblock unblock{state};
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    radio.setFrequency(14081000);
    QTRY_VERIFY_WITH_TIMEOUT(state->enteredTune.load(), 1000);
    QString error;
    QVERIFY(session.begin(sessionConfig(), "CQ", error));
    QTest::qWait(100);
    QCOMPARE(state->starts.load(), 0);
    QVERIFY(!state->enteredOn);
    state->blockTune = false;
    QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state,
                              logger::RttyAfskSessionState::RecoveryRequired, 3000);
    QVERIFY(!state->enteredOn);
    QCOMPARE(state->starts.load(), 0);
}

void RttyAfskSessionTest::sequencesModePttAndAudio()
{
    auto state = std::make_shared<TestState>();
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    logger::RttyAfskSession session(radio, makeSafety(state), std::make_unique<TestOutput>(state));
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    QString error;
    QVERIFY2(session.begin(sessionConfig(), "cq test", error), qPrintable(error));
    QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state, logger::RttyAfskSessionState::Finished, 4000);
    QCOMPARE(session.snapshot().acceptedText, QStringLiteral("CQ TEST"));
    QCOMPARE(state->starts.load(), 1);
    QVERIFY(state->writes > 0);
    QCOMPARE(state->drains.load(), 1);
    QCOMPARE(state->offs.load(), 1);
    QVERIFY(!state->audioBeforePtt);
    QVERIFY(state->audioStartTime.load() - state->onTime.load() >= 20000);
    QVERIFY(state->offTime.load() - state->drainTime.load() >= 40000);
    logger::RttyTxSafetyGuard next(state->safetyDirectory.path());
    QVERIFY2(next.acquire(error), qPrintable(error));
    QVERIFY(next.finishClean(error));
    std::lock_guard lock(state->mutex);
    QVERIFY(state->events == (std::vector<std::string>{"mode", "on", "off"}));
}

void RttyAfskSessionTest::streamsDiddleUntilFinished()
{
    auto state = std::make_shared<TestState>();
    state->blockWrite = true;
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    logger::RttyAfskSession session(radio, makeSafety(state), std::make_unique<TestOutput>(state));
    Unblock unblock{state};
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    QString error;
    QString accepted;
    QVERIFY(!session.appendDiddleText("CQ", accepted, error));
    QVERIFY(!session.finishDiddle(error));
    QVERIFY2(session.beginDiddle(sessionConfig(), "", error), qPrintable(error));
    QVERIFY2(session.appendDiddleText("cq", accepted, error), qPrintable(error));
    QCOMPARE(accepted, QStringLiteral("CQ"));
    QTRY_VERIFY_WITH_TIMEOUT(state->enteredWrite.load(), 3000);
    QVERIFY2(session.appendDiddleText(" 123", accepted, error), qPrintable(error));
    QCOMPARE(accepted, QStringLiteral(" 123"));
    QVERIFY2(session.finishDiddle(error), qPrintable(error));
    QVERIFY(!session.appendDiddleText("X", accepted, error));
    QVERIFY(!error.isEmpty());
    QCOMPARE(state->offs.load(), 0);
    state->blockWrite = false;
    QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state, logger::RttyAfskSessionState::Finished, 4000);
    QCOMPARE(state->drains.load(), 1);
    QCOMPARE(state->offs.load(), 1);
    QVERIFY(!state->audioBeforePtt);
    QVERIFY(state->offTime.load() - state->drainTime.load() >= 40000);
    QVERIFY2(session.beginDiddle(sessionConfig(), "test", error), qPrintable(error));
    QCOMPARE(session.snapshot().acceptedText, QStringLiteral("TEST"));
    QVERIFY2(session.finishDiddle(error), qPrintable(error));
    QVERIFY(!session.appendDiddleText("X", accepted, error));
    QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state, logger::RttyAfskSessionState::Finished, 4000);
    QCOMPARE(state->drains.load(), 2);
    QCOMPARE(state->offs.load(), 2);
    logger::RttyTxSafetyGuard next(state->safetyDirectory.path());
    QVERIFY2(next.acquire(error), qPrintable(error));
    QVERIFY(next.finishClean(error));
}

void RttyAfskSessionTest::limitsDiddlePttTime()
{
    auto state = std::make_shared<TestState>();
    state->blockWrite = true;
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    logger::RttyAfskSession session(radio, makeSafety(state), std::make_unique<TestOutput>(state));
    Unblock unblock{state};
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    auto config = sessionConfig();
    config.maxPttMs = 180;
    QString error;
    QVERIFY2(session.beginDiddle(config, "", error), qPrintable(error));
    QTRY_VERIFY_WITH_TIMEOUT(state->enteredWrite.load(), 1000);
    QTRY_VERIFY_WITH_TIMEOUT(state->offs.load() > 0, 1000);
    state->blockWrite = false;
    QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state,
                              logger::RttyAfskSessionState::RecoveryRequired, 3000);
    QVERIFY(session.snapshot().error.contains(QStringLiteral("time limit")));
    QString accepted;
    QVERIFY(!session.appendDiddleText("CQ", accepted, error));
}

void RttyAfskSessionTest::abortDoesNotWaitForAudio()
{
    auto state = std::make_shared<TestState>();
    state->blockWrite = true;
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    logger::RttyAfskSession session(radio, makeSafety(state), std::make_unique<TestOutput>(state));
    Unblock unblock{state};
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    QString error;
    QVERIFY(session.begin(sessionConfig(), "CQ", error));
    QTRY_VERIFY_WITH_TIMEOUT(state->enteredWrite.load(), 3000);
    const auto start = std::chrono::steady_clock::now();
    session.abort();
    QVERIFY(std::chrono::steady_clock::now() - start < std::chrono::milliseconds(100));
    QTRY_VERIFY_WITH_TIMEOUT(state->offs.load() > 0, 1000);
    QVERIFY(state->blockWrite);
    state->blockWrite = false;
    QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state, logger::RttyAfskSessionState::Cancelled, 3000);
}

void RttyAfskSessionTest::cancelsBlockedPttOn()
{
    auto state = std::make_shared<TestState>();
    state->blockOn = true;
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    logger::RttyAfskSession session(radio, makeSafety(state), std::make_unique<TestOutput>(state));
    Unblock unblock{state};
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    QSignalSpy requests(&radio, &logger::RadioController::pttRequested);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    QString error;
    QVERIFY(session.begin(sessionConfig(), "CQ", error));
    QTRY_VERIFY_WITH_TIMEOUT(state->enteredOn.load(), 3000);
    session.abort();
    QCOMPARE(requests.size(), 2);
    QVERIFY(!requests.at(1).at(1).toBool());
    QCOMPARE(state->starts.load(), 0);
    state->blockOn = false;
    QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state,
                              logger::RttyAfskSessionState::RecoveryRequired, 3000);
    QVERIFY(state->offs >= 1);
    QVERIFY(!session.snapshot().error.isEmpty());
    QVERIFY(!session.begin(sessionConfig(), "CQ", error));
    QCOMPARE(state->starts.load(), 0);
}

void RttyAfskSessionTest::rejectsUnverifiedRadioMode()
{
    auto state = std::make_shared<TestState>();
    state->ignoreMode = true;
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    logger::RttyAfskSession session(radio, makeSafety(state), std::make_unique<TestOutput>(state));
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    QString error;
    QVERIFY(session.begin(sessionConfig(), "CQ", error));
    QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state,
                              logger::RttyAfskSessionState::RecoveryRequired, 3000);
    QVERIFY(!state->enteredOn);
    QCOMPARE(state->starts.load(), 0);
}

void RttyAfskSessionTest::rejectsChangedFrequency()
{
    auto state = std::make_shared<TestState>();
    state->blockWrite = true;
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    logger::RttyAfskSession session(radio, makeSafety(state), std::make_unique<TestOutput>(state));
    Unblock unblock{state};
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    QString error;
    QVERIFY(session.begin(sessionConfig(), "CQ", error));
    QTRY_VERIFY_WITH_TIMEOUT(state->enteredWrite.load(), 3000);
    simulateFrequencyChange(state, radio, snapshots);
    QTRY_VERIFY_WITH_TIMEOUT(state->offs.load() > 0, 2000);
    state->blockWrite = false;
    QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state,
                              logger::RttyAfskSessionState::RecoveryRequired, 3000);
    QVERIFY(session.snapshot().error.contains(QStringLiteral("frequency")));
}

void RttyAfskSessionTest::blocksAfterPttOffFailure()
{
    auto state = std::make_shared<TestState>();
    state->offOutcome = logger::RadioCommandOutcome::Unknown;
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    logger::RttyAfskSession session(radio, makeSafety(state), std::make_unique<TestOutput>(state));
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    QString error;
    QVERIFY(session.begin(sessionConfig(), "CQ", error));
    QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state,
                              logger::RttyAfskSessionState::RecoveryRequired, 4000);
    QVERIFY(session.snapshot().error.contains(QStringLiteral("OFF")));
    QVERIFY(!session.begin(sessionConfig(), "CQ", error));
}

void RttyAfskSessionTest::rejectsFrequencyChangeDuringPreparation()
{
    auto state = std::make_shared<TestState>();
    state->blockOpen = true;
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    logger::RttyAfskSession session(radio, makeSafety(state), std::make_unique<TestOutput>(state));
    Unblock unblock{state};
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    QString error;
    QVERIFY(session.begin(sessionConfig(), "CQ", error));
    QTRY_VERIFY_WITH_TIMEOUT(state->enteredOpen.load(), 1000);
    simulateFrequencyChange(state, radio, snapshots);
    QTRY_VERIFY_WITH_TIMEOUT(session.snapshot().state == logger::RttyAfskSessionState::Releasing, 1000);
    state->blockOpen = false;
    QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state,
                              logger::RttyAfskSessionState::RecoveryRequired, 3000);
    QVERIFY(!state->enteredOn);
    QCOMPARE(state->starts.load(), 0);
}

void RttyAfskSessionTest::retriesAudioPreparationFailure()
{
    auto state = std::make_shared<TestState>();
    state->failOpen = true;
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    logger::RttyAfskSession session(radio, makeSafety(state), std::make_unique<TestOutput>(state));
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    QString error;
    QVERIFY(session.begin(sessionConfig(), "CQ", error));
    QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state, logger::RttyAfskSessionState::Failed, 3000);
    QVERIFY(session.snapshot().error.contains(QStringLiteral("open failure")));
    QVERIFY(!state->enteredOn);
    state->failOpen = false;
    QVERIFY(session.begin(sessionConfig(), "CQ", error));
    QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state, logger::RttyAfskSessionState::Finished, 4000);
}

void RttyAfskSessionTest::blocksAfterAudioWriteFailure()
{
    auto state = std::make_shared<TestState>();
    state->failWrite = true;
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    logger::RttyAfskSession session(radio, makeSafety(state), std::make_unique<TestOutput>(state));
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    QString error;
    QVERIFY(session.begin(sessionConfig(), "CQ", error));
    QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state,
                              logger::RttyAfskSessionState::RecoveryRequired, 3000);
    QVERIFY(state->offs > 0);
    QVERIFY(session.snapshot().error.contains(QStringLiteral("write failure")));
}

void RttyAfskSessionTest::timesOutBlockedPtt()
{
    auto state = std::make_shared<TestState>();
    state->blockOn = true;
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    logger::RttyAfskSession session(radio, makeSafety(state), std::make_unique<TestOutput>(state));
    Unblock unblock{state};
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    QSignalSpy requests(&radio, &logger::RadioController::pttRequested);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    QString error;
    auto config = sessionConfig();
    config.commandTimeoutMs = 150;
    QVERIFY(session.begin(config, "CQ", error));
    QTRY_VERIFY_WITH_TIMEOUT(state->enteredOn.load(), 1000);
    QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state,
                              logger::RttyAfskSessionState::RecoveryRequired, 2000);
    QCOMPARE(requests.size(), 2);
    QCOMPARE(state->starts.load(), 0);
    state->blockOn = false;
    QTRY_VERIFY_WITH_TIMEOUT(state->offs.load() > 0, 1000);
}

void RttyAfskSessionTest::cancelsBlockedModeChange()
{
    auto state = std::make_shared<TestState>();
    state->blockMode = true;
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    logger::RttyAfskSession session(radio, makeSafety(state), std::make_unique<TestOutput>(state));
    Unblock unblock{state};
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    QString error;
    QVERIFY(session.begin(sessionConfig(), "CQ", error));
    QTRY_VERIFY_WITH_TIMEOUT(state->enteredMode.load(), 1000);
    session.abort();
    state->blockMode = false;
    QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state,
                              logger::RttyAfskSessionState::RecoveryRequired, 3000);
    QVERIFY(!state->enteredOn);
    QCOMPARE(state->starts.load(), 0);
}

void RttyAfskSessionTest::enforcesPttTimeLimit()
{
    auto state = std::make_shared<TestState>();
    state->blockWrite = true;
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    logger::RttyAfskSession session(radio, makeSafety(state), std::make_unique<TestOutput>(state));
    Unblock unblock{state};
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    QString error;
    auto config = sessionConfig();
    config.maxPttMs = 180;
    QVERIFY(session.begin(config, "CQ", error));
    QTRY_VERIFY_WITH_TIMEOUT(state->enteredWrite.load(), 1000);
    QTRY_VERIFY_WITH_TIMEOUT(state->offs.load() > 0, 1000);
    QVERIFY(state->blockWrite);
    state->blockWrite = false;
    QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state,
                              logger::RttyAfskSessionState::RecoveryRequired, 3000);
    QVERIFY(session.snapshot().error.contains(QStringLiteral("time limit")));
}

void RttyAfskSessionTest::rejectsInsufficientPttBudget()
{
    auto state = std::make_shared<TestState>();
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    logger::RttyAfskSession session(radio, makeSafety(state), std::make_unique<TestOutput>(state));
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    QString error;
    auto config = sessionConfig();
    config.leadMs = 30;
    config.tailMs = 50;
    config.maxPttMs = 100;
    QVERIFY(session.begin(config, "CQ", error));
    QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state, logger::RttyAfskSessionState::Failed, 1000);
    QVERIFY(session.snapshot().error.contains(QStringLiteral("latency")));
    QVERIFY(!state->enteredMode);
    QVERIFY(!state->enteredOn);
}

void RttyAfskSessionTest::sequencesFskWithRadio()
{
    auto state = std::make_shared<TestState>();
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    logger::RttyTxSession session(radio, makeSafety(state), std::make_unique<TestFskLine>(state));
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    logger::RttyFskSessionConfig config;
    config.frame.preambleLetters = 0;
    config.leadMs = 20;
    config.tailMs = 20;
    config.maxLateness = std::chrono::milliseconds(10);
    config.maxPttMs = 5000;
    QString error;
    QVERIFY2(session.beginFsk(config, "e", error), qPrintable(error));
    QCOMPARE(session.snapshot().acceptedText, QStringLiteral("E"));
    QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state, logger::RttyAfskSessionState::Finished, 4000);
    QVERIFY(!state->audioBeforePtt);
    QCOMPARE(state->offs.load(), 1);
    QVERIFY(state->audioStartTime.load() - state->onTime.load() >= 20000);
    QVERIFY(state->offTime.load() - state->lastFskWriteTime.load() >= 50000);
    {
        std::lock_guard lock(state->mutex);
        const auto mode = std::find(state->events.begin(), state->events.end(), "mode");
        const auto on = std::find(state->events.begin(), state->events.end(), "on");
        const auto space = std::find(state->events.begin(), state->events.end(), "space");
        const auto off = std::find(state->events.begin(), state->events.end(), "off");
        QVERIFY(mode != state->events.end() && on != state->events.end()
                && space != state->events.end() && off != state->events.end());
        QVERIFY(state->events.front() == "mark");
        QVERIFY(mode < on && on < space && space < off);
    }
    logger::RttyTxSafetyGuard next(state->safetyDirectory.path());
    QVERIFY2(next.acquire(error), qPrintable(error));
    QVERIFY(next.finishClean(error));
}

void RttyAfskSessionTest::abortsFskDuringBlockedLine()
{
    auto state = std::make_shared<TestState>();
    state->blockWrite = true;
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    logger::RttyTxSession session(radio, makeSafety(state), std::make_unique<TestFskLine>(state));
    Unblock unblock{state};
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    logger::RttyFskSessionConfig config;
    config.maxLateness = std::chrono::milliseconds(10);
    QString error;
    QVERIFY2(session.beginFsk(config, "CQ", error), qPrintable(error));
    QTRY_VERIFY_WITH_TIMEOUT(state->enteredWrite.load(), 3000);
    session.abort();
    QTRY_VERIFY_WITH_TIMEOUT(state->offs.load() > 0, 1000);
    QVERIFY(state->blockWrite);
    QTest::qWait(30);
    state->blockWrite = false;
    QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state,
                              logger::RttyAfskSessionState::RecoveryRequired, 3000);
}

void RttyAfskSessionTest::rejectsInvalidFskModeAndOutput()
{
    auto state = std::make_shared<TestState>();
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    logger::RttyTxSession session(radio, makeSafety(state), std::make_unique<TestFskLine>(state));
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    QString error;
    logger::RttyFskSessionConfig config;
    config.mode = logger::RadioMode::Usb;
    QVERIFY(!session.beginFsk(config, "CQ", error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!session.begin(sessionConfig(), "CQ", error));
    QVERIFY(!error.isEmpty());
    config.mode = logger::RadioMode::RttyReverse;
    config.baud = 0;
    QVERIFY(!session.beginFsk(config, "CQ", error));
    QVERIFY(!error.isEmpty());
    QCOMPARE(state->writes.load(), 0);
    QVERIFY(!state->enteredMode);
    config.baud = 45.45;
    config.maxLateness = std::chrono::milliseconds(10);
    config.frame.preambleLetters = 0;
    QVERIFY2(session.beginFsk(config, "E", error), qPrintable(error));
    QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state, logger::RttyAfskSessionState::Finished, 4000);
}

void RttyAfskSessionTest::blocksAfterFskLineFailure()
{
    auto state = std::make_shared<TestState>();
    state->failWrite = true;
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    logger::RttyTxSession session(radio, makeSafety(state), std::make_unique<TestFskLine>(state));
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    logger::RttyFskSessionConfig config;
    config.maxLateness = std::chrono::milliseconds(10);
    QString error;
    QVERIFY2(session.beginFsk(config, "CQ", error), qPrintable(error));
    QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state,
                              logger::RttyAfskSessionState::RecoveryRequired, 4000);
    QVERIFY(session.snapshot().error.contains(QStringLiteral("line")));
    QCOMPARE(state->offs.load(), 1);
    QVERIFY(!session.beginFsk(config, "CQ", error));
}

void RttyAfskSessionTest::abortsFskWhileOpeningPort()
{
    auto state = std::make_shared<TestState>();
    state->blockOpen = true;
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    logger::RttyFskLineTransmitter::LineFactory factory =
        [state](std::string &) -> std::unique_ptr<logger::RttyFskLine> {
            state->enteredOpen = true;
            while (state->blockOpen) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            return std::make_unique<TestFskLine>(state);
        };
    logger::RttyTxSession session(radio, makeSafety(state), std::move(factory));
    Unblock unblock{state};
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    logger::RttyFskSessionConfig config;
    QString error;
    QVERIFY2(session.beginFsk(config, "CQ", error), qPrintable(error));
    QTRY_VERIFY_WITH_TIMEOUT(state->enteredOpen.load(), 1000);
    QVERIFY(!state->enteredMode);
    session.abort();
    QCOMPARE(state->offs.load(), 0);
    state->blockOpen = false;
    QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state,
                              logger::RttyAfskSessionState::Cancelled, 3000);
    QCOMPARE(state->writes.load(), 0);
    QVERIFY(!state->enteredOn);
    logger::RttyTxSafetyGuard next(state->safetyDirectory.path());
    QVERIFY2(next.acquire(error), qPrintable(error));
    QVERIFY(next.finishClean(error));
}

void RttyAfskSessionTest::rejectsUnconfirmedFskPort()
{
    auto state = std::make_shared<TestState>();
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    logger::RttyFskSerialPortConfig port;
    auto factory = logger::makeRttyFskSerialLineFactory(port);
    logger::RttyTxSession session(radio, makeSafety(state), std::move(factory));
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    logger::RttyFskSessionConfig config;
    QString error;
    QVERIFY2(session.beginFsk(config, "CQ", error), qPrintable(error));
    QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state,
                              logger::RttyAfskSessionState::Failed, 3000);
    QVERIFY(session.snapshot().error.contains(QStringLiteral("PTT")));
    QVERIFY(!state->enteredMode);
    QVERIFY(!state->enteredOn);
}

void RttyAfskSessionTest::arbitratesFskAgainstAfskAndTimesOut()
{
    auto state = std::make_shared<TestState>();
    auto other = std::make_shared<TestState>();
    state->blockWrite = true;
    logger::RadioController radio(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<TestRadio>(state);
    });
    logger::RttyTxSession fsk(radio, makeSafety(state), std::make_unique<TestFskLine>(state));
    logger::RttyAfskSession afsk(radio, makeSafety(other), std::make_unique<TestOutput>(other));
    Unblock unblock{state};
    QSignalSpy snapshots(&radio, &logger::RadioController::snapshotChanged);
    connectRadio(radio);
    QTRY_VERIFY(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.last().first()).state
            == logger::ConnectionState::Connected);
    logger::RttyFskSessionConfig config;
    config.leadMs = 20;
    config.tailMs = 20;
    config.maxPttMs = 180;
    config.maxLateness = std::chrono::milliseconds(10);
    QString error;
    QVERIFY2(fsk.beginFsk(config, "CQ", error), qPrintable(error));
    QTRY_VERIFY_WITH_TIMEOUT(state->enteredWrite.load(), 1000);
    QVERIFY(!afsk.begin(sessionConfig(), "CQ", error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!other->enteredOpen);
    QTRY_VERIFY_WITH_TIMEOUT(state->offs.load() > 0, 1000);
    QVERIFY(state->blockWrite);
    state->blockWrite = false;
    QTRY_COMPARE_WITH_TIMEOUT(fsk.snapshot().state,
                              logger::RttyTxSessionState::RecoveryRequired, 3000);
    QVERIFY(fsk.snapshot().error.contains(QStringLiteral("time limit")));
    logger::RttyTxSafetyGuard next(other->safetyDirectory.path());
    QVERIFY2(next.acquire(error), qPrintable(error));
    QVERIFY(next.finishClean(error));
}

QTEST_GUILESS_MAIN(RttyAfskSessionTest)
#include "test_rtty_afsk_session.moc"
