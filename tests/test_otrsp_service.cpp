// SPDX-License-Identifier: GPL-3.0-only
/*
 * Copyright (C) 2026 Marcin SP6MI.
 */

#include "logger/radio/otrsp_service.h"

#include <QElapsedTimer>
#include <QHostAddress>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QtTest>

#include <algorithm>
#include <future>
#include <thread>

#ifdef Q_OS_LINUX
#include <poll.h>
#include <pty.h>
#include <termios.h>
#include <unistd.h>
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
    std::thread responder([master, &requestPromise] {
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
}
#endif

QTEST_GUILESS_MAIN(OtrspServiceTest)
#include "test_otrsp_service.moc"
