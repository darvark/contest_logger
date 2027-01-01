// SPDX-License-Identifier: GPL-3.0-only
/*
 * Copyright (C) 2026 Marcin SP6MI.
 */

#include "logger/radio/radio_service.h"

#include <QSignalSpy>
#include <QElapsedTimer>
#include <QProcess>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QtTest>

#include <algorithm>
#include <utility>
#include <vector>

namespace {

struct PttBackendState {
    std::shared_ptr<std::atomic<quint64>> generation;
    std::shared_ptr<std::atomic<quint64>> modeGeneration;
    std::vector<bool> calls;
    int modeCalls = 0;
    bool cancelModeInFlight = false;
    logger::RadioCommandOutcome onOutcome = logger::RadioCommandOutcome::Acknowledged;
    logger::RadioCommandOutcome offOutcome = logger::RadioCommandOutcome::Acknowledged;
};

class PttTestBackend final : public logger::RadioWorker::Backend {
public:
    explicit PttTestBackend(std::shared_ptr<PttBackendState> state) : m_state(std::move(state)) {}
    bool open(const logger::RadioConfig &, QString *) override { return true; }
    void close() override {}
    bool read(logger::RadioSnapshot &, QString *) override { return true; }
    bool setFrequency(qint64, int, QString *) override { return true; }
    bool setVfoFocus(int, QString *) override { return true; }
    bool setMode(logger::RadioMode, int, QString *) override
    {
        ++m_state->modeCalls;
        if (m_state->cancelModeInFlight) m_state->modeGeneration->fetch_add(1);
        return true;
    }
    logger::RadioCommandOutcome setPtt(bool on, QString *error) override
    {
        m_state->calls.push_back(on);
        if (on) {
            m_state->generation->fetch_add(1);
            return m_state->onOutcome;
        }
        if (m_state->offOutcome != logger::RadioCommandOutcome::Acknowledged)
            *error = QStringLiteral("test OFF failure");
        return m_state->offOutcome;
    }

private:
    std::shared_ptr<PttBackendState> m_state;
};

struct SnapshotBackendState {
    std::atomic<int> opens{0};
    std::atomic<bool> tuned{false};
    std::atomic<bool> closed{false};
};

class SnapshotTestBackend final : public logger::RadioWorker::Backend {
public:
    explicit SnapshotTestBackend(std::shared_ptr<SnapshotBackendState> state)
        : m_state(std::move(state)) {}
    bool open(const logger::RadioConfig &, QString *) override
    {
        m_frequency = 14'000'000 + ++m_state->opens;
        return true;
    }
    void close() override { m_state->closed = true; }
    bool read(logger::RadioSnapshot &snapshot, QString *) override
    {
        snapshot.frequencyHz = m_frequency;
        return true;
    }
    bool setFrequency(qint64, int, QString *) override { m_state->tuned = true; return true; }
    bool setVfoFocus(int, QString *) override { return true; }
    bool setMode(logger::RadioMode, int, QString *) override { return true; }
    logger::RadioCommandOutcome setPtt(bool, QString *) override
    {
        return logger::RadioCommandOutcome::Acknowledged;
    }
private:
    std::shared_ptr<SnapshotBackendState> m_state;
    qint64 m_frequency = 0;
};

} // namespace

class RadioServiceTest final : public QObject {
    Q_OBJECT

private slots:
    void connectsMockRadioOnWorkerThread();
    void disconnectsMockRadio();
    void tunesMockRadio();
    void managesIndependentVfosAndFocus();
    void oneRadioFailureDoesNotInterruptTheOther();
    void pollingResumesAfterExtendedPause();
    void ignoresSnapshotsFromEarlierConnections_data();
    void ignoresSnapshotsFromEarlierConnections();
    void mockProbeReportsCapabilities();
    void changesModeAsynchronously();
    void rejectsInvalidModeRequests();
    void cancelsModeChanges();
    void catPttRequiresExplicitOptIn();
    void cancelsPendingPttOn();
    void handlesCancelledPttInFlight_data();
    void handlesCancelledPttInFlight();
    void blocksPttAfterReconnect();
    void blocksPttAfterControlError();
#ifdef LOGGER_WITH_HAMLIB
    void rejectsInvalidModelWithReadableError();
    void rejectsMissingSerialDevicePath();
    void rejectsInvalidSerialBaudRate();
    void rejectsIncompatibleTransportModel();
#endif
    void connectsAndTunesHamlibDummy();
    void changesModeOnHamlibDummy();
    void releasesPttOnHamlibDummy();
    void connectsAndTunesViaRigctld();
};

void RadioServiceTest::ignoresSnapshotsFromEarlierConnections_data()
{
    QTest::addColumn<bool>("reconnect");
    QTest::newRow("disconnect") << false;
    QTest::newRow("reconnect") << true;
}

void RadioServiceTest::ignoresSnapshotsFromEarlierConnections()
{
    QFETCH(bool, reconnect);
    auto state = std::make_shared<SnapshotBackendState>();
    logger::RadioController controller(nullptr, [state](const logger::RadioConfig &) {
        return std::make_unique<SnapshotTestBackend>(state);
    });
    QSignalSpy snapshots(&controller, &logger::RadioController::snapshotChanged);
    logger::RadioConfig config;
    controller.connectRadio(config);
    controller.setFrequency(14'000'001);

    QElapsedTimer wait;
    wait.start();
    while (!state->tuned && wait.elapsed() < 3000) QThread::msleep(1);
    QVERIFY(state->tuned);
    snapshots.clear();
    if (reconnect) controller.connectRadio(config);
    else controller.disconnectRadio();
    QCOMPARE(controller.snapshot().state, logger::ConnectionState::Disconnected);
    QVERIFY(snapshots.isEmpty());

    wait.restart();
    while ((reconnect ? state->opens.load() < 2 : !state->closed.load())
           && wait.elapsed() < 3000) QThread::msleep(1);
    QVERIFY(reconnect ? state->opens.load() >= 2 : state->closed.load());
    QTRY_VERIFY_WITH_TIMEOUT(!reconnect
        || controller.snapshot().frequencyHz == 14'000'002, 3000);
    QCoreApplication::processEvents();
    for (const auto &event : snapshots) {
        const auto snapshot = qvariant_cast<logger::RadioSnapshot>(event.first());
        QVERIFY(snapshot.state != logger::ConnectionState::Connected
                || snapshot.frequencyHz == 14'000'002);
    }
}

