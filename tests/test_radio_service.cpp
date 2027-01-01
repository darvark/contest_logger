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

#if defined(LOGGER_WITH_HAMLIB) && defined(__linux__)
#include <hamlib/rig.h>
#include <dlfcn.h>
#include <atomic>

namespace {
enum class FrequencyCacheFailure {
    None, Inspect, Disable, Read, Restore, InvalidFrequency, ModeRestore
};
struct FrequencyCacheTestState {
    std::atomic<bool> enabled{false};
    std::atomic<RIG *> rig{nullptr};
    std::atomic<int> timeout{60000};
    std::atomic<int> disableCalls{0};
    std::atomic<int> restoreCalls{0};
    std::atomic<int> freshReads{0};
    FrequencyCacheFailure failure = FrequencyCacheFailure::None;
} frequencyCacheTest;

template<typename Function>
Function hamlibFunction(const char *name)
{
    const auto function = reinterpret_cast<Function>(dlsym(RTLD_NEXT, name));
    Q_ASSERT(function != nullptr);
    return function;
}
}

// Interpose only during the cache tests; all other Hamlib tests use the library.
extern "C" int rig_set_mode(RIG *rig, vfo_t vfo, rmode_t mode, pbwidth_t width)
{
    static const auto real = hamlibFunction<decltype(&rig_set_mode)>("rig_set_mode");
    const int result = real(rig, vfo, mode, width);
    if (frequencyCacheTest.enabled && result == RIG_OK) frequencyCacheTest.rig = rig;
    return result;
}

extern "C" int rig_get_cache_timeout_ms(RIG *rig, hamlib_cache_t selection)
{
    static const auto real = hamlibFunction<decltype(&rig_get_cache_timeout_ms)>(
        "rig_get_cache_timeout_ms");
    if (frequencyCacheTest.enabled && frequencyCacheTest.rig == rig
        && selection == HAMLIB_CACHE_MODE
        && frequencyCacheTest.failure == FrequencyCacheFailure::ModeRestore) {
        return 60000;
    }
    if (frequencyCacheTest.enabled && frequencyCacheTest.rig == rig
        && selection == HAMLIB_CACHE_FREQ) {
        if (frequencyCacheTest.failure == FrequencyCacheFailure::Inspect)
            return -RIG_EINTERNAL;
        return frequencyCacheTest.timeout;
    }
    return real(rig, selection);
}

extern "C" int rig_set_cache_timeout_ms(RIG *rig, hamlib_cache_t selection, int ms)
{
    static const auto real = hamlibFunction<decltype(&rig_set_cache_timeout_ms)>(
        "rig_set_cache_timeout_ms");
    if (frequencyCacheTest.enabled && frequencyCacheTest.rig == rig
        && selection == HAMLIB_CACHE_MODE && ms != 0
        && frequencyCacheTest.failure == FrequencyCacheFailure::ModeRestore) {
        real(rig, selection, ms);
        return -RIG_EIO;
    }
    if (frequencyCacheTest.enabled && frequencyCacheTest.rig == rig
        && selection == HAMLIB_CACHE_FREQ) {
        if (ms == 0) {
            ++frequencyCacheTest.disableCalls;
            if (frequencyCacheTest.failure == FrequencyCacheFailure::Disable) return -RIG_EIO;
        } else {
            ++frequencyCacheTest.restoreCalls;
            if (frequencyCacheTest.failure == FrequencyCacheFailure::Restore) return -RIG_EIO;
        }
        frequencyCacheTest.timeout = ms;
        return RIG_OK;
    }
    return real(rig, selection, ms);
}

extern "C" int rig_get_freq(RIG *rig, vfo_t vfo, freq_t *freq)
{
    static const auto real = hamlibFunction<decltype(&rig_get_freq)>("rig_get_freq");
    if (frequencyCacheTest.enabled && frequencyCacheTest.rig == rig) {
        if (frequencyCacheTest.timeout == 0) {
            ++frequencyCacheTest.freshReads;
            if (frequencyCacheTest.failure == FrequencyCacheFailure::Read) return -RIG_EIO;
            *freq = frequencyCacheTest.failure == FrequencyCacheFailure::InvalidFrequency
                ? 0 : 7'123'456;
        } else {
            *freq = 14'025'000;
        }
        return RIG_OK;
    }
    return real(rig, vfo, freq);
}
#endif

