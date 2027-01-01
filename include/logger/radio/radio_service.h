// SPDX-License-Identifier: GPL-3.0-only
/*
 * Copyright (C) 2026 Marcin SP6MI.
 */

#pragma once

#include "logger/domain/types.h"

#include <QObject>
#include <QThread>

#include <atomic>
#include <functional>
#include <memory>

class QTimer;

namespace logger {

enum class RadioBackendType {
    Hamlib,
    Mock
};

enum class RadioTransport {
    Serial,
    Tcp
};

enum class RadioMode {
    Cw, Cwr, Usb, Lsb, Fm, Am, Rtty, RttyReverse, PacketUsb, PacketLsb
};

enum class RadioCommandOutcome {
    // The backend returned success; actual radio state may still differ.
    Acknowledged,
    // The worker rejected the request before calling the backend.
    Rejected,
    // The backend failed; the radio may nevertheless have changed state.
    Unknown
};

struct RadioModeResult {
    quint64 requestId = 0;
    int vfo = 0;
    RadioMode mode = RadioMode::Usb;
    RadioCommandOutcome outcome = RadioCommandOutcome::Rejected;
    QString message;
    quint64 clientId = 0;
};

struct RadioPttResult {
    quint64 requestId = 0;
    bool on = false;
    RadioCommandOutcome outcome = RadioCommandOutcome::Rejected;
    QString message;
    quint64 clientId = 0;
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
    // Must be explicitly enabled before opening the radio. This selects CAT,
    // not serial RTS/DTR PTT, and is not a complete transmit safety mechanism.
    bool enableCatPtt = false;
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
    class Backend {
    public:
        virtual ~Backend() = default;
        virtual bool open(const RadioConfig &config, QString *error) = 0;
        virtual void close() = 0;
        virtual bool read(RadioSnapshot &snapshot, QString *error) = 0;
        virtual bool setFrequency(qint64 frequencyHz, int vfo, QString *error) = 0;
        virtual bool setVfoFocus(int vfo, QString *error) = 0;
        virtual bool setMode(RadioMode mode, int vfo, QString *error) = 0;
        virtual RadioCommandOutcome setPtt(bool on, QString *error) = 0;
    };
    using BackendFactory = std::function<std::unique_ptr<Backend>(const RadioConfig &)>;
    explicit RadioWorker(QObject *parent = nullptr,
                         std::shared_ptr<std::atomic<quint64>> pttGeneration = {},
                         BackendFactory backendFactory = {},
                         std::shared_ptr<std::atomic<quint64>> modeGeneration = {});
    ~RadioWorker() override;

public slots:
    void connectRadio(const logger::RadioConfig &config);
    void disconnectRadio();
    void connectRadioForGeneration(const logger::RadioConfig &config, quint64 generation);
    void disconnectRadioForGeneration(quint64 generation);
    void setFrequency(qint64 frequencyHz, int vfo = 0);
    void setVfoFocus(int vfo);
    void setMode(quint64 requestId, logger::RadioMode mode, int vfo, quint64 generation,
                 quint64 clientId = 0);
    void setPtt(quint64 requestId, bool on, quint64 generation, quint64 clientId = 0);
    void checkTxReady(quint64 clientId);

signals:
    void snapshotChanged(const logger::RadioSnapshot &snapshot);
    void snapshotForController(const logger::RadioSnapshot &snapshot, quint64 generation);
    void modeCompleted(const logger::RadioModeResult &result);
    void pttCompleted(const logger::RadioPttResult &result);
    void txReady(quint64 clientId, bool ready, const QString &error);

private slots:
    void pollRadio();

private:
    void markControlUncertain();
    Backend *m_backend = nullptr;
    QTimer *m_pollTimer = nullptr;
    bool m_controlUncertain = true;
    bool m_pttEnabled = false;
    bool m_pttMayBeOn = false;
    bool m_pttRecoveryRequired = false;
    quint64 m_connectionGeneration = 0;
    std::shared_ptr<std::atomic<quint64>> m_pttGeneration;
    BackendFactory m_backendFactory;
    std::shared_ptr<std::atomic<quint64>> m_modeGeneration;
};

class RadioController final : public QObject {
    Q_OBJECT

public:
    explicit RadioController(QObject *parent = nullptr,
                             RadioWorker::BackendFactory backendFactory = {});
    ~RadioController() override;

    void connectRadio(const RadioConfig &config);
    void disconnectRadio();
    void setFrequency(qint64 frequencyHz, int vfo = 0);
    void setVfoFocus(int vfo);
    // Controller-thread snapshot; an in-flight reconnect invalidates it.
    RadioSnapshot snapshot() const { return m_snapshot; }
    // Cooperative, controller-thread-only reservation. The barrier must complete
    // successfully before the owner can transmit. This does not arbitrate CW,
    // external programs or other connections to the same physical radio.
    bool reserveTx(quint64 clientId, QString &error);
    bool requestTxReady(quint64 clientId, QString &error);
    bool releaseTx(quint64 clientId, QString &error);
    // Acknowledged means the backend accepted the command, not verified radio state.
    // IDs and optional client tags are supplied by the caller. Tags isolate
    // replies, not radio access; callers must still arbitrate transmission.
    void setMode(quint64 requestId, RadioMode mode, int vfo, quint64 clientId = 0);
    // Invalidates pending mode changes without waiting for the backend. A
    // previously authorized call may still change the radio after cancellation.
    void cancelPendingModeChanges();
    // Low-level operation only. OFF invalidates pending ON requests; it cannot
    // interrupt a backend call already dispatched or prove the physical state.
    void setPtt(quint64 requestId, bool on, quint64 clientId = 0);
    // Invalidates pending ON without waiting for an already-dispatched call.
    void cancelPendingPttOn();

signals:
    void connectRequested(const logger::RadioConfig &config, quint64 generation);
    void disconnectRequested(quint64 generation);
    void tuneRequested(qint64 frequencyHz, int vfo);
    void focusRequested(int vfo);
    void modeRequested(quint64 requestId, logger::RadioMode mode, int vfo, quint64 generation,
                       quint64 clientId);
    void pttRequested(quint64 requestId, bool on, quint64 generation, quint64 clientId);
    void txReadyRequested(quint64 clientId);
    void txReady(quint64 clientId, bool ready, const QString &error);
    void txInterrupted(quint64 clientId);
    void controlRejected(const QString &message);
    void connectionInvalidated();
    void snapshotChanged(const logger::RadioSnapshot &snapshot);
    void modeCompleted(const logger::RadioModeResult &result);
    void pttCompleted(const logger::RadioPttResult &result);

private:
    QThread m_thread;
    std::shared_ptr<std::atomic<quint64>> m_pttGeneration;
    std::shared_ptr<std::atomic<quint64>> m_modeGeneration;
    RadioWorker *m_worker = nullptr;
    quint64 m_txOwner = 0;
    quint64 m_connectionGeneration = 0;
    RadioSnapshot m_snapshot;
};

} // namespace logger

Q_DECLARE_METATYPE(logger::RadioConfig)
Q_DECLARE_METATYPE(logger::RadioSnapshot)
Q_DECLARE_METATYPE(logger::RadioMode)
Q_DECLARE_METATYPE(logger::RadioModeResult)
Q_DECLARE_METATYPE(logger::RadioPttResult)