void RadioServiceTest::connectsMockRadioOnWorkerThread()
{
    logger::RadioController controller;
    QSignalSpy snapshots(&controller, &logger::RadioController::snapshotChanged);
    QVERIFY(snapshots.isValid());

    logger::RadioConfig config;
    config.backend = logger::RadioBackendType::Mock;
    controller.connectRadio(config);

    QTRY_VERIFY_WITH_TIMEOUT(
        std::any_of(snapshots.cbegin(), snapshots.cend(), [](const QList<QVariant> &args) {
            const auto snapshot = qvariant_cast<logger::RadioSnapshot>(args.first());
            return snapshot.state == logger::ConnectionState::Connected
                && snapshot.frequencyHz == 14'025'000
                && snapshot.mode == QStringLiteral("CW")
                && snapshot.dualReceiveSupported;
        }),
        3000);
}

void RadioServiceTest::disconnectsMockRadio()
{
    logger::RadioController controller;
    QSignalSpy snapshots(&controller, &logger::RadioController::snapshotChanged);
    QVERIFY(snapshots.isValid());

    logger::RadioConfig config;
    config.backend = logger::RadioBackendType::Mock;
    controller.connectRadio(config);
    QTRY_VERIFY_WITH_TIMEOUT(
        std::any_of(snapshots.cbegin(), snapshots.cend(), [](const QList<QVariant> &args) {
            return qvariant_cast<logger::RadioSnapshot>(args.first()).state
                == logger::ConnectionState::Connected;
        }),
        3000);

    controller.disconnectRadio();
    QTRY_VERIFY_WITH_TIMEOUT(
        qvariant_cast<logger::RadioSnapshot>(snapshots.constLast().first()).state
            == logger::ConnectionState::Disconnected,
        3000);
}

void RadioServiceTest::tunesMockRadio()
{
    logger::RadioController controller;
    QSignalSpy snapshots(&controller, &logger::RadioController::snapshotChanged);
    QVERIFY(snapshots.isValid());
    logger::RadioConfig config;
    config.backend = logger::RadioBackendType::Mock;
    controller.connectRadio(config);
    QTRY_VERIFY_WITH_TIMEOUT(
        std::any_of(snapshots.cbegin(), snapshots.cend(), [](const QList<QVariant> &args) {
            return qvariant_cast<logger::RadioSnapshot>(args.first()).state
                == logger::ConnectionState::Connected;
        }),
        3000);

    controller.setFrequency(7'025'000);
    QTRY_VERIFY_WITH_TIMEOUT(
        qvariant_cast<logger::RadioSnapshot>(snapshots.constLast().first())
                .frequencyHz == 7'025'000,
        3000);
}

void RadioServiceTest::managesIndependentVfosAndFocus()
{
    logger::RadioController controller;
    QSignalSpy snapshots(&controller, &logger::RadioController::snapshotChanged);
    QVERIFY(snapshots.isValid());

    logger::RadioConfig config;
    config.backend = logger::RadioBackendType::Mock;
    controller.connectRadio(config);
    QTRY_VERIFY_WITH_TIMEOUT(
        std::any_of(snapshots.cbegin(), snapshots.cend(), [](const QList<QVariant> &args) {
            const auto snapshot = qvariant_cast<logger::RadioSnapshot>(args.first());
            return snapshot.state == logger::ConnectionState::Connected
                && snapshot.dualVfoSupported && snapshot.vfos.size() == 2;
        }),
        3000);

    controller.setFrequency(7'100'000, 1);
    QTRY_VERIFY_WITH_TIMEOUT(
        std::any_of(snapshots.cbegin(), snapshots.cend(), [](const QList<QVariant> &args) {
            const auto snapshot = qvariant_cast<logger::RadioSnapshot>(args.first());
            return snapshot.vfos.size() == 2
                && snapshot.vfos.at(0).frequencyHz == 14'025'000
                && snapshot.vfos.at(1).frequencyHz == 7'100'000;
        }),
        3000);

    controller.setVfoFocus(1);
    QTRY_VERIFY_WITH_TIMEOUT(
        !snapshots.isEmpty()
            && qvariant_cast<logger::RadioSnapshot>(snapshots.constLast().first())
                   .focusVfo == 1
            && qvariant_cast<logger::RadioSnapshot>(snapshots.constLast().first())
                   .frequencyHz == 7'100'000,
        3000);

    controller.setVfoFocus(0);
    QTRY_VERIFY_WITH_TIMEOUT(
        !snapshots.isEmpty()
            && qvariant_cast<logger::RadioSnapshot>(snapshots.constLast().first())
                   .focusVfo == 0
            && qvariant_cast<logger::RadioSnapshot>(snapshots.constLast().first())
                   .frequencyHz == 14'025'000,
        3000);
}

