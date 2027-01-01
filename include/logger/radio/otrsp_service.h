// SPDX-License-Identifier: GPL-3.0-only
/*
 * Copyright (C) 2026 Marcin SP6MI.
 */

#pragma once

#include "logger/domain/types.h"

#include <QMap>
#include <QObject>
#include <QQueue>
#include <QThread>

#include <memory>

class QIODevice;
class QSerialPort;
class QTcpSocket;
class QTimer;

namespace logger {

class SerialPortReservation;

enum class OtrspTransport {
    Serial,
    Tcp
};

enum class OtrspReceiveMode {
    FollowTransmit,
    RadioA,
    RadioB,
    Stereo,
    ReverseStereo
};

struct OtrspConfig {
    bool enabled = false;
    OtrspTransport transport = OtrspTransport::Serial;
    QString serialPort;
    QString host = QStringLiteral("127.0.0.1");
    int port = 9000;
    int timeoutMs = 1000;
    bool verifyTransmitFocus = true;
    bool autoConnect = false;
    OtrspReceiveMode receiveMode = OtrspReceiveMode::FollowTransmit;
    int auxiliaryPortA = 1;
    int auxiliaryPortB = 2;
    QMap<QString, int> auxiliaryBandValuesA;
    QMap<QString, int> auxiliaryBandValuesB;
};

struct OtrspStatus {
    ConnectionState state = ConnectionState::Disconnected;
    QString message;
    int transmitRadio = -1;
    QString receiveMode;
};

struct OtrspProbeResult {
    bool ok = false;
    QString message;
};

class OtrspLineParser final {
public:
    QVector<QByteArray> append(const QByteArray &bytes, QString *error = nullptr);
    void reset();

private:
    QByteArray m_buffer;
    bool m_discarding = false;
};

bool validateOtrspConfig(const OtrspConfig &config, QString *error = nullptr);
OtrspProbeResult probeOtrsp(const OtrspConfig &config, int timeoutMs = 3000);
QString otrspReceiveCommand(int radio, OtrspReceiveMode mode);
QString otrspModeCode(const QString &mode);
QString otrspBandFrequencyMHz(const QString &band);

class OtrspWorker final : public QObject {
    Q_OBJECT

public:
    explicit OtrspWorker(QObject *parent = nullptr);
    ~OtrspWorker() override;

public slots:
    void connectController(const logger::OtrspConfig &config);
    void disconnectController();
    void setOperatingFocus(quint64 requestId, int radio,
                           logger::OtrspReceiveMode receiveMode,
                           bool verifyTransmitFocus);
    void setRadioInformation(int radio, const QString &band, const QString &mode);
    void setAuxiliaryValue(int port, int value);

signals:
    void statusChanged(const logger::OtrspStatus &status);
    void transmitFocusReady(quint64 requestId, int radio, bool ready,
                            const QString &message);
    void abortRequested();

private slots:
    void readAvailableData();
    void queryTimedOut();
    void socketError();
    void serialError();

private:
    struct QueuedCommand {
        QByteArray bytes;
        QByteArray expectedReply;
        quint64 requestId = 0;
        int targetRadio = -1;
    };

    void transportConnected();
    void dispatchNextCommand();
    void processFrame(const QByteArray &frame);
    void setStatus(ConnectionState state, const QString &message);
    void failConnection(const QString &message);
    void closeTransport();
    bool writeCommand(const QByteArray &command);
    void enqueueCommand(const QString &command,
                        const QByteArray &expectedReply = {},
                        quint64 requestId = 0, int targetRadio = -1);
    QString receiveCommand(int radio, OtrspReceiveMode mode) const;

    OtrspConfig m_config;
    OtrspStatus m_status;
    QIODevice *m_device = nullptr;
    std::unique_ptr<SerialPortReservation> m_serialReservation;
    QSerialPort *m_serialPort = nullptr;
    QTcpSocket *m_tcpSocket = nullptr;
    QTimer *m_queryTimer = nullptr;
    OtrspLineParser m_parser;
    QQueue<QueuedCommand> m_commands;
    QueuedCommand m_waitingCommand;
    bool m_waitingForReply = false;
    QString m_lastBand[2];
    QString m_lastMode[2];
    int m_lastAuxiliaryValue[10]{};
    bool m_hasAuxiliaryValue[10]{};
};

class OtrspController final : public QObject {
    Q_OBJECT

public:
    explicit OtrspController(QObject *parent = nullptr);
    ~OtrspController() override;

    void connectController(const OtrspConfig &config);
    void disconnectController();
    quint64 setOperatingFocus(int radio, OtrspReceiveMode receiveMode,
                              bool verifyTransmitFocus);
    void setRadioInformation(int radio, const QString &band, const QString &mode);
    void setAuxiliaryValue(int port, int value);

signals:
    void connectRequested(const logger::OtrspConfig &config);
    void disconnectRequested();
    void focusRequested(quint64 requestId, int radio,
                        logger::OtrspReceiveMode receiveMode,
                        bool verifyTransmitFocus);
    void radioInformationRequested(int radio, const QString &band,
                                   const QString &mode);
    void auxiliaryValueRequested(int port, int value);
    void statusChanged(const logger::OtrspStatus &status);
    void transmitFocusReady(quint64 requestId, int radio, bool ready,
                            const QString &message);
    void abortRequested();

private:
    QThread m_thread;
    OtrspWorker *m_worker = nullptr;
    quint64 m_nextRequestId = 0;
};

} // namespace logger

Q_DECLARE_METATYPE(logger::OtrspConfig)
Q_DECLARE_METATYPE(logger::OtrspStatus)
Q_DECLARE_METATYPE(logger::OtrspReceiveMode)
