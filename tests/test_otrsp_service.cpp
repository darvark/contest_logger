// SPDX-License-Identifier: GPL-3.0-only
/*
 * Copyright (C) 2026 Marcin SP6MI.
 */

#include "logger/radio/otrsp_service.h"
#include "logger/cw/cw_keyer_service.h"
#include "logger/serial/rtty_fsk_serial_port.h"
#include "logger/serial/serial_port_reservation.h"
#include "../src/serial/rtty_fsk_serial_port_p.h"

#include <QElapsedTimer>
#include <QFile>
#include <QHostAddress>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <future>
#include <mutex>
#include <thread>

#ifdef Q_OS_LINUX
#include <fcntl.h>
#include <poll.h>
#include <pty.h>
#include <termios.h>
#include <unistd.h>
#endif

#ifdef Q_OS_LINUX
namespace {
struct TestPty {
    int master = -1;
    int slave = -1;
    char name[256]{};
    ~TestPty()
    {
        if (slave >= 0) close(slave);
        if (master >= 0) close(master);
    }
};

struct TestFskControlState {
    std::mutex mutex;
    std::condition_variable condition;
    std::vector<bool> writes;
    bool block = false;
    bool entered = false;
    bool release = false;
    int fd = -1;
};

class TestFskControl final : public logger::RttyFskSerialControl {
public:
    explicit TestFskControl(std::shared_ptr<TestFskControlState> state) : m_state(std::move(state)) {}
    bool setAsserted(bool asserted, std::string &error) override
    {
        std::unique_lock lock(m_state->mutex);
        error.clear();
        m_state->writes.push_back(asserted);
        m_state->entered = true;
        m_state->condition.notify_all();
        if (m_state->block) m_state->condition.wait(lock, [this] { return m_state->release; });
        return true;
    }
private:
    std::shared_ptr<TestFskControlState> m_state;
};
} // namespace
#endif

class OtrspServiceTest final : public QObject {
    Q_OBJECT

private slots:
    void parsesFragmentedCarriageReturnFrames();
    void rejectsOverlongFrames();
    void validatesSettingsAndConvertsBandAndMode();
    void sequencesTcpFocusMetadataAndAbortEvents();
    void rejectsUnconfirmedTransmitRadio();
    void probesTcpController();
#ifdef Q_OS_LINUX
    void probesSerialControllerThroughPseudoTerminal();
    void serialReservationsDetectAliasesAndUnknownPorts();
    void serialReservationsAreAtomic();
    void fskReservationBlocksSerialServices();
    void activeOtrspBlocksFskUntilDisconnect();
    void fskSerialPortRetainsHandleUntilWorkerStops();
    void fskSerialPortRejectsChangedDevice();
    void fskSerialPortRejectsUnsafeOrUnsupportedOpen();
#endif
};

void OtrspServiceTest::parsesFragmentedCarriageReturnFrames()
{
    logger::OtrspLineParser parser;
    QCOMPARE(parser.append("TX1\r$RX"), QVector<QByteArray>{QByteArray("TX1")});
    QCOMPARE(parser.append("1S\rRX2\r\n"), QVector<QByteArray>(
        {QByteArray("$RX1S"), QByteArray("RX2")}));
}

void OtrspServiceTest::rejectsOverlongFrames()
{
    logger::OtrspLineParser parser;
    QString error;
    const QByteArray oversized(130, 'X');
    QVERIFY(parser.append(oversized + "\rTX1\r", &error)
                == QVector<QByteArray>{QByteArray("TX1")});
    QVERIFY(error.contains(QStringLiteral("128")));
}