void RadioServiceTest::oneRadioFailureDoesNotInterruptTheOther()
{
    logger::RadioController radioA;
    logger::RadioController radioB;
    QSignalSpy snapshotsA(&radioA, &logger::RadioController::snapshotChanged);
    QSignalSpy snapshotsB(&radioB, &logger::RadioController::snapshotChanged);
    QVERIFY(snapshotsA.isValid());
    QVERIFY(snapshotsB.isValid());

    logger::RadioConfig workingConfig;
    workingConfig.backend = logger::RadioBackendType::Mock;
    radioA.connectRadio(workingConfig);

    logger::RadioConfig failingConfig;
    failingConfig.backend = logger::RadioBackendType::Hamlib;
    failingConfig.modelId = 100000;
    radioB.connectRadio(failingConfig);

    QTRY_VERIFY_WITH_TIMEOUT(
        std::any_of(snapshotsA.cbegin(), snapshotsA.cend(),
                    [](const QList<QVariant> &args) {
                        return qvariant_cast<logger::RadioSnapshot>(args.first()).state
                            == logger::ConnectionState::Connected;
                    }),
        3000);
    QTRY_VERIFY_WITH_TIMEOUT(
        std::any_of(snapshotsB.cbegin(), snapshotsB.cend(),
                    [](const QList<QVariant> &args) {
                        const auto state =
                            qvariant_cast<logger::RadioSnapshot>(args.first()).state;
                        return state == logger::ConnectionState::Error
                            || state == logger::ConnectionState::Unsupported;
                    }),
        3000);

    radioA.setFrequency(14'100'000, 0);
    QTRY_VERIFY_WITH_TIMEOUT(
        qvariant_cast<logger::RadioSnapshot>(snapshotsA.constLast().first())
                .frequencyHz == 14'100'000,
        3000);
    const auto radioBState =
        qvariant_cast<logger::RadioSnapshot>(snapshotsB.constLast().first()).state;
    QVERIFY(radioBState == logger::ConnectionState::Error
            || radioBState == logger::ConnectionState::Unsupported);
}

void RadioServiceTest::pollingResumesAfterExtendedPause()
{
    logger::RadioController controller;
    QSignalSpy snapshots(&controller, &logger::RadioController::snapshotChanged);
    QVERIFY(snapshots.isValid());
    logger::RadioConfig config;
    config.backend = logger::RadioBackendType::Mock;
    controller.connectRadio(config);
    QTRY_VERIFY_WITH_TIMEOUT(
        std::any_of(snapshots.cbegin(), snapshots.cend(),
                    [](const QList<QVariant> &args) {
                        return qvariant_cast<logger::RadioSnapshot>(args.first()).state
                            == logger::ConnectionState::Connected;
                    }),
        3000);
    const qsizetype beforePause = snapshots.size();
    QTest::qWait(1300);
    QTRY_VERIFY_WITH_TIMEOUT(snapshots.size() > beforePause, 3000);
    QCOMPARE(qvariant_cast<logger::RadioSnapshot>(snapshots.constLast().first()).state,
             logger::ConnectionState::Connected);
}

void RadioServiceTest::mockProbeReportsCapabilities()
{
    logger::RadioConfig config;
    config.backend = logger::RadioBackendType::Mock;
    auto probe = logger::probeRadio(config);
    QVERIFY2(probe.ok, qPrintable(probe.message));
    QCOMPARE(probe.frequencyHz, qint64(14'025'000));
    QCOMPARE(probe.mode, QStringLiteral("CW"));
    QCOMPARE(probe.vfoCount, 2);
    QVERIFY(probe.dualVfo);
    QVERIFY(probe.dualReceive);

    config.mockDualReceiveSupported = false;
    probe = logger::probeRadio(config);
    QVERIFY2(probe.ok, qPrintable(probe.message));
    QVERIFY(probe.dualVfo);
    QVERIFY(!probe.dualReceive);
}

void RadioServiceTest::changesModeAsynchronously()
{
    logger::RadioController controller;
    QSignalSpy snapshots(&controller, &logger::RadioController::snapshotChanged);
    QSignalSpy results(&controller, &logger::RadioController::modeCompleted);
    logger::RadioConfig config;
    config.backend = logger::RadioBackendType::Mock;
    controller.connectRadio(config);
    QTRY_VERIFY_WITH_TIMEOUT(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.constLast().first()).state
            == logger::ConnectionState::Connected, 3000);

    controller.setMode(42, logger::RadioMode::PacketLsb, 1);
    QVERIFY(results.isEmpty());
    QTRY_COMPARE_WITH_TIMEOUT(results.size(), 1, 3000);
    const auto result = qvariant_cast<logger::RadioModeResult>(results.at(0).at(0));
    QCOMPARE(result.requestId, quint64(42));
    QCOMPARE(result.vfo, 1);
    QCOMPARE(result.mode, logger::RadioMode::PacketLsb);
    QCOMPARE(result.outcome, logger::RadioCommandOutcome::Acknowledged);
    QVERIFY(result.message.isEmpty());
    QTRY_VERIFY_WITH_TIMEOUT(
        qvariant_cast<logger::RadioSnapshot>(snapshots.constLast().first()).vfos.size() == 2
        && qvariant_cast<logger::RadioSnapshot>(snapshots.constLast().first()).vfos.at(1).mode
            == QStringLiteral("PKTLSB"), 3000);
    const auto snapshot = qvariant_cast<logger::RadioSnapshot>(snapshots.constLast().first());
    QCOMPARE(snapshot.vfos.at(0).mode, QStringLiteral("CW"));
    QCOMPARE(snapshot.mode, QStringLiteral("CW"));

    controller.setVfoFocus(1);
    QTRY_COMPARE_WITH_TIMEOUT(
        qvariant_cast<logger::RadioSnapshot>(snapshots.constLast().first()).mode,
        QStringLiteral("PKTLSB"), 3000);
}