class RadioServiceTest final : public QObject {
    Q_OBJECT

private slots:
    void connectsMockRadioOnWorkerThread();
    void disconnectsMockRadio();
    void tunesMockRadio();
    void managesIndependentVfosAndFocus();
    void oneRadioFailureDoesNotInterruptTheOther();
    void pollingResumesAfterExtendedPause();
    void mockProbeReportsCapabilities();
    void setsExactMockModes();
    void rejectsInvalidModeCommands();
    void reportsUncertainModeCommands_data();
    void reportsUncertainModeCommands();
    void invalidatesModeResultOnReconnect();
    void setsHamlibDummyMode();
#if defined(LOGGER_WITH_HAMLIB) && defined(__linux__)
    void confirmsFrequencyWithoutHamlibCache_data();
    void confirmsFrequencyWithoutHamlibCache();
#endif
#ifdef LOGGER_WITH_HAMLIB
    void rejectsInvalidModelWithReadableError();
    void rejectsMissingSerialDevicePath();
    void rejectsInvalidSerialBaudRate();
    void rejectsIncompatibleTransportModel();
#endif
    void connectsAndTunesHamlibDummy();
    void connectsAndTunesViaRigctld();
};

#if defined(LOGGER_WITH_HAMLIB) && defined(__linux__)
void RadioServiceTest::confirmsFrequencyWithoutHamlibCache_data()
{
    QTest::addColumn<int>("failure");
    QTest::addColumn<int>("timeout");
    QTest::newRow("fresh-frequency") << int(FrequencyCacheFailure::None) << 60000;
    QTest::newRow("always-cache") << int(FrequencyCacheFailure::None) << HAMLIB_CACHE_ALWAYS;
    QTest::newRow("inspect-error") << int(FrequencyCacheFailure::Inspect) << 60000;
    QTest::newRow("disable-error") << int(FrequencyCacheFailure::Disable) << 60000;
    QTest::newRow("read-error-restores-cache") << int(FrequencyCacheFailure::Read) << 60000;
    QTest::newRow("restore-error") << int(FrequencyCacheFailure::Restore) << 60000;
    QTest::newRow("mode-restore-error") << int(FrequencyCacheFailure::ModeRestore) << 60000;
    QTest::newRow("invalid-frequency-restores-cache") << int(FrequencyCacheFailure::InvalidFrequency)
                                                    << 60000;
}

void RadioServiceTest::confirmsFrequencyWithoutHamlibCache()
{
    QFETCH(int, failure);
    QFETCH(int, timeout);
    struct Reset {
        ~Reset() { frequencyCacheTest.enabled = false; frequencyCacheTest.rig = nullptr; }
    } reset;
    logger::RadioController controller;
    QSignalSpy finished(&controller, &logger::RadioController::modeCommandFinished);
    QSignalSpy snapshots(&controller, &logger::RadioController::snapshotChanged);
    logger::RadioConfig config;
    config.modelId = 1;
    config.devicePath = QStringLiteral("/dev/null");
    config.pollIntervalMs = 10000;
    controller.connectRadio(config);
    QTRY_VERIFY_WITH_TIMEOUT(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.constLast().first()).state
            == logger::ConnectionState::Connected, 5000);

    frequencyCacheTest.failure = static_cast<FrequencyCacheFailure>(failure);
    frequencyCacheTest.timeout = timeout;
    frequencyCacheTest.disableCalls = 0;
    frequencyCacheTest.restoreCalls = 0;
    frequencyCacheTest.freshReads = 0;
    frequencyCacheTest.enabled = true;
    const auto before = snapshots.size();
    const quint64 id = controller.setMode(QStringLiteral("USB"), 0);
    QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 5000);
    QCOMPARE(finished[0][0].toULongLong(), id);
    const bool success = frequencyCacheTest.failure == FrequencyCacheFailure::None;
    QCOMPARE(qvariant_cast<logger::RadioCommandResult>(finished[0][1]),
             success ? logger::RadioCommandResult::Acknowledged
                     : logger::RadioCommandResult::Unknown);
    const bool inspected = frequencyCacheTest.failure != FrequencyCacheFailure::Inspect
        && frequencyCacheTest.failure != FrequencyCacheFailure::ModeRestore;
    const bool disabled = inspected && frequencyCacheTest.failure != FrequencyCacheFailure::Disable;
    QCOMPARE(frequencyCacheTest.disableCalls.load(), inspected ? 1 : 0);
    QCOMPARE(frequencyCacheTest.restoreCalls.load(), disabled ? 1 : 0);
    QCOMPARE(frequencyCacheTest.freshReads.load(), disabled ? 1 : 0);
    if (frequencyCacheTest.failure != FrequencyCacheFailure::Restore)
        QCOMPARE(frequencyCacheTest.timeout.load(), timeout);
    if (success) {
        QCOMPARE(snapshots.size(), before + 1);
        const auto snapshot = qvariant_cast<logger::RadioSnapshot>(snapshots.constLast().first());
        QCOMPARE(snapshot.vfos.at(0).frequencyHz, qint64(7'123'456));
        QCOMPARE(snapshot.frequencyHz, qint64(7'123'456));
        QCOMPARE(snapshot.vfos.at(0).catMode, QStringLiteral("USB"));
    } else {
        QCOMPARE(snapshots.size(), before);
        QVERIFY(!finished[0][2].toString().isEmpty());
    }
}
#endif