void OtrspServiceTest::validatesSettingsAndConvertsBandAndMode()
{
    logger::OtrspConfig config;
    QString error;
    QVERIFY(!logger::validateOtrspConfig(config, &error));
    QVERIFY(error.contains(QStringLiteral("serial port")));

    config.serialPort = QStringLiteral("/dev/ttyUSB0");
    config.auxiliaryBandValuesA.insert(QStringLiteral("20m"), 3);
    QVERIFY(logger::validateOtrspConfig(config, &error));
    config.auxiliaryBandValuesA.insert(QStringLiteral("20m"), 256);
    QVERIFY(!logger::validateOtrspConfig(config, &error));

    config.transport = logger::OtrspTransport::Tcp;
    config.host = QStringLiteral("127.0.0.1");
    config.port = 65535;
    config.auxiliaryBandValuesA.clear();
    QVERIFY(logger::validateOtrspConfig(config, &error));
    config.port = 65536;
    QVERIFY(!logger::validateOtrspConfig(config, &error));

    QCOMPARE(logger::otrspBandFrequencyMHz(QStringLiteral("160m")),
             QStringLiteral("1.8"));
    QCOMPARE(logger::otrspBandFrequencyMHz(QStringLiteral("2m")),
             QStringLiteral("144"));
    QCOMPARE(logger::otrspBandFrequencyMHz(QStringLiteral("unknown")), QString());
    QCOMPARE(logger::otrspModeCode(QStringLiteral("CWR")), QStringLiteral("C"));
    QCOMPARE(logger::otrspModeCode(QStringLiteral("SSB")), QStringLiteral("U"));
    QCOMPARE(logger::otrspModeCode(QStringLiteral("RTTY")), QStringLiteral("R"));
    QCOMPARE(logger::otrspModeCode(QStringLiteral("DATA")), QStringLiteral("X"));
    QCOMPARE(logger::otrspReceiveCommand(
                 0, logger::OtrspReceiveMode::FollowTransmit),
             QStringLiteral("RX1"));
    QCOMPARE(logger::otrspReceiveCommand(
                 1, logger::OtrspReceiveMode::FollowTransmit),
             QStringLiteral("RX2"));
    QCOMPARE(logger::otrspReceiveCommand(
                 1, logger::OtrspReceiveMode::Stereo),
             QStringLiteral("RX1S"));
    QCOMPARE(logger::otrspReceiveCommand(
                 0, logger::OtrspReceiveMode::ReverseStereo),
             QStringLiteral("RX1R"));
}