void RadioServiceTest::rejectsInvalidModeRequests()
{
    logger::RadioController controller;
    QSignalSpy snapshots(&controller, &logger::RadioController::snapshotChanged);
    QSignalSpy results(&controller, &logger::RadioController::modeCompleted);
    controller.setMode(1, logger::RadioMode::Usb, 0);
    QTRY_COMPARE_WITH_TIMEOUT(results.size(), 1, 3000);
    auto result = qvariant_cast<logger::RadioModeResult>(results.at(0).at(0));
    QCOMPARE(result.requestId, quint64(1));
    QCOMPARE(result.outcome, logger::RadioCommandOutcome::Rejected);
    QVERIFY(!result.message.isEmpty());

    logger::RadioConfig config;
    config.backend = logger::RadioBackendType::Mock;
    controller.connectRadio(config);
    QTRY_VERIFY_WITH_TIMEOUT(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.constLast().first()).state
            == logger::ConnectionState::Connected, 3000);
    controller.setMode(2, static_cast<logger::RadioMode>(-1), 0);
    controller.setMode(3, logger::RadioMode::Usb, 2);
    controller.setMode(4, logger::RadioMode::Usb, 0);
    QTRY_COMPARE_WITH_TIMEOUT(results.size(), 4, 3000);
    for (int i = 1; i < 3; ++i) {
        result = qvariant_cast<logger::RadioModeResult>(results.at(i).at(0));
        QCOMPARE(result.requestId, quint64(i + 1));
        QCOMPARE(result.outcome, logger::RadioCommandOutcome::Rejected);
        QVERIFY(!result.message.isEmpty());
    }
    result = qvariant_cast<logger::RadioModeResult>(results.at(3).at(0));
    QCOMPARE(result.requestId, quint64(4));
    QCOMPARE(result.outcome, logger::RadioCommandOutcome::Acknowledged);
}

void RadioServiceTest::cancelsModeChanges()
{
    qRegisterMetaType<logger::RadioModeResult>();
    qRegisterMetaType<logger::RadioPttResult>();
    auto state = std::make_shared<PttBackendState>();
    state->generation = std::make_shared<std::atomic<quint64>>(0);
    state->modeGeneration = std::make_shared<std::atomic<quint64>>(0);
    logger::RadioWorker worker(nullptr, state->generation,
        [state](const logger::RadioConfig &) { return std::make_unique<PttTestBackend>(state); },
        state->modeGeneration);
    QSignalSpy modes(&worker, &logger::RadioWorker::modeCompleted);
    QSignalSpy ptt(&worker, &logger::RadioWorker::pttCompleted);
    logger::RadioConfig config;
    config.enableCatPtt = true;
    worker.connectRadio(config);
    QMetaObject::invokeMethod(&worker, [&worker] {
        worker.setMode(1, logger::RadioMode::Rtty, 0, 0);
    }, Qt::QueuedConnection);
    state->modeGeneration->fetch_add(1);
    QTRY_COMPARE(modes.size(), 1);
    auto result = qvariant_cast<logger::RadioModeResult>(modes.at(0).at(0));
    QCOMPARE(result.requestId, quint64(1));
    QCOMPARE(result.outcome, logger::RadioCommandOutcome::Rejected);
    QCOMPARE(state->modeCalls, 0);

    worker.setMode(2, logger::RadioMode::Rtty, 0, 1);
    result = qvariant_cast<logger::RadioModeResult>(modes.at(1).at(0));
    QCOMPARE(result.outcome, logger::RadioCommandOutcome::Acknowledged);
    QCOMPARE(state->modeCalls, 1);
    state->cancelModeInFlight = true;
    worker.setMode(3, logger::RadioMode::RttyReverse, 0, 1);
    result = qvariant_cast<logger::RadioModeResult>(modes.at(2).at(0));
    QCOMPARE(result.outcome, logger::RadioCommandOutcome::Unknown);
    QVERIFY(result.message.contains(QStringLiteral("cancelled")));
    QCOMPARE(state->modeCalls, 2);
    worker.setPtt(4, true, 0);
    QCOMPARE(qvariant_cast<logger::RadioPttResult>(ptt.at(0).at(0)).outcome,
             logger::RadioCommandOutcome::Rejected);
    QVERIFY(state->calls.empty());

    logger::RadioController controller;
    QSignalSpy requests(&controller, &logger::RadioController::modeRequested);
    controller.setMode(5, logger::RadioMode::Rtty, 0);
    controller.cancelPendingModeChanges();
    controller.setMode(6, logger::RadioMode::Rtty, 0);
    config.backend = logger::RadioBackendType::Mock;
    controller.connectRadio(config);
    controller.setMode(7, logger::RadioMode::Rtty, 0);
    controller.disconnectRadio();
    controller.setMode(8, logger::RadioMode::Rtty, 0);
    QCOMPARE(requests.size(), 4);
    QVERIFY(requests.at(0).at(3) != requests.at(1).at(3));
    QVERIFY(requests.at(1).at(3) != requests.at(2).at(3));
    QVERIFY(requests.at(2).at(3) != requests.at(3).at(3));
}