void RadioServiceTest::setsExactMockModes()
{
    logger::RadioController controller;
    QSignalSpy snapshots(&controller, &logger::RadioController::snapshotChanged);
    QSignalSpy finished(&controller, &logger::RadioController::modeCommandFinished);
    logger::RadioSnapshot lastSnapshot;
    QString expectedMode;
    bool confirmedSnapshotBeforeFinished = false;
    connect(&controller, &logger::RadioController::snapshotChanged, &controller,
            [&lastSnapshot](const logger::RadioSnapshot &snapshot) { lastSnapshot = snapshot; });
    connect(&controller, &logger::RadioController::modeCommandFinished, &controller,
            [&](quint64, logger::RadioCommandResult result, const QString &) {
                confirmedSnapshotBeforeFinished =
                    result == logger::RadioCommandResult::Acknowledged
                    && lastSnapshot.state == logger::ConnectionState::Connected
                    && lastSnapshot.vfos.size() == 2
                    && lastSnapshot.vfos.at(1).catMode == expectedMode
                    && lastSnapshot.vfos.at(1).frequencyHz == 7'025'000;
            });
    logger::RadioConfig config;
    config.backend = logger::RadioBackendType::Mock;
    controller.connectRadio(config);
    QTRY_VERIFY_WITH_TIMEOUT(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.constLast().first()).state
            == logger::ConnectionState::Connected, 3000);
    QCOMPARE(qvariant_cast<logger::RadioSnapshot>(snapshots.constLast().first())
                 .vfos.at(0).catMode, QStringLiteral("CW"));

    const QStringList modes{QStringLiteral("USB"), QStringLiteral("LSB"),
                            QStringLiteral("PKTUSB"), QStringLiteral("PKTLSB"),
                            QStringLiteral("RTTY"), QStringLiteral("RTTYR")};
    quint64 previous = 0;
    for (const QString &mode : modes) {
        expectedMode = mode;
        confirmedSnapshotBeforeFinished = false;
        const quint64 id = controller.setMode(mode, 1);
        QVERIFY(id != 0 && id != previous);
        previous = id;
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 3000);
        QCOMPARE(finished[0][0].toULongLong(), id);
        QCOMPARE(qvariant_cast<logger::RadioCommandResult>(finished[0][1]),
                 logger::RadioCommandResult::Acknowledged);
        QVERIFY(confirmedSnapshotBeforeFinished);
        QVERIFY(finished[0][2].toString().isEmpty());
        const auto snapshot = qvariant_cast<logger::RadioSnapshot>(snapshots.constLast().first());
        QCOMPARE(snapshot.vfos.at(0).catMode, QStringLiteral("CW"));
        QCOMPARE(snapshot.vfos.at(1).catMode, mode);
        QCOMPARE(snapshot.mode, QStringLiteral("CW"));
        if (mode == QStringLiteral("PKTUSB") || mode == QStringLiteral("PKTLSB"))
            QCOMPARE(snapshot.vfos.at(1).mode, QStringLiteral("DATA"));
        if (mode == QStringLiteral("RTTYR"))
            QCOMPARE(snapshot.vfos.at(1).mode, QStringLiteral("RTTYR"));
        finished.clear();
    }
}

void RadioServiceTest::rejectsInvalidModeCommands()
{
    logger::RadioController controller;
    QSignalSpy finished(&controller, &logger::RadioController::modeCommandFinished);
    const quint64 disconnected = controller.setMode(QStringLiteral("USB"));
    QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 3000);
    QCOMPARE(finished[0][0].toULongLong(), disconnected);
    QCOMPARE(qvariant_cast<logger::RadioCommandResult>(finished[0][1]),
             logger::RadioCommandResult::Rejected);
    QVERIFY(!finished[0][2].toString().isEmpty());
    finished.clear();

    logger::RadioConfig config;
    config.backend = logger::RadioBackendType::Mock;
    controller.connectRadio(config);
    const quint64 invalidMode = controller.setMode(QStringLiteral("DATA"));
    const quint64 invalidVfo = controller.setMode(QStringLiteral("USB"), 2);
    const quint64 negativeVfo = controller.setMode(QStringLiteral("USB"), -1);
    QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 3, 3000);
    const quint64 ids[]{invalidMode, invalidVfo, negativeVfo};
    for (int i = 0; i < 3; ++i) {
        QCOMPARE(finished[i][0].toULongLong(), ids[i]);
        QCOMPARE(qvariant_cast<logger::RadioCommandResult>(finished[i][1]),
                 logger::RadioCommandResult::Rejected);
        QVERIFY(!finished[i][2].toString().isEmpty());
    }
}