void OtrspServiceTest::sequencesTcpFocusMetadataAndAbortEvents()
{
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    logger::OtrspController controller;
    QSignalSpy statuses(&controller, &logger::OtrspController::statusChanged);
    QSignalSpy focusResults(&controller, &logger::OtrspController::transmitFocusReady);
    QSignalSpy aborts(&controller, &logger::OtrspController::abortRequested);
    QVERIFY(statuses.isValid());
    QVERIFY(focusResults.isValid());
    QVERIFY(aborts.isValid());

    QTcpSocket *device = nullptr;
    QByteArray input;
    QStringList commands;
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        device = server.nextPendingConnection();
        connect(device, &QTcpSocket::readyRead, &server, [&] {
            input.append(device->readAll());
            while (true) {
                const qsizetype end = input.indexOf('\r');
                if (end < 0) {
                    break;
                }
                const QByteArray command = input.left(end);
                input.remove(0, end + 1);
                commands.append(QString::fromLatin1(command));
                if (command == "?TX") {
                    device->write("TX1\r");
                }
            }
        });
    });

    logger::OtrspConfig config;
    config.transport = logger::OtrspTransport::Tcp;
    config.host = QStringLiteral("127.0.0.1");
    config.port = server.serverPort();
    config.timeoutMs = 500;
    controller.connectController(config);
    QTRY_VERIFY_WITH_TIMEOUT(device != nullptr, 2000);
    QTRY_VERIFY_WITH_TIMEOUT(std::any_of(
        statuses.cbegin(), statuses.cend(), [](const QList<QVariant> &arguments) {
            return qvariant_cast<logger::OtrspStatus>(arguments.first()).state
                == logger::ConnectionState::Connected;
        }), 2000);

    const quint64 request = controller.setOperatingFocus(
        0, logger::OtrspReceiveMode::FollowTransmit, true);
    QTRY_VERIFY_WITH_TIMEOUT(!focusResults.isEmpty(), 2000);
    const QList<QVariant> focus = focusResults.constLast();
    QCOMPARE(focus.at(0).toULongLong(), request);
    QCOMPARE(focus.at(1).toInt(), 0);
    QVERIFY(focus.at(2).toBool());
    QVERIFY(commands.contains(QStringLiteral("ERX1")));
    QVERIFY(commands.contains(QStringLiteral("ETX1")));
    QVERIFY(commands.contains(QStringLiteral("EAB1")));
    QVERIFY(commands.contains(QStringLiteral("TX1")));
    QVERIFY(commands.contains(QStringLiteral("RX1")));
    QVERIFY(commands.contains(QStringLiteral("?TX")));
    QCOMPARE(qvariant_cast<logger::OtrspStatus>(statuses.constLast().first())
                 .receiveMode,
             QStringLiteral("1"));

    controller.setRadioInformation(0, QStringLiteral("20m"), QStringLiteral("CW"));
    controller.setAuxiliaryValue(1, 3);
    QTRY_VERIFY_WITH_TIMEOUT(commands.contains(QStringLiteral("BAND114")),
                             2000);
    QTRY_VERIFY_WITH_TIMEOUT(commands.contains(QStringLiteral("MODE1C")),
                             2000);
    QTRY_VERIFY_WITH_TIMEOUT(commands.contains(QStringLiteral("AUX13")),
                             2000);

    device->write("$AB\r");
    QTRY_COMPARE_WITH_TIMEOUT(aborts.size(), 1, 2000);
    QCOMPARE(qvariant_cast<logger::OtrspStatus>(statuses.constLast().first()).state,
             logger::ConnectionState::Connected);
    controller.disconnectController();
    QTRY_VERIFY_WITH_TIMEOUT(
        qvariant_cast<logger::OtrspStatus>(statuses.constLast().first()).state
            == logger::ConnectionState::Disconnected,
        2000);
}

void OtrspServiceTest::rejectsUnconfirmedTransmitRadio()
{
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    logger::OtrspController controller;
    QSignalSpy results(&controller, &logger::OtrspController::transmitFocusReady);
    QVERIFY(results.isValid());

    QTcpSocket *device = nullptr;
    QByteArray input;
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        device = server.nextPendingConnection();
        connect(device, &QTcpSocket::readyRead, &server, [&] {
            input.append(device->readAll());
            if (input.contains("?TX\r")) {
                device->write("TX2\r");
                input.clear();
            }
        });
    });

    logger::OtrspConfig config;
    config.transport = logger::OtrspTransport::Tcp;
    config.host = QStringLiteral("127.0.0.1");
    config.port = server.serverPort();
    config.timeoutMs = 500;
    controller.connectController(config);
    QTRY_VERIFY_WITH_TIMEOUT(device != nullptr, 2000);
    const quint64 request = controller.setOperatingFocus(
        0, logger::OtrspReceiveMode::FollowTransmit, true);
    QTRY_VERIFY_WITH_TIMEOUT(!results.isEmpty(), 2000);
    const QList<QVariant> result = results.constLast();
    QCOMPARE(result.at(0).toULongLong(), request);
    QVERIFY(!result.at(2).toBool());
    QVERIFY(result.at(3).toString().contains(QStringLiteral("Radio B")));
    controller.disconnectController();
}

