// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "logger/radio/radio_service.h"
#include "logger/rtty/rtty_audio_transmitter.h"
#include "logger/rtty/rtty_fsk_line_transmitter.h"
#include "logger/rtty/rtty_fsk_uart_transmitter.h"
#include "logger/rtty/rtty_tx_safety_guard.h"
#include "logger/rtty/rtty_tx_gate.h"

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QTimer>

namespace logger {

struct RttyAfskSessionConfig {
    RttyAudioTransmitterConfig audio;
    RadioMode mode = RadioMode::Usb;
    int leadMs = 100;
    int tailMs = 100;
    int commandTimeoutMs = 3000;
    int maxPttMs = 120000;
};

struct RttyFskSessionConfig {
    RttyFskConfig frame;
    double baud = 45.45;
    std::chrono::nanoseconds maxLateness = std::chrono::milliseconds(5);
    RadioMode mode = RadioMode::Rtty;
    int leadMs = 100;
    int tailMs = 100;
    int commandTimeoutMs = 3000;
    int maxPttMs = 120000;
};

bool validateRttyAfskSessionTiming(const RttyAfskSessionConfig &config, QString &error);
bool validateRttyFskSessionTiming(const RttyFskSessionConfig &config, QString &error);

enum class RttyTxSessionState {
    Idle, Preparing, SettingMode, Keying, Lead, Transmitting, Tail,
    Releasing, Finished, Cancelled, Failed, RecoveryRequired
};

struct RttyTxSessionSnapshot {
    RttyTxSessionState state = RttyTxSessionState::Idle;
    QString error;
    // Accepted for transmission, not confirmation of a physical signal.
    QString acceptedText;
};

// Experimental sequencing only; not connected to the UI. The controller
// reservation does not arbitrate CW, GTTY or other radio connections. The
// guard covers only cooperating sessions using the same safety directory. The
// FSK line must be exclusively owned and physically isolated from PTT before
// construction. Backend acknowledgements do not establish physical state.
// Methods and snapshot() belong to this object's thread. Aborting does not
// wait for the output or radio driver. Destruction may block on output cleanup.
class RttyTxSession final : public QObject {
public:
    explicit RttyTxSession(RadioController &radio,
                           std::unique_ptr<RttyTxSafetyGuard> safety,
                           std::unique_ptr<RttyAudioOutput> output = makeRttyAudioOutput(),
                           QObject *parent = nullptr);
    explicit RttyTxSession(RadioController &radio,
                           std::unique_ptr<RttyTxSafetyGuard> safety,
                           std::unique_ptr<RttyFskLine> line,
                           QObject *parent = nullptr);
    explicit RttyTxSession(RadioController &radio,
                           std::unique_ptr<RttyTxSafetyGuard> safety,
                           RttyFskLineTransmitter::LineFactory factory,
                           QObject *parent = nullptr);
    explicit RttyTxSession(RadioController &radio,
                           std::unique_ptr<RttyTxSafetyGuard> safety,
                           RttyFskUartTransmitter::PortFactory factory,
                           QObject *parent = nullptr);
    ~RttyTxSession() override;

    // Install before beginning a session. The gate must outlive this object.
    // The gate must outlive the session and is accessed only on its controller thread.
    bool setOperatorGate(RttyTxGate &gate, QString &error);
    bool begin(const RttyAfskSessionConfig &config, const std::string &text, QString &error);
    // Experimental streaming TX; accepted text is not confirmation of playback.
    bool beginDiddle(const RttyAfskSessionConfig &config, const std::string &initialText,
                     QString &error);
    bool appendDiddleText(const std::string &text, QString &accepted, QString &error);
    bool finishDiddle(QString &error);
    bool beginFsk(const RttyFskSessionConfig &config, const std::string &text, QString &error);
    bool beginFskDiddle(const RttyFskSessionConfig &config, const std::string &initialText,
                        QString &error);
    void abort();
    RttyTxSessionSnapshot snapshot() const { return m_snapshot; }
    // Progress is backend-dependent and is never a confirmation of RF.
    RttyTextProgress takeOutputText();

private:
    enum class OutputState { Stopped, Preparing, Prepared, Starting, Running, Draining, Stopping, Finished, Error };
    struct OutputSnapshot {
        OutputState state = OutputState::Stopped;
        std::string error;
        std::string acceptedText;
        double latencySeconds = 0;
    };

    bool beginImpl(const RttyAfskSessionConfig &config, const std::string &message,
                   bool diddle, const RttyFskSessionConfig *fsk, QString &error);
    bool beginFskImpl(const RttyFskSessionConfig &config, const std::string &message,
                      bool diddle, QString &error);
    OutputSnapshot outputSnapshot();
    static bool outputStopped(OutputState state);
    void requestOutputStop();
    bool startOutput(std::string &error);
    void setupRadio(RadioController &radio);
    void poll();
    void radioSnapshot(const RadioSnapshot &snapshot);
    void modeCompleted(const RadioModeResult &result);
    void pttCompleted(const RadioPttResult &result);
    void txReady(quint64 clientId, bool ready, const QString &error);
    void release(bool cancelled, const QString &error = {}, bool uncertain = false);
    void finishRelease();
    void releaseOperatorGate(bool settled, QString &error);

    QPointer<RadioController> m_radio;
    std::unique_ptr<RttyTxSafetyGuard> m_safety;
    std::unique_ptr<RttyAudioTransmitter> m_audio;
    std::unique_ptr<RttyFskLineTransmitter> m_fsk;
    std::unique_ptr<RttyFskUartTransmitter> m_uart;
    RttyTxGate *m_operatorGate = nullptr;
    bool m_operatorGateHeld = false;
    QTimer m_timer;
    QElapsedTimer m_phase;
    QElapsedTimer m_pttTime;
    RttyAfskSessionConfig m_config;
    RttyTxSessionSnapshot m_snapshot;
    QString m_expectedMode;
    qint64 m_frequencyHz = 0;
    qint64 m_lastFrequencyHz = 0;
    int m_lastFocusVfo = -1;
    quint64 m_clientId = 0;
    quint64 m_modeRequest = 0;
    quint64 m_onRequest = 0;
    quint64 m_offRequest = 0;
    int m_tailDurationMs = 0;
    bool m_radioConnected = false;
    bool m_barrierSettled = true;
    bool m_modeSettled = true;
    bool m_modeAcknowledged = false;
    bool m_modeVerified = false;
    bool m_onIssued = false;
    bool m_onSettled = true;
    bool m_offSettled = true;
    bool m_cancelled = false;
    bool m_failed = false;
    bool m_recoveryRequired = false;
};

} // namespace logger