void RadioServiceTest::catPttRequiresExplicitOptIn()
{
    logger::RadioController controller;
    QSignalSpy snapshots(&controller, &logger::RadioController::snapshotChanged);
    QSignalSpy results(&controller, &logger::RadioController::pttCompleted);
    controller.setPtt(1, false);
    QTRY_COMPARE_WITH_TIMEOUT(results.size(), 1, 3000);
    auto result = qvariant_cast<logger::RadioPttResult>(results.at(0).at(0));
    QCOMPARE(result.outcome, logger::RadioCommandOutcome::Rejected);
    QVERIFY(!result.message.isEmpty());

    logger::RadioConfig config;
    config.backend = logger::RadioBackendType::Mock;
    controller.connectRadio(config);
    QTRY_VERIFY_WITH_TIMEOUT(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.constLast().first()).state
            == logger::ConnectionState::Connected, 3000);
    controller.setPtt(2, true);
    QTRY_COMPARE_WITH_TIMEOUT(results.size(), 2, 3000);
    result = qvariant_cast<logger::RadioPttResult>(results.at(1).at(0));
    QCOMPARE(result.requestId, quint64(2));
    QCOMPARE(result.outcome, logger::RadioCommandOutcome::Rejected);
    QVERIFY(!result.message.isEmpty());

    config.enableCatPtt = true;
    controller.connectRadio(config);
    controller.setPtt(3, true);
    QTRY_COMPARE_WITH_TIMEOUT(results.size(), 3, 3000);
    controller.setPtt(4, false);
    QTRY_COMPARE_WITH_TIMEOUT(results.size(), 4, 3000);
    for (int i = 2; i < 4; ++i) {
        result = qvariant_cast<logger::RadioPttResult>(results.at(i).at(0));
        QCOMPARE(result.requestId, quint64(i + 1));
        QCOMPARE(result.on, i == 2);
        QCOMPARE(result.outcome, logger::RadioCommandOutcome::Acknowledged);
    }
}

void RadioServiceTest::cancelsPendingPttOn()
{
    qRegisterMetaType<logger::RadioPttResult>();
    auto generation = std::make_shared<std::atomic<quint64>>(0);
    logger::RadioWorker worker(nullptr, generation);
    QSignalSpy results(&worker, &logger::RadioWorker::pttCompleted);
    logger::RadioConfig config;
    config.backend = logger::RadioBackendType::Mock;
    config.enableCatPtt = true;
    worker.connectRadio(config);

    QMetaObject::invokeMethod(&worker, [&worker] { worker.setPtt(1, true, 0); },
                              Qt::QueuedConnection);
    generation->fetch_add(1);
    QMetaObject::invokeMethod(&worker, [&worker] { worker.setPtt(2, false, 0); },
                              Qt::QueuedConnection);
    QMetaObject::invokeMethod(&worker, [&worker] { worker.setPtt(3, true, 1); },
                              Qt::QueuedConnection);
    QTRY_COMPARE_WITH_TIMEOUT(results.size(), 3, 3000);
    const auto cancelled = qvariant_cast<logger::RadioPttResult>(results.at(0).at(0));
    QCOMPARE(cancelled.outcome, logger::RadioCommandOutcome::Rejected);
    QVERIFY(cancelled.message.contains(QStringLiteral("cancelled")));
    QCOMPARE(qvariant_cast<logger::RadioPttResult>(results.at(1).at(0)).outcome,
             logger::RadioCommandOutcome::Acknowledged);
    QCOMPARE(qvariant_cast<logger::RadioPttResult>(results.at(2).at(0)).outcome,
             logger::RadioCommandOutcome::Acknowledged);

    logger::RadioController controller;
    QSignalSpy requests(&controller, &logger::RadioController::pttRequested);
    controller.setPtt(4, true);
    controller.cancelPendingPttOn();
    controller.setPtt(5, true);
    controller.setPtt(6, false);
    controller.setPtt(7, true);
    QCOMPARE(requests.size(), 4);
    const auto first = requests.at(0).at(2).toULongLong();
    const auto afterCancel = requests.at(1).at(2).toULongLong();
    const auto afterOff = requests.at(2).at(2).toULongLong();
    QVERIFY(first != afterCancel);
    QVERIFY(afterCancel != afterOff);
    QCOMPARE(requests.at(3).at(2).toULongLong(), afterOff);
}

void RadioServiceTest::blocksPttAfterControlError()
{
    logger::RadioController controller;
    QSignalSpy snapshots(&controller, &logger::RadioController::snapshotChanged);
    QSignalSpy results(&controller, &logger::RadioController::pttCompleted);
    logger::RadioConfig config;
    config.backend = logger::RadioBackendType::Mock;
    config.enableCatPtt = true;
    controller.connectRadio(config);
    QTRY_VERIFY_WITH_TIMEOUT(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.constLast().first()).state
            == logger::ConnectionState::Connected, 3000);
    controller.setFrequency(-1);
    QTRY_VERIFY_WITH_TIMEOUT(qvariant_cast<logger::RadioSnapshot>(snapshots.constLast().first()).state
            == logger::ConnectionState::Error, 3000);
    controller.connectRadio(config);
    controller.setPtt(1, true);
    QTRY_COMPARE_WITH_TIMEOUT(results.size(), 1, 3000);
    const auto result = qvariant_cast<logger::RadioPttResult>(results.at(0).at(0));
    QCOMPARE(result.outcome, logger::RadioCommandOutcome::Rejected);
    QVERIFY(!result.message.isEmpty());
}

