// SPDX-License-Identifier: GPL-3.0-only
/*
 * Copyright (C) 2026 Marcin SP6MI.
 */

#pragma once

#include "logger/domain/types.h"

#include <QObject>
#include <QThread>

class QTimer;

namespace logger {

enum class RadioBackendType {
    Hamlib,
    Mock
};

enum class RadioCommandResult {
    Acknowledged,
    Rejected,
    Unknown
};

enum class MockModeCommandBehavior {
    Normal,
    WriteError,
    ReadError,
    ReadMismatch,
    SnapshotReadError,
    SnapshotReadMismatch,
    SnapshotFrequencyInvalid
};

enum class RadioTransport {
    Serial,
    Tcp
};

enum class SerialControlState {
    Unchanged,
    On,
    Off
};

enum class SerialParity {
    None,
    Odd,
    Even,
    Mark,
    Space
};

enum class SerialHandshake {
    None,
    XonXoff,
    Hardware
};

struct RadioModel {
    int id = 0;
    QString name;
};

struct RadioConfig {
    RadioBackendType backend = RadioBackendType::Hamlib;
    RadioTransport transport = RadioTransport::Serial;
    int modelId = 1;
    QString devicePath;
    QString host = QStringLiteral("127.0.0.1");
    int port = 4532;
    int baudRate = 9600;
    int dataBits = 8;
    int stopBits = 1;
    SerialParity parity = SerialParity::None;
    SerialHandshake handshake = SerialHandshake::None;
    SerialControlState rtsState = SerialControlState::Unchanged;
    SerialControlState dtrState = SerialControlState::Unchanged;
    bool mockDualReceiveSupported = true;
    MockModeCommandBehavior mockModeCommandBehavior = MockModeCommandBehavior::Normal;
    int timeoutMs = 3000;
    int pollIntervalMs = 1000;
};

struct RadioSnapshot {
    ConnectionState state = ConnectionState::Disconnected;
    qint64 frequencyHz = 0;
    QString mode;
    QString message;
    QVector<Vfo> vfos;
    int focusVfo = 0;
    bool dualVfoSupported = false;
    bool dualReceiveSupported = false;
};

struct RadioProbeResult {
    bool ok = false;
    QString message;
    qint64 frequencyHz = 0;
    QString mode;
    int vfoCount = 0;
    bool dualVfo = false;
    bool dualReceive = false;
};

QVector<RadioModel> availableRadioModels();
RadioProbeResult probeRadio(const RadioConfig &config, int timeoutMs = 3000);

class RadioWorker final : public QObject {
    Q_OBJECT

public:
    class Backend;
    explicit RadioWorker(QObject *parent = nullptr);
    ~RadioWorker() override;

public slots:
    void connectRadio(const logger::RadioConfig &config);
    void disconnectRadio();
    void setFrequency(qint64 frequencyHz, int vfo = 0);
    void setVfoFocus(int vfo);
    void setMode(quint64 requestId, quint64 generation, const QString &mode, int vfo);

signals:
    void snapshotChanged(const logger::RadioSnapshot &snapshot);
    void modeCommandFinished(quint64 requestId, quint64 generation,
                             logger::RadioCommandResult result, const QString &error);

private slots:
    void pollRadio();

private:
    Backend *m_backend = nullptr;
    QTimer *m_pollTimer = nullptr;
};

class RadioController final : public QObject {
    Q_OBJECT

public:
    explicit RadioController(QObject *parent = nullptr);
    ~RadioController() override;

    void connectRadio(const RadioConfig &config);
    void disconnectRadio();
    void setFrequency(qint64 frequencyHz, int vfo = 0);
    void setVfoFocus(int vfo);
    // CAT names are case-sensitive. Acknowledged follows a matching VFO snapshot;
    // Unknown means the operation may have taken effect without confirmation.
    quint64 setMode(const QString &mode, int vfo = 0);

signals:
    void connectRequested(const logger::RadioConfig &config);
    void disconnectRequested();
    void tuneRequested(qint64 frequencyHz, int vfo);
    void focusRequested(int vfo);
    void modeRequested(quint64 requestId, quint64 generation, const QString &mode, int vfo);
    void snapshotChanged(const logger::RadioSnapshot &snapshot);
    void modeCommandFinished(quint64 requestId, logger::RadioCommandResult result,
                             const QString &error);

private:
    QThread m_thread;
    RadioWorker *m_worker = nullptr;
    quint64 m_nextRequestId = 0;
    quint64 m_connectionGeneration = 0;
};

} // namespace logger

Q_DECLARE_METATYPE(logger::RadioConfig)
Q_DECLARE_METATYPE(logger::RadioSnapshot)
Q_DECLARE_METATYPE(logger::RadioCommandResult)