void OtrspServiceTest::probesTcpController()
{
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    std::promise<quint16> portPromise;
    std::thread responder([&server, &portPromise] {
        portPromise.set_value(server.serverPort());
    });
    responder.join();

    QTcpSocket *device = nullptr;
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        device = server.nextPendingConnection();
        connect(device, &QTcpSocket::readyRead, &server, [device] {
            const QByteArray bytes = device->readAll();
            if (bytes.contains("?\r")) {
                device->write("?\r");
            }
        });
    });

    logger::OtrspConfig config;
    config.transport = logger::OtrspTransport::Tcp;
    config.host = QStringLiteral("127.0.0.1");
    config.port = portPromise.get_future().get();
    config.timeoutMs = 1000;

    std::promise<logger::OtrspProbeResult> resultPromise;
    auto resultFuture = resultPromise.get_future();
    std::thread probe([&config, &resultPromise] {
        resultPromise.set_value(logger::probeOtrsp(config, config.timeoutMs));
    });
    QTRY_VERIFY_WITH_TIMEOUT(resultFuture.wait_for(std::chrono::milliseconds(0))
                                 == std::future_status::ready,
                             2000);
    probe.join();
    const logger::OtrspProbeResult result = resultFuture.get();
    QVERIFY2(result.ok, qPrintable(result.message));
    QVERIFY(device != nullptr);
}

#ifdef Q_OS_LINUX
void OtrspServiceTest::fskSerialPortRetainsHandleUntilWorkerStops()
{
    TestPty pty;
    QVERIFY(openpty(&pty.master, &pty.slave, pty.name, nullptr, nullptr) == 0);
    const QString path = QString::fromLocal8Bit(pty.name);
    logger::RttyFskSerialPortConfig config;
    config.path = path;
    config.confirmedNoPttWiring = true;
    auto state = std::make_shared<TestFskControlState>();
    state->block = true;
    QString error;
    auto line = logger::detail::openRttyFskSerialPort(
        config, error, [state](std::intptr_t fd, logger::RttyFskSerialPin, std::string &) {
            state->fd = static_cast<int>(fd);
            return std::make_unique<TestFskControl>(state);
        });
    QVERIFY2(line, qPrintable(error));
    auto transmitter = std::make_unique<logger::RttyFskLineTransmitter>(std::move(line));
    std::string txError;
    QVERIFY(transmitter->prepare({}, "E", 45.45, std::chrono::milliseconds(10), txError));
    bool entered;
    {
        std::unique_lock lock(state->mutex);
        entered = state->condition.wait_for(lock, std::chrono::seconds(2),
                                             [&] { return state->entered; });
        if (!entered) state->release = true;
    }
    if (!entered) state->condition.notify_all();
    QVERIFY(entered);
    transmitter->requestStop();
    const bool fdOpen = fcntl(state->fd, F_GETFD) >= 0;
    const bool stillReserved = !logger::SerialPortReservation::acquire(
        path, logger::SerialPortUse::Existing, &error);
    {
        std::lock_guard lock(state->mutex);
        state->release = true;
    }
    state->condition.notify_all();
    QVERIFY(fdOpen);
    QVERIFY(stillReserved);
    QTRY_COMPARE(transmitter->snapshot().state, logger::RttyFskLineState::Stopped);
    transmitter.reset();
    QCOMPARE(fcntl(state->fd, F_GETFD), -1);
    auto after = logger::SerialPortReservation::acquire(path, logger::SerialPortUse::Fsk, &error);
    QVERIFY2(after, qPrintable(error));
    std::lock_guard lock(state->mutex);
    QVERIFY(state->writes == (std::vector<bool>{false}));
}

void OtrspServiceTest::fskSerialPortRejectsChangedDevice()
{
    TestPty pty;
    QVERIFY(openpty(&pty.master, &pty.slave, pty.name, nullptr, nullptr) == 0);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString alias = directory.filePath(QStringLiteral("serial-alias"));
    QVERIFY(QFile::link(QString::fromLocal8Bit(pty.name), alias));
    logger::RttyFskSerialPortConfig config;
    config.path = alias;
    config.confirmedNoPttWiring = true;
    auto state = std::make_shared<TestFskControlState>();
    QString error;
    auto line = logger::detail::openRttyFskSerialPort(
        config, error, [state](std::intptr_t fd, logger::RttyFskSerialPin, std::string &) {
            state->fd = static_cast<int>(fd);
            return std::make_unique<TestFskControl>(state);
        });
    QVERIFY2(line, qPrintable(error));
    logger::RttyFskLineTransmitter transmitter(std::move(line));
    std::string txError;
    QVERIFY(transmitter.prepare({}, "E", 45.45, std::chrono::milliseconds(10), txError));
    QTRY_COMPARE(transmitter.snapshot().state, logger::RttyFskLineState::Prepared);
    QVERIFY(QFile::remove(alias));
    QVERIFY(QFile::link(QStringLiteral("/dev/null"), alias));
    QVERIFY(transmitter.start(txError));
    QTRY_COMPARE(transmitter.snapshot().state, logger::RttyFskLineState::Error);
    QVERIFY(transmitter.snapshot().error.find("changed") != std::string::npos);
    std::lock_guard lock(state->mutex);
    QVERIFY(state->writes == (std::vector<bool>{false}));
}

