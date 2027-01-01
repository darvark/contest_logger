// SPDX-License-Identifier: GPL-3.0-only
/*
 * Copyright (C) 2026 Marcin SP6MI.
 */

#include "logger/radio/otrsp_service.h"

#include "logger/radio/band_plan.h"
#include "logger/serial/serial_port_reservation.h"

#include <QCoreApplication>
#include <QIODevice>
#include <QElapsedTimer>
#include <QSerialPort>
#include <QTcpSocket>
#include <QTimer>

#include <algorithm>
#include <iterator>

namespace logger {
namespace {

void setError(QString *error, const QString &message)
{
    if (error != nullptr) {
        *error = message;
    }
}

bool validAuxiliaryMap(const QMap<QString, int> &values)
{
    for (auto it = values.cbegin(); it != values.cend(); ++it) {
        if (!frequencyRangeForBand(it.key()).has_value()
            || it.value() < 0 || it.value() > 255) {
            return false;
        }
    }
    return true;
}

QString radioName(int radio)
{
    if (radio == 0) {
        return QStringLiteral("A");
    }
    if (radio == 1) {
        return QStringLiteral("B");
    }
    return QStringLiteral("unknown");
}

} // namespace

QVector<QByteArray> OtrspLineParser::append(const QByteArray &bytes, QString *error)
{
    setError(error, {});
    QVector<QByteArray> frames;
    for (const char byte : bytes) {
        if (byte == '\r') {
            if (!m_discarding && !m_buffer.isEmpty()) {
                frames.append(m_buffer);
            }
            m_buffer.clear();
            m_discarding = false;
            continue;
        }
        if (m_discarding) {
            continue;
        }
        if (m_buffer.size() >= 128) {
            m_buffer.clear();
            m_discarding = true;
            setError(error, QCoreApplication::translate(
                "logger::OtrspService", "OTRSP response exceeded 128 bytes."));
            continue;
        }
        if (byte != '\n') {
            m_buffer.append(byte);
        }
    }
    return frames;
}

void OtrspLineParser::reset()
{
    m_buffer.clear();
    m_discarding = false;
}

bool validateOtrspConfig(const OtrspConfig &config, QString *error)
{
    setError(error, {});
    if (config.transport == OtrspTransport::Serial
        && config.serialPort.trimmed().isEmpty()) {
        setError(error, QCoreApplication::translate(
            "logger::OtrspService",
            "Select a serial port for the OTRSP controller."));
        return false;
    }
    if (config.transport == OtrspTransport::Tcp
        && (config.host.trimmed().isEmpty()
            || config.port < 1 || config.port > 65535)) {
        setError(error, QCoreApplication::translate(
            "logger::OtrspService",
            "Enter a host and valid TCP port for the OTRSP controller."));
        return false;
    }
    if (config.timeoutMs < 100 || config.timeoutMs > 30000) {
        setError(error, QCoreApplication::translate(
            "logger::OtrspService",
            "OTRSP timeout must be between 100 and 30000 ms."));
        return false;
    }
    if (config.auxiliaryPortA < 1 || config.auxiliaryPortA > 9
        || config.auxiliaryPortB < 1 || config.auxiliaryPortB > 9) {
        setError(error, QCoreApplication::translate(
            "logger::OtrspService",
            "OTRSP auxiliary port numbers must be between 1 and 9."));
        return false;
    }
    if (!validAuxiliaryMap(config.auxiliaryBandValuesA)
        || !validAuxiliaryMap(config.auxiliaryBandValuesB)) {
        setError(error, QCoreApplication::translate(
            "logger::OtrspService",
            "OTRSP auxiliary mappings must use supported bands and values from 0 to 255."));
        return false;
    }
    return true;
}

OtrspProbeResult probeOtrsp(const OtrspConfig &config, int timeoutMs)
{
    OtrspProbeResult result;
    QString validationError;
    if (!validateOtrspConfig(config, &validationError)) {
        result.message = validationError;
        return result;
    }
    timeoutMs = qBound(100, timeoutMs, 30000);

    std::unique_ptr<SerialPortReservation> serialReservation;
    QSerialPort serial;
    QTcpSocket socket;
    QIODevice *device = nullptr;
    if (config.transport == OtrspTransport::Serial) {
        serialReservation = SerialPortReservation::acquire(
            config.serialPort.trimmed(), SerialPortUse::Existing, &result.message);
        if (!serialReservation) return result;
        serial.setPortName(config.serialPort.trimmed());
        serial.setBaudRate(QSerialPort::Baud9600);
        serial.setDataBits(QSerialPort::Data8);
        serial.setParity(QSerialPort::NoParity);
        serial.setStopBits(QSerialPort::OneStop);
        serial.setFlowControl(QSerialPort::NoFlowControl);
        if (!serial.open(QIODevice::ReadWrite)) {
            result.message = serial.errorString();
            return result;
        }
        device = &serial;
    } else {
        socket.connectToHost(config.host.trimmed(),
                             static_cast<quint16>(config.port));
        if (!socket.waitForConnected(timeoutMs)) {
            result.message = socket.errorString();
            return result;
        }
        device = &socket;
    }

    if (device->write("?\r", 2) != 2 || !device->waitForBytesWritten(timeoutMs)) {
        result.message = device->errorString().isEmpty()
            ? QCoreApplication::translate(
                  "logger::OtrspService",
                  "Unable to send the OTRSP ping.")
            : device->errorString();
        return result;
    }

    OtrspLineParser parser;
    QElapsedTimer elapsed;
    elapsed.start();
    while (elapsed.elapsed() < timeoutMs) {
        if (!device->waitForReadyRead(timeoutMs - static_cast<int>(elapsed.elapsed()))) {
            break;
        }
        const QVector<QByteArray> frames = parser.append(device->readAll());
        if (std::find(frames.cbegin(), frames.cend(), QByteArray("?")) != frames.cend()) {
            result.ok = true;
            result.message = QCoreApplication::translate(
                "logger::OtrspService",
                "OTRSP controller responded to ping.");
            return result;
        }
    }
    result.message = QCoreApplication::translate(
        "logger::OtrspService",
        "OTRSP controller did not respond to the ping.");
    return result;
}

QString otrspReceiveCommand(int radio, OtrspReceiveMode mode)
{
    const int selectedRadio = qBound(0, radio, 1);
    switch (mode) {
    case OtrspReceiveMode::FollowTransmit:
        return QStringLiteral("RX%1").arg(selectedRadio + 1);
    case OtrspReceiveMode::RadioA:
        return QStringLiteral("RX1");
    case OtrspReceiveMode::RadioB:
        return QStringLiteral("RX2");
    case OtrspReceiveMode::Stereo:
        return QStringLiteral("RX1S");
    case OtrspReceiveMode::ReverseStereo:
        return QStringLiteral("RX1R");
    }
    return QStringLiteral("RX%1").arg(selectedRadio + 1);
}

QString otrspModeCode(const QString &mode)
{
    const QString normalized = mode.trimmed().toUpper();
    if (normalized == QLatin1String("CW") || normalized == QLatin1String("CWR")) {
        return QStringLiteral("C");
    }
    if (normalized == QLatin1String("USB") || normalized == QLatin1String("SSB")) {
        return QStringLiteral("U");
    }
    if (normalized == QLatin1String("LSB")) {
        return QStringLiteral("L");
    }
    if (normalized == QLatin1String("RTTY") || normalized == QLatin1String("RTTYR")) {
        return QStringLiteral("R");
    }
    if (normalized == QLatin1String("FM")) {
        return QStringLiteral("F");
    }
    if (normalized == QLatin1String("AM")) {
        return QStringLiteral("A");
    }
    return QStringLiteral("X");
}

QString otrspBandFrequencyMHz(const QString &band)
{
    const auto range = frequencyRangeForBand(band);
    if (!range.has_value()) {
        return {};
    }
    QString mhz = QString::number(static_cast<double>(range->lowerHz) / 1'000'000.0,
                                  'f', 3);
    while (mhz.endsWith(QLatin1Char('0'))) {
        mhz.chop(1);
    }
    if (mhz.endsWith(QLatin1Char('.'))) {
        mhz.chop(1);
    }
    return mhz;
}

OtrspWorker::OtrspWorker(QObject *parent)
    : QObject(parent)
    , m_queryTimer(new QTimer(this))
{
    m_queryTimer->setSingleShot(true);
    connect(m_queryTimer, &QTimer::timeout,
            this, &OtrspWorker::queryTimedOut);
}

OtrspWorker::~OtrspWorker()
{
    disconnectController();
}

void OtrspWorker::connectController(const OtrspConfig &config)
{
    disconnectController();
    QString error;
    if (!validateOtrspConfig(config, &error)) {
        setStatus(ConnectionState::Error, error);
        return;
    }
    m_config = config;
    m_config.timeoutMs = qBound(100, config.timeoutMs, 30000);
    m_parser.reset();
    setStatus(ConnectionState::Connecting, tr("Connecting to OTRSP controller..."));

    if (m_config.transport == OtrspTransport::Serial) {
        m_serialReservation = SerialPortReservation::acquire(
            m_config.serialPort.trimmed(), SerialPortUse::Existing, &error);
        if (!m_serialReservation) {
            setStatus(ConnectionState::Error, error);
            return;
        }
        m_serialPort = new QSerialPort(this);
        m_serialPort->setPortName(m_config.serialPort.trimmed());
        m_serialPort->setBaudRate(QSerialPort::Baud9600);
        m_serialPort->setDataBits(QSerialPort::Data8);
        m_serialPort->setParity(QSerialPort::NoParity);
        m_serialPort->setStopBits(QSerialPort::OneStop);
        m_serialPort->setFlowControl(QSerialPort::NoFlowControl);
        if (!m_serialPort->open(QIODevice::ReadWrite)) {
            const QString message = m_serialPort->errorString();
            closeTransport();
            setStatus(ConnectionState::Error, message);
            return;
        }
        connect(m_serialPort, &QSerialPort::readyRead,
                this, &OtrspWorker::readAvailableData);
        // Do not release the reservation from inside a synchronous serial call.
        connect(m_serialPort, &QSerialPort::errorOccurred,
                this, &OtrspWorker::serialError, Qt::QueuedConnection);
        m_device = m_serialPort;
        transportConnected();
        return;
    }

    m_tcpSocket = new QTcpSocket(this);
    connect(m_tcpSocket, &QTcpSocket::connected,
            this, &OtrspWorker::transportConnected);
    connect(m_tcpSocket, &QTcpSocket::readyRead,
            this, &OtrspWorker::readAvailableData);
    connect(m_tcpSocket, &QTcpSocket::errorOccurred,
            this, &OtrspWorker::socketError);
    connect(m_tcpSocket, &QTcpSocket::disconnected, this, [this] {
        if (m_status.state == ConnectionState::Connected
            || m_status.state == ConnectionState::Connecting) {
            failConnection(tr("OTRSP controller disconnected."));
        }
    });
    m_device = m_tcpSocket;
    m_tcpSocket->connectToHost(m_config.host.trimmed(),
                               static_cast<quint16>(m_config.port));
}

void OtrspWorker::disconnectController()
{
    if (m_queryTimer != nullptr) {
        m_queryTimer->stop();
    }
    if (m_waitingForReply && m_waitingCommand.requestId != 0) {
        emit transmitFocusReady(m_waitingCommand.requestId,
                                m_waitingCommand.targetRadio, false,
                                tr("OTRSP controller disconnected before confirming transmit focus."));
    }
    while (!m_commands.isEmpty()) {
        const QueuedCommand command = m_commands.dequeue();
        if (command.requestId != 0) {
            emit transmitFocusReady(command.requestId, command.targetRadio, false,
                                    tr("OTRSP controller disconnected before applying focus."));
        }
    }
    m_waitingForReply = false;
    m_waitingCommand = {};
    m_parser.reset();
    closeTransport();
    m_status.transmitRadio = -1;
    m_status.receiveMode.clear();
    m_lastBand[0].clear();
    m_lastBand[1].clear();
    m_lastMode[0].clear();
    m_lastMode[1].clear();
    std::fill(std::begin(m_hasAuxiliaryValue), std::end(m_hasAuxiliaryValue), false);
    setStatus(ConnectionState::Disconnected, tr("OTRSP controller disconnected."));
}

void OtrspWorker::setOperatingFocus(quint64 requestId, int radio,
                                    OtrspReceiveMode receiveMode,
                                    bool verifyTransmitFocus)
{
    if (radio < 0 || radio > 1) {
        emit transmitFocusReady(requestId, radio, false,
                                tr("OTRSP radio selection must be Radio A or Radio B."));
        return;
    }
    if (m_status.state != ConnectionState::Connected || m_device == nullptr) {
        emit transmitFocusReady(requestId, radio, false,
                                tr("OTRSP controller is not connected."));
        return;
    }

    enqueueCommand(QStringLiteral("TX%1").arg(radio + 1));
    const QString rxCommand = receiveCommand(radio, receiveMode);
    m_status.receiveMode = rxCommand.mid(2);
    if (verifyTransmitFocus) {
        enqueueCommand(rxCommand);
        enqueueCommand(QStringLiteral("?TX"),
                       QStringLiteral("TX%1").arg(radio + 1).toLatin1(),
                       requestId, radio);
    } else {
        enqueueCommand(rxCommand, {}, requestId, radio);
    }
    dispatchNextCommand();
}

void OtrspWorker::setRadioInformation(int radio, const QString &band,
                                      const QString &mode)
{
    if (radio < 0 || radio > 1 || m_status.state != ConnectionState::Connected) {
        return;
    }
    const QString bandMhz = otrspBandFrequencyMHz(band);
    const QString modeValue = otrspModeCode(mode);
    if (!bandMhz.isEmpty() && m_lastBand[radio] != bandMhz) {
        enqueueCommand(QStringLiteral("BAND%1%2").arg(radio + 1).arg(bandMhz));
        m_lastBand[radio] = bandMhz;
    }
    if (m_lastMode[radio] != modeValue) {
        enqueueCommand(QStringLiteral("MODE%1%2").arg(radio + 1).arg(modeValue));
        m_lastMode[radio] = modeValue;
    }
    dispatchNextCommand();
}

void OtrspWorker::setAuxiliaryValue(int port, int value)
{
    if (m_status.state != ConnectionState::Connected
        || port < 1 || port > 9 || value < 0 || value > 255) {
        return;
    }
    if (m_hasAuxiliaryValue[port] && m_lastAuxiliaryValue[port] == value) {
        return;
    }
    enqueueCommand(QStringLiteral("AUX%1%2").arg(port).arg(value));
    m_lastAuxiliaryValue[port] = value;
    m_hasAuxiliaryValue[port] = true;
    dispatchNextCommand();
}

void OtrspWorker::transportConnected()
{
    if (m_device == nullptr) {
        return;
    }
    setStatus(ConnectionState::Connected, tr("OTRSP controller connected."));
    enqueueCommand(QStringLiteral("ERX1"));
    enqueueCommand(QStringLiteral("ETX1"));
    enqueueCommand(QStringLiteral("EAB1"));
    dispatchNextCommand();
}

void OtrspWorker::dispatchNextCommand()
{
    if (m_device == nullptr || m_status.state != ConnectionState::Connected
        || m_waitingForReply || m_commands.isEmpty()) {
        return;
    }
    const QueuedCommand command = m_commands.dequeue();
    if (!writeCommand(command.bytes)) {
        if (command.requestId != 0) {
            emit transmitFocusReady(command.requestId, command.targetRadio, false,
                                    tr("Unable to send OTRSP command."));
        }
        failConnection(m_device == nullptr
                           ? tr("OTRSP controller is not connected.")
                           : m_device->errorString());
        return;
    }
    if (!command.expectedReply.isEmpty()) {
        m_waitingCommand = command;
        m_waitingForReply = true;
        m_queryTimer->start(m_config.timeoutMs);
        return;
    }
    if (command.requestId != 0) {
        m_status.transmitRadio = command.targetRadio;
        emit transmitFocusReady(command.requestId, command.targetRadio, true,
                                tr("OTRSP focus command sent."));
        setStatus(ConnectionState::Connected,
                  tr("OTRSP transmit focus requested on Radio %1.")
                      .arg(radioName(command.targetRadio)));
    }
    QTimer::singleShot(0, this, &OtrspWorker::dispatchNextCommand);
}

void OtrspWorker::readAvailableData()
{
    if (m_device == nullptr) {
        return;
    }
    QString parserError;
    const QVector<QByteArray> frames = m_parser.append(m_device->readAll(), &parserError);
    if (!parserError.isEmpty()) {
        failConnection(parserError);
        return;
    }
    for (const QByteArray &frame : frames) {
        processFrame(frame);
    }
}

void OtrspWorker::processFrame(const QByteArray &frame)
{
    if (frame.startsWith('$')) {
        const QByteArray event = frame.mid(1);
        if (event == "AB") {
            setStatus(ConnectionState::Connected,
                      tr("OTRSP controller requested transmission abort."));
            emit abortRequested();
            return;
        }
        if (event.startsWith("TX") && event.size() == 3
            && (event.at(2) == '1' || event.at(2) == '2')) {
            m_status.transmitRadio = event.at(2) - '1';
            setStatus(ConnectionState::Connected,
                      tr("OTRSP transmit focus is Radio %1.")
                          .arg(radioName(m_status.transmitRadio)));
            return;
        }
        if (event.startsWith("RX")) {
            m_status.receiveMode = QString::fromLatin1(event.mid(2));
            setStatus(ConnectionState::Connected,
                      tr("OTRSP receive selection is %1.")
                          .arg(m_status.receiveMode));
            return;
        }
        return;
    }

    if (m_waitingForReply
        && (frame == m_waitingCommand.expectedReply
            || frame.startsWith("TX") || frame == "?TX")) {
        const QueuedCommand completed = m_waitingCommand;
        const bool matched = frame == completed.expectedReply;
        m_queryTimer->stop();
        m_waitingForReply = false;
        m_waitingCommand = {};
        if (frame.startsWith("TX") && frame.size() == 3
            && (frame.at(2) == '1' || frame.at(2) == '2')) {
            m_status.transmitRadio = frame.at(2) - '1';
        }
        if (completed.requestId != 0) {
            const QString message = matched
                ? tr("OTRSP transmit focus confirmed on Radio %1.")
                      .arg(radioName(completed.targetRadio))
                : frame == "?TX"
                    ? tr("The OTRSP device does not support transmit-focus queries.")
                    : tr("OTRSP reports transmit focus on Radio %1, not Radio %2.")
                          .arg(radioName(m_status.transmitRadio),
                               radioName(completed.targetRadio));
            emit transmitFocusReady(completed.requestId, completed.targetRadio,
                                    matched, message);
            setStatus(ConnectionState::Connected, message);
        }
        dispatchNextCommand();
        return;
    }

    if (frame.startsWith("TX") && frame.size() == 3
        && (frame.at(2) == '1' || frame.at(2) == '2')) {
        m_status.transmitRadio = frame.at(2) - '1';
        setStatus(ConnectionState::Connected,
                  tr("OTRSP transmit focus is Radio %1.")
                      .arg(radioName(m_status.transmitRadio)));
    } else if (frame.startsWith("RX")) {
        m_status.receiveMode = QString::fromLatin1(frame.mid(2));
        setStatus(ConnectionState::Connected,
                  tr("OTRSP receive selection is %1.").arg(m_status.receiveMode));
    }
}

void OtrspWorker::queryTimedOut()
{
    if (!m_waitingForReply) {
        return;
    }
    const QueuedCommand timedOut = m_waitingCommand;
    m_waitingForReply = false;
    m_waitingCommand = {};
    const QString message = tr("OTRSP transmit-focus query timed out.");
    if (timedOut.requestId != 0) {
        emit transmitFocusReady(timedOut.requestId, timedOut.targetRadio, false,
                                message);
    }
    setStatus(ConnectionState::Connected, message);
    dispatchNextCommand();
}

void OtrspWorker::socketError()
{
    if (m_tcpSocket != nullptr
        && m_tcpSocket->error() != QAbstractSocket::UnknownSocketError) {
        failConnection(m_tcpSocket->errorString());
    }
}

void OtrspWorker::serialError()
{
    if (m_serialPort != nullptr
        && m_serialPort->error() != QSerialPort::NoError) {
        failConnection(m_serialPort->errorString());
    }
}

void OtrspWorker::setStatus(ConnectionState state, const QString &message)
{
    m_status.state = state;
    m_status.message = message;
    emit statusChanged(m_status);
}

void OtrspWorker::failConnection(const QString &message)
{
    if (m_queryTimer != nullptr) {
        m_queryTimer->stop();
    }
    if (m_waitingForReply && m_waitingCommand.requestId != 0) {
        emit transmitFocusReady(m_waitingCommand.requestId,
                                m_waitingCommand.targetRadio, false, message);
    }
    m_waitingForReply = false;
    m_waitingCommand = {};
    while (!m_commands.isEmpty()) {
        const QueuedCommand command = m_commands.dequeue();
        if (command.requestId != 0) {
            emit transmitFocusReady(command.requestId, command.targetRadio, false,
                                    message);
        }
    }
    closeTransport();
    setStatus(ConnectionState::Error, message);
}

void OtrspWorker::closeTransport()
{
    if (m_serialPort != nullptr) {
        disconnect(m_serialPort, nullptr, this, nullptr);
        m_serialPort->close();
        m_serialPort->deleteLater();
        m_serialPort = nullptr;
    }
    m_serialReservation.reset();
    if (m_tcpSocket != nullptr) {
        disconnect(m_tcpSocket, nullptr, this, nullptr);
        m_tcpSocket->abort();
        m_tcpSocket->deleteLater();
        m_tcpSocket = nullptr;
    }
    m_device = nullptr;
}

bool OtrspWorker::writeCommand(const QByteArray &command)
{
    if (m_device == nullptr || command.isEmpty() || command.size() > 16) {
        return false;
    }
    QByteArray bytes = command;
    bytes.append('\r');
    return m_device->write(bytes) == bytes.size();
}

void OtrspWorker::enqueueCommand(const QString &command,
                                 const QByteArray &expectedReply,
                                 quint64 requestId, int targetRadio)
{
    m_commands.enqueue({command.toUtf8(), expectedReply, requestId, targetRadio});
}

QString OtrspWorker::receiveCommand(int radio, OtrspReceiveMode mode) const
{
    return otrspReceiveCommand(radio, mode);
}

OtrspController::OtrspController(QObject *parent)
    : QObject(parent)
    , m_worker(new OtrspWorker)
{
    qRegisterMetaType<OtrspConfig>();
    qRegisterMetaType<OtrspStatus>();
    qRegisterMetaType<OtrspReceiveMode>();
    m_worker->moveToThread(&m_thread);
    connect(this, &OtrspController::connectRequested,
            m_worker, &OtrspWorker::connectController, Qt::QueuedConnection);
    connect(this, &OtrspController::disconnectRequested,
            m_worker, &OtrspWorker::disconnectController, Qt::QueuedConnection);
    connect(this, &OtrspController::focusRequested,
            m_worker, &OtrspWorker::setOperatingFocus, Qt::QueuedConnection);
    connect(this, &OtrspController::radioInformationRequested,
            m_worker, &OtrspWorker::setRadioInformation, Qt::QueuedConnection);
    connect(this, &OtrspController::auxiliaryValueRequested,
            m_worker, &OtrspWorker::setAuxiliaryValue, Qt::QueuedConnection);
    connect(m_worker, &OtrspWorker::statusChanged,
            this, &OtrspController::statusChanged, Qt::QueuedConnection);
    connect(m_worker, &OtrspWorker::transmitFocusReady,
            this, &OtrspController::transmitFocusReady, Qt::QueuedConnection);
    connect(m_worker, &OtrspWorker::abortRequested,
            this, &OtrspController::abortRequested, Qt::QueuedConnection);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    m_thread.start();
}

OtrspController::~OtrspController()
{
    if (m_thread.isRunning()) {
        QMetaObject::invokeMethod(m_worker, "disconnectController",
                                  Qt::BlockingQueuedConnection);
        m_thread.quit();
        m_thread.wait();
    }
    m_worker = nullptr;
}

void OtrspController::connectController(const OtrspConfig &config)
{
    emit connectRequested(config);
}

void OtrspController::disconnectController()
{
    emit disconnectRequested();
}

quint64 OtrspController::setOperatingFocus(int radio,
                                           OtrspReceiveMode receiveMode,
                                           bool verifyTransmitFocus)
{
    const quint64 requestId = ++m_nextRequestId;
    emit focusRequested(requestId, radio, receiveMode, verifyTransmitFocus);
    return requestId;
}

void OtrspController::setRadioInformation(int radio, const QString &band,
                                          const QString &mode)
{
    emit radioInformationRequested(radio, band, mode);
}

void OtrspController::setAuxiliaryValue(int port, int value)
{
    emit auxiliaryValueRequested(port, value);
}

} // namespace logger