void RadioServiceTest::blocksPttAfterReconnect()
{
    logger::RadioController controller;
    QSignalSpy snapshots(&controller, &logger::RadioController::snapshotChanged);
    QSignalSpy results(&controller, &logger::RadioController::pttCompleted);
    logger::RadioConfig config;
    config.backend = logger::RadioBackendType::Mock;
    config.enableCatPtt = true;
    controller.connectRadio(config);
    QTRY_VERIFY_WITH_TIMEOUT(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.constLast().first()).state
            == logger::ConnectionState::Connected, 3000);
    controller.setPtt(1, true);
    QTRY_COMPARE_WITH_TIMEOUT(results.size(), 1, 3000);
    QCOMPARE(qvariant_cast<logger::RadioPttResult>(results.at(0).at(0)).outcome,
             logger::RadioCommandOutcome::Acknowledged);

    controller.disconnectRadio();
    controller.connectRadio(config);
    controller.setPtt(2, true);
    QTRY_COMPARE_WITH_TIMEOUT(results.size(), 2, 3000);
    QCOMPARE(qvariant_cast<logger::RadioPttResult>(results.at(1).at(0)).outcome,
             logger::RadioCommandOutcome::Rejected);
    controller.setPtt(3, false);
    QTRY_COMPARE_WITH_TIMEOUT(results.size(), 3, 3000);
    QCOMPARE(qvariant_cast<logger::RadioPttResult>(results.at(2).at(0)).outcome,
             logger::RadioCommandOutcome::Unknown);
    controller.setPtt(4, true);
    QTRY_COMPARE_WITH_TIMEOUT(results.size(), 4, 3000);
    QCOMPARE(qvariant_cast<logger::RadioPttResult>(results.at(3).at(0)).outcome,
             logger::RadioCommandOutcome::Rejected);
}

void RadioServiceTest::handlesCancelledPttInFlight_data()
{
    QTest::addColumn<int>("onOutcome");
    QTest::addColumn<int>("offOutcome");
    using O = logger::RadioCommandOutcome;
    QTest::newRow("on-ack-off-ack") << int(O::Acknowledged) << int(O::Acknowledged);
    QTest::newRow("on-unknown-off-ack") << int(O::Unknown) << int(O::Acknowledged);
    QTest::newRow("on-ack-off-unknown") << int(O::Acknowledged) << int(O::Unknown);
    QTest::newRow("on-ack-off-rejected") << int(O::Acknowledged) << int(O::Rejected);
    QTest::newRow("on-rejected") << int(O::Rejected) << int(O::Acknowledged);
}

void RadioServiceTest::handlesCancelledPttInFlight()
{
    QFETCH(int, onOutcome);
    QFETCH(int, offOutcome);
    qRegisterMetaType<logger::RadioPttResult>();
    auto state = std::make_shared<PttBackendState>();
    state->generation = std::make_shared<std::atomic<quint64>>(0);
    state->onOutcome = static_cast<logger::RadioCommandOutcome>(onOutcome);
    state->offOutcome = static_cast<logger::RadioCommandOutcome>(offOutcome);
    logger::RadioWorker worker(nullptr, state->generation, [state](const logger::RadioConfig &) {
        return std::make_unique<PttTestBackend>(state);
    });
    QSignalSpy results(&worker, &logger::RadioWorker::pttCompleted);
    logger::RadioConfig config;
    config.enableCatPtt = true;
    worker.connectRadio(config);
    worker.setPtt(1, true, 0);
    QCOMPARE(results.size(), 1);
    const auto result = qvariant_cast<logger::RadioPttResult>(results.at(0).at(0));
    if (state->onOutcome == logger::RadioCommandOutcome::Rejected) {
        QCOMPARE(result.outcome, logger::RadioCommandOutcome::Rejected);
        QVERIFY(!result.message.isEmpty());
        QVERIFY(state->calls == (std::vector<bool>{true}));
        return;
    }
    QCOMPARE(result.outcome, logger::RadioCommandOutcome::Unknown);
    QVERIFY(result.message.contains(QStringLiteral("PTT OFF was attempted")));
    QCOMPARE(result.message.contains(QStringLiteral("PTT OFF failed")),
             state->offOutcome != logger::RadioCommandOutcome::Acknowledged);
    QVERIFY(state->calls == (std::vector<bool>{true, false}));
    worker.connectRadio(config);
    worker.setPtt(2, true, state->generation->load());
    QCOMPARE(qvariant_cast<logger::RadioPttResult>(results.at(1).at(0)).outcome,
             logger::RadioCommandOutcome::Rejected);
    QVERIFY(state->calls == (std::vector<bool>{true, false}));
}

#ifdef LOGGER_WITH_HAMLIB
void RadioServiceTest::rejectsInvalidModelWithReadableError()
{
    logger::RadioController controller;
    QSignalSpy snapshots(&controller, &logger::RadioController::snapshotChanged);
    QVERIFY(snapshots.isValid());
    logger::RadioConfig config;
    config.modelId = 100000;
    config.devicePath = QStringLiteral("/dev/null");
    controller.connectRadio(config);
    QTRY_VERIFY_WITH_TIMEOUT(!snapshots.isEmpty()
                                 && qvariant_cast<logger::RadioSnapshot>(snapshots.constLast().first()).state
                                     == logger::ConnectionState::Error,
                             3000);
    const auto snapshot = qvariant_cast<logger::RadioSnapshot>(snapshots.constLast().first());
    QVERIFY(snapshot.message.contains(QStringLiteral("model ID"), Qt::CaseInsensitive));
    QVERIFY(!snapshot.message.isEmpty());
}

void RadioServiceTest::rejectsMissingSerialDevicePath()
{
    logger::RadioController controller;
    QSignalSpy snapshots(&controller, &logger::RadioController::snapshotChanged);
    QVERIFY(snapshots.isValid());
    logger::RadioConfig config;
    config.modelId = 1;
    controller.connectRadio(config);
    QTRY_VERIFY_WITH_TIMEOUT(!snapshots.isEmpty()
                                 && qvariant_cast<logger::RadioSnapshot>(snapshots.constLast().first()).state
                                     == logger::ConnectionState::Error,
                             3000);
    const auto snapshot = qvariant_cast<logger::RadioSnapshot>(snapshots.constLast().first());
    QVERIFY(snapshot.message.contains(QStringLiteral("device path"), Qt::CaseInsensitive));
}