void OtrspServiceTest::fskSerialPortRejectsUnsafeOrUnsupportedOpen()
{
    TestPty pty;
    QVERIFY(openpty(&pty.master, &pty.slave, pty.name, nullptr, nullptr) == 0);
    logger::RttyFskSerialPortConfig config;
    config.path = QString::fromLocal8Bit(pty.name);
    QString error;
    QVERIFY(!logger::openRttyFskSerialPort(config, error));
    QVERIFY(error.contains(QStringLiteral("PTT")));
    config.confirmedNoPttWiring = true;
    config.pin = static_cast<logger::RttyFskSerialPin>(-1);
    QVERIFY(!logger::openRttyFskSerialPort(config, error));
    QVERIFY(error.contains(QStringLiteral("pin")));
    config.pin = logger::RttyFskSerialPin::Dtr;
    QVERIFY(!logger::openRttyFskSerialPort(config, error));
    QVERIFY(!error.isEmpty());
    auto after = logger::SerialPortReservation::acquire(
        config.path, logger::SerialPortUse::Fsk, &error);
    QVERIFY2(after, qPrintable(error));
}

void OtrspServiceTest::serialReservationsDetectAliasesAndUnknownPorts()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString alias = directory.filePath(QStringLiteral("serial-alias"));
    QVERIFY(QFile::link(QStringLiteral("/dev/null"), alias));
    QString error;
    auto first = logger::SerialPortReservation::acquire(
        QStringLiteral("/dev/null"), logger::SerialPortUse::Existing, &error);
    auto second = logger::SerialPortReservation::acquire(
        alias, logger::SerialPortUse::Existing, &error);
    QVERIFY(first && second);
    QVERIFY(!logger::SerialPortReservation::acquire(alias, logger::SerialPortUse::Fsk, &error));
    first.reset();
    QVERIFY(!logger::SerialPortReservation::acquire(alias, logger::SerialPortUse::Fsk, &error));
    second.reset();
    auto fsk = logger::SerialPortReservation::acquire(alias, logger::SerialPortUse::Fsk, &error);
    QVERIFY2(fsk, qPrintable(error));
    QVERIFY(!logger::SerialPortReservation::acquire(
        QStringLiteral("/dev/null"), logger::SerialPortUse::Existing, &error));
    QVERIFY(!logger::SerialPortReservation::acquire(alias, logger::SerialPortUse::Fsk, &error));
    QVERIFY(!logger::SerialPortReservation::acquire(
        QStringLiteral("unidentified"), logger::SerialPortUse::Existing, &error));
    auto other = logger::SerialPortReservation::acquire(
        QStringLiteral("/dev/zero"), logger::SerialPortUse::Fsk, &error);
    QVERIFY2(other, qPrintable(error));
    fsk.reset();
    other.reset();
    auto unknown = logger::SerialPortReservation::acquire(
        QStringLiteral("unidentified"), logger::SerialPortUse::Existing, &error);
    QVERIFY(unknown);
    QVERIFY(!logger::SerialPortReservation::acquire(alias, logger::SerialPortUse::Fsk, &error));
    unknown.reset();
    QVERIFY(!logger::SerialPortReservation::acquire(
        QStringLiteral("/dev/tty"), logger::SerialPortUse::Fsk, &error));
    QVERIFY(!logger::SerialPortReservation::acquire(
        QStringLiteral("unidentified"), logger::SerialPortUse::Fsk, &error));
}