void RadioServiceTest::reportsUncertainModeCommands_data()
{
    QTest::addColumn<int>("behavior");
    QTest::newRow("write-error") << int(logger::MockModeCommandBehavior::WriteError);
    QTest::newRow("read-error") << int(logger::MockModeCommandBehavior::ReadError);
    QTest::newRow("read-mismatch") << int(logger::MockModeCommandBehavior::ReadMismatch);
    QTest::newRow("snapshot-read-error") << int(logger::MockModeCommandBehavior::SnapshotReadError);
    QTest::newRow("snapshot-mode-mismatch") << int(logger::MockModeCommandBehavior::SnapshotReadMismatch);
    QTest::newRow("snapshot-invalid-frequency") << int(logger::MockModeCommandBehavior::SnapshotFrequencyInvalid);
}

void RadioServiceTest::reportsUncertainModeCommands()
{
    QFETCH(int, behavior);
    logger::RadioController controller;
    QSignalSpy finished(&controller, &logger::RadioController::modeCommandFinished);
    logger::RadioConfig config;
    config.backend = logger::RadioBackendType::Mock;
    config.mockModeCommandBehavior = static_cast<logger::MockModeCommandBehavior>(behavior);
    controller.connectRadio(config);
    const quint64 id = controller.setMode(QStringLiteral("PKTUSB"), 1);
    QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 3000);
    QCOMPARE(finished[0][0].toULongLong(), id);
    QCOMPARE(qvariant_cast<logger::RadioCommandResult>(finished[0][1]),
             logger::RadioCommandResult::Unknown);
    QVERIFY(!finished[0][2].toString().isEmpty());
}

void RadioServiceTest::invalidatesModeResultOnReconnect()
{
    logger::RadioController controller;
    QSignalSpy finished(&controller, &logger::RadioController::modeCommandFinished);
    logger::RadioConfig config;
    config.backend = logger::RadioBackendType::Mock;
    controller.connectRadio(config);
    const quint64 oldId = controller.setMode(QStringLiteral("USB"));
    controller.disconnectRadio();
    controller.connectRadio(config);
    const quint64 newId = controller.setMode(QStringLiteral("USB"));
    QVERIFY(oldId != newId);
    QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 2, 3000);
    QCOMPARE(finished[0][0].toULongLong(), oldId);
    QCOMPARE(qvariant_cast<logger::RadioCommandResult>(finished[0][1]),
             logger::RadioCommandResult::Unknown);
    QCOMPARE(finished[1][0].toULongLong(), newId);
    QCOMPARE(qvariant_cast<logger::RadioCommandResult>(finished[1][1]),
             logger::RadioCommandResult::Acknowledged);
}

void RadioServiceTest::setsHamlibDummyMode()
{
#ifndef LOGGER_WITH_HAMLIB
    QSKIP("Hamlib support is not compiled in");
#else
    logger::RadioController controller;
    QSignalSpy finished(&controller, &logger::RadioController::modeCommandFinished);
    QSignalSpy snapshots(&controller, &logger::RadioController::snapshotChanged);
    logger::RadioConfig config;
    config.modelId = 1;
    config.devicePath = QStringLiteral("/dev/null");
    controller.connectRadio(config);
    QTRY_VERIFY_WITH_TIMEOUT(!snapshots.isEmpty()
        && qvariant_cast<logger::RadioSnapshot>(snapshots.constLast().first()).state
            == logger::ConnectionState::Connected, 5000);
    const quint64 id = controller.setMode(QStringLiteral("PKTUSB"), 1);
    QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 5000);
    QCOMPARE(finished[0][0].toULongLong(), id);
    QCOMPARE(qvariant_cast<logger::RadioCommandResult>(finished[0][1]),
             logger::RadioCommandResult::Acknowledged);
    const auto snapshot = qvariant_cast<logger::RadioSnapshot>(snapshots.constLast().first());
    QCOMPARE(snapshot.vfos.at(1).catMode, QStringLiteral("PKTUSB"));
    QCOMPARE(snapshot.vfos.at(1).mode, QStringLiteral("DATA"));
#endif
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
    controller.disconnectRadio();
    rigctld.terminate();
    if (!rigctld.waitForFinished(3000)) {
        rigctld.kill();
        rigctld.waitForFinished(3000);
    }
#endif
}

QTEST_GUILESS_MAIN(RadioServiceTest)
#include "test_radio_service.moc"