void RadioServiceTest::rejectsInvalidSerialBaudRate()
{
    logger::RadioConfig config;
    config.modelId = 1001;
    config.devicePath = QStringLiteral("/dev/null");
    config.baudRate = 1;
    auto probe = logger::probeRadio(config);
    QVERIFY(!probe.ok);
    QVERIFY(probe.message.contains(QStringLiteral("supported range"), Qt::CaseInsensitive));

    config.modelId = 1;
    config.baudRate = 0;
    probe = logger::probeRadio(config);
    QVERIFY(!probe.ok);
    QVERIFY(probe.message.contains(QStringLiteral("baud rate"), Qt::CaseInsensitive));
}

void RadioServiceTest::rejectsIncompatibleTransportModel()
{
    logger::RadioConfig config;
    config.transport = logger::RadioTransport::Tcp;
    config.modelId = 1;
    const auto probe = logger::probeRadio(config);
    QVERIFY(!probe.ok);
    QVERIFY(probe.message.contains(QStringLiteral("model 2"), Qt::CaseInsensitive));
}
#endif

void RadioServiceTest::connectsAndTunesHamlibDummy()
{
#ifndef LOGGER_WITH_HAMLIB
    QSKIP("Hamlib support is not compiled in");
#else
    logger::RadioController controller;
    QSignalSpy snapshots(&controller, &logger::RadioController::snapshotChanged);
    QVERIFY(snapshots.isValid());
    logger::RadioConfig config;
    config.modelId = 1;
    config.devicePath = QStringLiteral("/dev/null");
    controller.connectRadio(config);
    QTRY_VERIFY_WITH_TIMEOUT(
        std::any_of(snapshots.cbegin(), snapshots.cend(), [](const QList<QVariant> &args) {
            const auto snapshot = qvariant_cast<logger::RadioSnapshot>(args.first());
            return snapshot.state == logger::ConnectionState::Connected
                && snapshot.frequencyHz > 0 && snapshot.dualVfoSupported
                && snapshot.dualReceiveSupported;
        }), 5000);

    controller.setVfoFocus(1);
    QTRY_VERIFY_WITH_TIMEOUT(
        std::any_of(snapshots.cbegin(), snapshots.cend(), [](const QList<QVariant> &args) {
            const auto snapshot = qvariant_cast<logger::RadioSnapshot>(args.first());
            return snapshot.state == logger::ConnectionState::Connected
                && snapshot.focusVfo == 1;
        }), 5000);

    constexpr qint64 tunedFrequency = 7'025'000;
    controller.setFrequency(tunedFrequency, 1);
    QTRY_VERIFY_WITH_TIMEOUT(
        std::any_of(snapshots.cbegin(), snapshots.cend(), [](const QList<QVariant> &args) {
            return qvariant_cast<logger::RadioSnapshot>(args.first()).frequencyHz
                == tunedFrequency;
        }), 5000);

    controller.setVfoFocus(0);
    QTRY_VERIFY_WITH_TIMEOUT(
        std::any_of(snapshots.cbegin(), snapshots.cend(), [](const QList<QVariant> &args) {
            const auto snapshot = qvariant_cast<logger::RadioSnapshot>(args.first());
            return snapshot.state == logger::ConnectionState::Connected
                && snapshot.focusVfo == 0 && snapshot.vfos.size() == 2
                && snapshot.frequencyHz == snapshot.vfos.at(0).frequencyHz
                && snapshot.frequencyHz != 7'025'000;
        }), 5000);

    controller.setVfoFocus(1);
    QTRY_VERIFY_WITH_TIMEOUT(
        std::any_of(snapshots.cbegin(), snapshots.cend(), [](const QList<QVariant> &args) {
            const auto snapshot = qvariant_cast<logger::RadioSnapshot>(args.first());
            return snapshot.state == logger::ConnectionState::Connected
                && snapshot.focusVfo == 1 && snapshot.frequencyHz == 7'025'000;
        }), 5000);
#endif
}

void RadioServiceTest::changesModeOnHamlibDummy()
{
#ifndef LOGGER_WITH_HAMLIB
    QSKIP("Hamlib support is not compiled in");
#else
    logger::RadioController controller;
    QSignalSpy snapshots(&controller, &logger::RadioController::snapshotChanged);
    QSignalSpy results(&controller, &logger::RadioController::modeCompleted);
    logger::RadioConfig config;
    config.modelId = 1;
    config.devicePath = QStringLiteral("/dev/null");
    controller.connectRadio(config);
    QTRY_VERIFY_WITH_TIMEOUT(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.constLast().first()).state
            == logger::ConnectionState::Connected, 5000);
    controller.setMode(23, logger::RadioMode::Usb, 0);
    QTRY_COMPARE_WITH_TIMEOUT(results.size(), 1, 5000);
    const auto result = qvariant_cast<logger::RadioModeResult>(results.at(0).at(0));
    QCOMPARE(result.requestId, quint64(23));
    QCOMPARE(result.outcome, logger::RadioCommandOutcome::Acknowledged);
    QTRY_COMPARE_WITH_TIMEOUT(
        qvariant_cast<logger::RadioSnapshot>(snapshots.constLast().first()).mode,
        QStringLiteral("USB"), 5000);
#endif
}