void OtrspServiceTest::serialReservationsAreAtomic()
{
    std::atomic<int> ready{0};
    std::atomic<int> attempted{0};
    bool acquired[2]{};
    auto attempt = [&](int index) {
        ++ready;
        while (ready.load() != 2) std::this_thread::yield();
        QString error;
        auto reservation = logger::SerialPortReservation::acquire(
            QStringLiteral("/dev/null"), logger::SerialPortUse::Fsk, &error);
        acquired[index] = bool(reservation);
        ++attempted;
        while (attempted.load() != 2) std::this_thread::yield();
    };
    std::thread first(attempt, 0);
    std::thread second(attempt, 1);
    first.join();
    second.join();
    QVERIFY(acquired[0] != acquired[1]);
}

void OtrspServiceTest::fskReservationBlocksSerialServices()
{
    QString error;
    auto fsk = logger::SerialPortReservation::acquire(
        QStringLiteral("/dev/null"), logger::SerialPortUse::Fsk, &error);
    QVERIFY2(fsk, qPrintable(error));
    logger::OtrspConfig otrsp;
    otrsp.serialPort = QStringLiteral("/dev/null");
    const auto probe = logger::probeOtrsp(otrsp, 100);
    QVERIFY(!probe.ok);
    QVERIFY(probe.message.contains(QStringLiteral("FSK")));

    logger::OtrspWorker worker;
    QSignalSpy otrspStatuses(&worker, &logger::OtrspWorker::statusChanged);
    worker.connectController(otrsp);
    const auto otrspStatus = qvariant_cast<logger::OtrspStatus>(otrspStatuses.last().first());
    QCOMPARE(otrspStatus.state, logger::ConnectionState::Error);
    QVERIFY(otrspStatus.message.contains(QStringLiteral("FSK")));

    logger::CwKeyerWorker cw;
    QSignalSpy cwStatuses(&cw, &logger::CwKeyerWorker::statusChanged);
    logger::CwKeyerConfig cwConfig;
    cwConfig.type = logger::CwKeyerType::Serial;
    cwConfig.serialDevicePath = QStringLiteral("/dev/null");
    cw.connectKeyer(cwConfig);
    const auto cwStatus = qvariant_cast<logger::CwKeyerStatus>(cwStatuses.last().first());
    QVERIFY(cwStatus.error.contains(QStringLiteral("FSK")));

#ifdef LOGGER_WITH_HAMLIB
    logger::RadioConfig radio;
    radio.modelId = 1;
    radio.devicePath = QStringLiteral("/dev/null");
    const auto radioProbe = logger::probeRadio(radio);
    QVERIFY(!radioProbe.ok);
    QVERIFY(radioProbe.message.contains(QStringLiteral("FSK")));
    if (logger::inspectHamlibCwCapabilities(1).sendText) {
        cwConfig.type = logger::CwKeyerType::Hamlib;
        cwConfig.radio = radio;
        cw.connectKeyer(cwConfig);
        const auto hamlibStatus = qvariant_cast<logger::CwKeyerStatus>(cwStatuses.last().first());
        QVERIFY(hamlibStatus.error.contains(QStringLiteral("FSK")));
    }
#endif
    fsk.reset();
    otrsp.serialPort = QStringLiteral("/nonexistent/contest-logger-serial-port");
    worker.connectController(otrsp);
    auto afterFailure = logger::SerialPortReservation::acquire(
        QStringLiteral("/dev/null"), logger::SerialPortUse::Fsk, &error);
    QVERIFY2(afterFailure, qPrintable(error));
#ifdef LOGGER_WITH_HAMLIB
    afterFailure.reset();
    logger::RadioWorker radioWorker;
    QSignalSpy radioStatuses(&radioWorker, &logger::RadioWorker::snapshotChanged);
    radioWorker.connectRadio(radio);
    const auto radioStatus = qvariant_cast<logger::RadioSnapshot>(radioStatuses.last().first());
    QCOMPARE(radioStatus.state, logger::ConnectionState::Connected);
    QVERIFY(!logger::SerialPortReservation::acquire(
        QStringLiteral("/dev/null"), logger::SerialPortUse::Fsk, &error));
    radioWorker.disconnectRadio();
    auto afterDisconnect = logger::SerialPortReservation::acquire(
        QStringLiteral("/dev/null"), logger::SerialPortUse::Fsk, &error);
    QVERIFY2(afterDisconnect, qPrintable(error));
#endif
}

void OtrspServiceTest::activeOtrspBlocksFskUntilDisconnect()
{
    int master = -1;
    int slave = -1;
    char devicePath[256]{};
    QVERIFY(openpty(&master, &slave, devicePath, nullptr, nullptr) == 0);
    const QString path = QString::fromLocal8Bit(devicePath);
    logger::OtrspConfig config;
    config.serialPort = path;
    logger::OtrspWorker worker;
    QSignalSpy statuses(&worker, &logger::OtrspWorker::statusChanged);
    worker.connectController(config);
    const auto status = qvariant_cast<logger::OtrspStatus>(statuses.last().first());
    QString error;
    auto blocked = logger::SerialPortReservation::acquire(path, logger::SerialPortUse::Fsk, &error);
    worker.disconnectController();
    auto released = logger::SerialPortReservation::acquire(path, logger::SerialPortUse::Fsk, &error);
    close(slave);
    close(master);
    QCOMPARE(status.state, logger::ConnectionState::Connected);
    QVERIFY(!blocked);
    QVERIFY2(released, qPrintable(error));
}

void OtrspServiceTest::probesSerialControllerThroughPseudoTerminal()
{
    int master = -1;
    int slave = -1;
    char devicePath[256]{};
    QVERIFY(openpty(&master, &slave, devicePath, nullptr, nullptr) == 0);
    termios settings{};
    QVERIFY(tcgetattr(slave, &settings) == 0);
    cfmakeraw(&settings);
    QVERIFY(tcsetattr(slave, TCSANOW, &settings) == 0);

    logger::OtrspConfig config;
    config.serialPort = QString::fromLocal8Bit(devicePath);
    config.timeoutMs = 1000;
    std::promise<QByteArray> requestPromise;
    auto requestFuture = requestPromise.get_future();
    std::promise<bool> reservationPromise;
    auto reservationFuture = reservationPromise.get_future();
    std::thread responder([master, path = config.serialPort, &requestPromise, &reservationPromise] {
        char buffer[16]{};
        QByteArray request;
        pollfd descriptor{master, POLLIN, 0};
        while (!request.contains('\r') && poll(&descriptor, 1, 1500) > 0) {
            const ssize_t count = read(master, buffer, sizeof(buffer));
            if (count <= 0) {
                break;
            }
            request.append(buffer, static_cast<qsizetype>(count));
        }
        requestPromise.set_value(request);
        QString error;
        auto fsk = logger::SerialPortReservation::acquire(path, logger::SerialPortUse::Fsk, &error);
        reservationPromise.set_value(!fsk);
        if (request.contains("?\r")) {
            write(master, "?\r", 2);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        close(master);
    });
    const logger::OtrspProbeResult result = logger::probeOtrsp(config, 1000);
    close(slave);
    responder.join();
    QVERIFY2(result.ok,
             qPrintable(QStringLiteral("%1 (%2; sent %3)")
                            .arg(result.message, config.serialPort,
                                 QString::fromLatin1(requestFuture.get()))));
    QVERIFY(reservationFuture.get());
}
#endif

QTEST_GUILESS_MAIN(OtrspServiceTest)
#include "test_otrsp_service.moc"