void RadioServiceTest::releasesPttOnHamlibDummy()
{
#ifndef LOGGER_WITH_HAMLIB
    QSKIP("Hamlib support is not compiled in");
#else
    logger::RadioController controller;
    QSignalSpy snapshots(&controller, &logger::RadioController::snapshotChanged);
    QSignalSpy results(&controller, &logger::RadioController::pttCompleted);
    logger::RadioConfig config;
    config.modelId = 1;
    config.devicePath = QStringLiteral("/dev/null");
    config.enableCatPtt = true;
    controller.connectRadio(config);
    QTRY_VERIFY_WITH_TIMEOUT(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.constLast().first()).state
            == logger::ConnectionState::Connected, 5000);
    controller.setPtt(5, false);
    QTRY_COMPARE_WITH_TIMEOUT(results.size(), 1, 5000);
    const auto result = qvariant_cast<logger::RadioPttResult>(results.at(0).at(0));
    QCOMPARE(result.requestId, quint64(5));
    QCOMPARE(result.outcome, logger::RadioCommandOutcome::Acknowledged);
#endif
}

void RadioServiceTest::connectsAndTunesViaRigctld()
{
#ifndef LOGGER_WITH_HAMLIB
    QSKIP("Hamlib support is not compiled in");
#else
    const QString rigctldPath = QStandardPaths::findExecutable(QStringLiteral("rigctld"));
    if (rigctldPath.isEmpty()) {
        QSKIP("rigctld is not available on PATH");
    }
    QTcpServer reservation;
    QVERIFY(reservation.listen(QHostAddress::LocalHost, 0));
    const int port = reservation.serverPort();
    reservation.close();

    QProcess rigctld;
    rigctld.start(rigctldPath, {QStringLiteral("-m"), QStringLiteral("1"),
                               QStringLiteral("-t"), QString::number(port)});
    if (!rigctld.waitForStarted(3000)) {
        QFAIL(qPrintable(QStringLiteral("Unable to start rigctld: %1")
                              .arg(rigctld.errorString())));
    }

    bool listening = false;
    QElapsedTimer startupTimer;
    startupTimer.start();
    while (startupTimer.elapsed() < 5000 && rigctld.state() == QProcess::Running) {
        QTcpSocket socket;
        socket.connectToHost(QHostAddress::LocalHost, static_cast<quint16>(port));
        if (socket.waitForConnected(100)) {
            socket.disconnectFromHost();
            listening = true;
            break;
        }
        QTest::qWait(50);
    }
    QVERIFY2(listening, qPrintable(QStringLiteral("rigctld did not accept connections: %1 %2")
                                       .arg(QString::fromLocal8Bit(rigctld.readAllStandardError()),
                                            QString::fromLocal8Bit(rigctld.readAllStandardOutput()))));

    logger::RadioController controller;
    QSignalSpy snapshots(&controller, &logger::RadioController::snapshotChanged);
    QVERIFY(snapshots.isValid());
    logger::RadioConfig config;
    config.transport = logger::RadioTransport::Tcp;
    config.modelId = 2;
    config.host = QStringLiteral("127.0.0.1");
    config.port = port;
    config.timeoutMs = 500;
    config.pollIntervalMs = 10000;
    config.enableCatPtt = true;
    controller.connectRadio(config);
    QTRY_VERIFY_WITH_TIMEOUT(
        std::any_of(snapshots.cbegin(), snapshots.cend(), [](const QList<QVariant> &args) {
            const auto snapshot = qvariant_cast<logger::RadioSnapshot>(args.first());
            return snapshot.state == logger::ConnectionState::Connected
                && snapshot.frequencyHz > 0;
        }), 7000);

    constexpr qint64 tunedFrequency = 14'025'000;
    controller.setFrequency(tunedFrequency);
    QTRY_VERIFY_WITH_TIMEOUT(
        std::any_of(snapshots.cbegin(), snapshots.cend(), [](const QList<QVariant> &args) {
            return qvariant_cast<logger::RadioSnapshot>(args.first()).frequencyHz
                == tunedFrequency;
        }), 7000);
    QSignalSpy results(&controller, &logger::RadioController::modeCompleted);
    QSignalSpy pttResults(&controller, &logger::RadioController::pttCompleted);
    rigctld.terminate();
    if (!rigctld.waitForFinished(3000)) {
        rigctld.kill();
        rigctld.waitForFinished(3000);
    }
    controller.setMode(17, logger::RadioMode::Usb, 0);
    controller.setPtt(18, false);
    controller.setPtt(19, true);
    QTRY_COMPARE_WITH_TIMEOUT(results.size(), 1, 10000);
    const auto result = qvariant_cast<logger::RadioModeResult>(results.at(0).at(0));
    QCOMPARE(result.requestId, quint64(17));
    QCOMPARE(result.outcome, logger::RadioCommandOutcome::Unknown);
    QVERIFY(!result.message.isEmpty());
    QTRY_COMPARE_WITH_TIMEOUT(pttResults.size(), 2, 10000);
    const auto pttResult = qvariant_cast<logger::RadioPttResult>(pttResults.at(0).at(0));
    QCOMPARE(pttResult.requestId, quint64(18));
    QCOMPARE(pttResult.outcome, logger::RadioCommandOutcome::Unknown);
    QVERIFY(!pttResult.message.isEmpty());
    const auto rejectedPtt = qvariant_cast<logger::RadioPttResult>(pttResults.at(1).at(0));
    QCOMPARE(rejectedPtt.requestId, quint64(19));
    QCOMPARE(rejectedPtt.outcome, logger::RadioCommandOutcome::Rejected);
    QVERIFY(!rejectedPtt.message.isEmpty());
    controller.disconnectRadio();
#endif
}

QTEST_GUILESS_MAIN(RadioServiceTest)
#include "test_radio_service.moc"
