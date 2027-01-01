// SPDX-License-Identifier: GPL-3.0-only
#include "logger/rtty/rtty_tx_session.h"

#include <QCoreApplication>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace logger {
namespace {

QString text(const char *source)
{
    return QCoreApplication::translate("logger::RttyAfskSession", source);
}

QString modeName(RadioMode mode)
{
    switch (mode) {
    case RadioMode::Usb: return QStringLiteral("USB");
    case RadioMode::Lsb: return QStringLiteral("LSB");
    case RadioMode::PacketUsb: return QStringLiteral("DATA");
    case RadioMode::PacketLsb: return QStringLiteral("PKTLSB");
    case RadioMode::Rtty: return QStringLiteral("RTTY");
    case RadioMode::RttyReverse: return QStringLiteral("RTTYR");
    default: return {};
    }
}

bool active(RttyTxSessionState state)
{
    return state != RttyTxSessionState::Idle
        && state != RttyTxSessionState::Finished
        && state != RttyTxSessionState::Cancelled
        && state != RttyTxSessionState::Failed
        && state != RttyTxSessionState::RecoveryRequired;
}

quint64 nextRequest()
{
    static std::atomic<quint64> next{1};
    return next.fetch_add(1);
}

} // namespace

bool validateSessionTiming(const RttyAfskSessionConfig &config, bool fsk, QString &error)
{
    error.clear();
    const bool fskMode = config.mode == RadioMode::Rtty || config.mode == RadioMode::RttyReverse;
    if (modeName(config.mode).isEmpty() || fskMode != fsk
        || config.leadMs < 0 || config.leadMs > 10000
        || config.tailMs < 0 || config.tailMs > 10000
        || config.commandTimeoutMs < 100 || config.commandTimeoutMs > 30000
        || config.maxPttMs < 100 || config.maxPttMs > 600000
        || config.leadMs + config.tailMs >= config.maxPttMs) {
        error = text("Invalid RTTY TX timing or radio mode.");
        return false;
    }
    return true;
}

bool validateRttyAfskSessionTiming(const RttyAfskSessionConfig &config, QString &error)
{
    return validateSessionTiming(config, false, error);
}

bool validateRttyFskSessionTiming(const RttyFskSessionConfig &config, QString &error)
{
    RttyAfskSessionConfig common;
    common.mode = config.mode;
    common.leadMs = config.leadMs;
    common.tailMs = config.tailMs;
    common.commandTimeoutMs = config.commandTimeoutMs;
    common.maxPttMs = config.maxPttMs;
    return validateSessionTiming(common, true, error);
}

RttyTxSession::RttyTxSession(RadioController &radio,
                             std::unique_ptr<RttyTxSafetyGuard> safety,
                             std::unique_ptr<RttyAudioOutput> output, QObject *parent)
    : QObject(parent), m_radio(&radio), m_safety(std::move(safety)),
      m_audio(std::make_unique<RttyAudioTransmitter>(std::move(output)))
{
    setupRadio(radio);
}

RttyTxSession::RttyTxSession(RadioController &radio,
                             std::unique_ptr<RttyTxSafetyGuard> safety,
                             std::unique_ptr<RttyFskLine> line, QObject *parent)
    : QObject(parent), m_radio(&radio), m_safety(std::move(safety)),
      m_fsk(std::make_unique<RttyFskLineTransmitter>(std::move(line)))
{
    setupRadio(radio);
}

RttyTxSession::RttyTxSession(RadioController &radio,
                             std::unique_ptr<RttyTxSafetyGuard> safety,
                             RttyFskLineTransmitter::LineFactory factory, QObject *parent)
    : QObject(parent), m_radio(&radio), m_safety(std::move(safety)),
      m_fsk(std::make_unique<RttyFskLineTransmitter>(std::move(factory)))
{
    setupRadio(radio);
}

RttyTxSession::RttyTxSession(RadioController &radio,
                             std::unique_ptr<RttyTxSafetyGuard> safety,
                             RttyFskUartTransmitter::PortFactory factory, QObject *parent)
    : QObject(parent), m_radio(&radio), m_safety(std::move(safety)),
      m_uart(std::make_unique<RttyFskUartTransmitter>(std::move(factory)))
{
    setupRadio(radio);
}

void RttyTxSession::setupRadio(RadioController &radio)
{
    if (!m_safety) throw std::invalid_argument("RTTY TX safety guard must not be null");
    m_clientId = nextRequest();
    connect(&radio, &RadioController::snapshotChanged, this, &RttyTxSession::radioSnapshot);
    connect(&radio, &RadioController::connectionInvalidated, this, [this] {
        m_radioConnected = false;
        m_lastFrequencyHz = 0;
        m_lastFocusVfo = -1;
    });
    connect(&radio, &RadioController::modeCompleted, this, &RttyTxSession::modeCompleted);
    connect(&radio, &RadioController::pttCompleted, this, &RttyTxSession::pttCompleted);
    connect(&radio, &RadioController::txReady, this, &RttyTxSession::txReady);
    connect(&radio, &RadioController::txInterrupted, this, [this](quint64 clientId) {
        if (clientId == m_clientId && active(m_snapshot.state))
            release(true, text("RTTY TX was interrupted by an external PTT OFF."));
    });
    connect(&radio, &QObject::destroyed, this, [this] {
        m_radioConnected = false;
        if (active(m_snapshot.state)) release(true, text("Radio control was lost."), true);
    });
    radioSnapshot(radio.snapshot());
    m_timer.setInterval(10);
    connect(&m_timer, &QTimer::timeout, this, &RttyTxSession::poll);
    m_timer.start();
}

RttyTxSession::~RttyTxSession()
{
    abort();
    QString error;
    releaseOperatorGate(false, error);
}

bool RttyTxSession::setOperatorGate(RttyTxGate &gate, QString &error)
{
    error.clear();
    if (m_operatorGate || m_snapshot.state != RttyTxSessionState::Idle) {
        error = text("RTTY TX operator gate must be set before the session starts.");
        return false;
    }
    m_operatorGate = &gate;
    return true;
}

void RttyTxSession::releaseOperatorGate(bool settled, QString &error)
{
    if (!m_operatorGateHeld) return;
    QString gateError;
    const bool released = m_operatorGate->releaseNative(m_clientId, settled, gateError);
    m_operatorGateHeld = false;
    if (!released) {
        m_recoveryRequired = true;
        if (!error.isEmpty()) error += QStringLiteral("; ");
        error += gateError;
    }
}

bool RttyTxSession::begin(const RttyAfskSessionConfig &config, const std::string &message,
                            QString &error)
{
    return beginImpl(config, message, false, nullptr, error);
}

bool RttyTxSession::beginDiddle(const RttyAfskSessionConfig &config,
                                  const std::string &initialText, QString &error)
{
    return beginImpl(config, initialText, true, nullptr, error);
}

bool RttyTxSession::beginFsk(const RttyFskSessionConfig &config,
                             const std::string &message, QString &error)
{
    return beginFskImpl(config, message, false, error);
}

bool RttyTxSession::beginFskDiddle(const RttyFskSessionConfig &config,
                                   const std::string &message, QString &error)
{
    return beginFskImpl(config, message, true, error);
}

bool RttyTxSession::beginFskImpl(const RttyFskSessionConfig &config,
                                 const std::string &message, bool diddle, QString &error)
{
    RttyAfskSessionConfig common;
    common.mode = config.mode;
    common.leadMs = config.leadMs;
    common.tailMs = config.tailMs;
    common.commandTimeoutMs = config.commandTimeoutMs;
    common.maxPttMs = config.maxPttMs;
    return beginImpl(common, message, diddle, &config, error);
}

bool RttyTxSession::beginImpl(const RttyAfskSessionConfig &config, const std::string &message,
                              bool diddle, const RttyFskSessionConfig *fsk, QString &error)
{
    error.clear();
    if ((fsk && !m_fsk && !m_uart) || (!fsk && !m_audio)) {
        error = text("RTTY TX output does not match the requested mode.");
        return false;
    }
    if (active(m_snapshot.state) || m_snapshot.state == RttyTxSessionState::RecoveryRequired) {
        error = text("RTTY TX is active or requires recovery.");
        return false;
    }
    if (!m_radio || !m_radioConnected) {
        error = text("Radio is not connected.");
        return false;
    }
    if (m_lastFrequencyHz <= 0 || m_lastFocusVfo != 0) {
        error = text("Radio A frequency or focus is unavailable.");
        return false;
    }
    if (!validateSessionTiming(config, fsk != nullptr, error)) return false;
    const QString expected = modeName(config.mode);
    if (m_operatorGate) {
        if (!m_operatorGate->acquireNative(m_clientId, error)) return false;
        m_operatorGateHeld = true;
    }
    if (!m_safety->acquire(error)) {
        releaseOperatorGate(false, error);
        if (m_recoveryRequired) {
            m_snapshot.state = RttyTxSessionState::RecoveryRequired;
            m_snapshot.error = error;
        }
        return false;
    }
    if (!m_radio->reserveTx(m_clientId, error)) {
        QString guardError;
        if (!m_safety->finishClean(guardError)) {
            error += QStringLiteral("; ") + guardError;
            m_snapshot.state = RttyTxSessionState::RecoveryRequired;
            m_snapshot.error = error;
        }
        releaseOperatorGate(m_snapshot.state != RttyTxSessionState::RecoveryRequired, error);
        if (m_recoveryRequired) {
            m_snapshot.state = RttyTxSessionState::RecoveryRequired;
            m_snapshot.error = error;
        }
        return false;
    }
    std::string outputError;
    const bool prepared = fsk ? (m_uart
        ? (diddle ? m_uart->prepareDiddle(fsk->frame, message, fsk->baud, outputError)
                  : m_uart->prepare(fsk->frame, message, fsk->baud, outputError))
        : (diddle ? m_fsk->prepareDiddle(fsk->frame, message, fsk->baud, fsk->maxLateness, outputError)
                  : m_fsk->prepare(fsk->frame, message, fsk->baud, fsk->maxLateness, outputError)))
        : diddle ? m_audio->prepareDiddle(config.audio, message, outputError)
                 : m_audio->prepare(config.audio, message, outputError);
    if (!prepared) {
        error = QString::fromStdString(outputError);
        QString guardError;
        if (!m_safety->finishClean(guardError)) {
            error += QStringLiteral("; ") + guardError;
            m_snapshot.state = RttyTxSessionState::RecoveryRequired;
            m_snapshot.error = error;
        } else {
            QString releaseError;
            if (!m_radio->releaseTx(m_clientId, releaseError)) {
                error += QStringLiteral("; ") + releaseError;
                m_snapshot.state = RttyTxSessionState::RecoveryRequired;
                m_snapshot.error = error;
            }
        }
        releaseOperatorGate(m_snapshot.state != RttyTxSessionState::RecoveryRequired, error);
        if (m_recoveryRequired) {
            m_snapshot.state = RttyTxSessionState::RecoveryRequired;
            m_snapshot.error = error;
        }
        return false;
    }
    m_config = config;
    m_expectedMode = expected;
    m_snapshot = {RttyTxSessionState::Preparing, {},
                  QString::fromStdString(outputSnapshot().acceptedText)};
    m_frequencyHz = m_lastFrequencyHz;
    m_modeRequest = m_onRequest = m_offRequest = 0;
    m_barrierSettled = false;
    m_modeSettled = m_onSettled = m_offSettled = true;
    m_modeAcknowledged = m_modeVerified = m_onIssued = false;
    m_cancelled = m_failed = m_recoveryRequired = false;
    m_phase.restart();
    QString barrierError;
    if (!m_radio->requestTxReady(m_clientId, barrierError)) {
        m_barrierSettled = true;
        release(true, barrierError, true);
    }
    return true;
}

bool RttyTxSession::appendDiddleText(const std::string &message, QString &accepted, QString &error)
{
    accepted.clear();
    error.clear();
    if (!active(m_snapshot.state) || m_snapshot.state == RttyTxSessionState::Releasing
        || m_snapshot.state == RttyTxSessionState::Tail) {
        error = text("RTTY TX is not accepting text.");
        return false;
    }
    std::string outputAccepted;
    std::string outputError;
    const bool appended = m_audio ? m_audio->appendDiddleText(message, outputAccepted, outputError)
        : m_uart ? m_uart->appendDiddleText(message, outputAccepted, outputError)
                 : m_fsk->appendDiddleText(message, outputAccepted, outputError);
    if (!appended) {
        error = QString::fromStdString(outputError);
        return false;
    }
    accepted = QString::fromStdString(outputAccepted);
    return true;
}

bool RttyTxSession::finishDiddle(QString &error)
{
    error.clear();
    if (!active(m_snapshot.state) || m_snapshot.state == RttyTxSessionState::Releasing
        || m_snapshot.state == RttyTxSessionState::Tail) {
        error = text("RTTY TX cannot be finished.");
        return false;
    }
    std::string outputError;
    const bool finished = m_audio ? m_audio->finishDiddle(outputError)
        : m_uart ? m_uart->finishDiddle(outputError) : m_fsk->finishDiddle(outputError);
    if (!finished) {
        error = QString::fromStdString(outputError);
        return false;
    }
    return true;
}

RttyTextProgress RttyTxSession::takeOutputText()
{
    if (m_audio) return m_audio->takeSubmittedText();
    if (m_uart) return m_uart->takeOutputText();
    return m_fsk->takeOutputText();
}

RttyTxSession::OutputSnapshot RttyTxSession::outputSnapshot()
{
    if (m_audio) {
        const auto audio = m_audio->snapshot();
        OutputSnapshot result;
        result.error = audio.error;
        result.acceptedText = audio.acceptedText;
        result.latencySeconds = audio.outputLatencySeconds;
        switch (audio.state) {
        case RttyAudioTransmitterState::Stopped: result.state = OutputState::Stopped; break;
        case RttyAudioTransmitterState::Preparing: result.state = OutputState::Preparing; break;
        case RttyAudioTransmitterState::Prepared: result.state = OutputState::Prepared; break;
        case RttyAudioTransmitterState::Starting: result.state = OutputState::Starting; break;
        case RttyAudioTransmitterState::Running: result.state = OutputState::Running; break;
        case RttyAudioTransmitterState::Draining: result.state = OutputState::Draining; break;
        case RttyAudioTransmitterState::Stopping: result.state = OutputState::Stopping; break;
        case RttyAudioTransmitterState::Finished: result.state = OutputState::Finished; break;
        case RttyAudioTransmitterState::Error: result.state = OutputState::Error; break;
        }
        return result;
    }
    OutputSnapshot result;
    if (m_uart) {
        const auto uart = m_uart->snapshot();
        result.error = uart.error;
        result.acceptedText = uart.acceptedText;
        switch (uart.state) {
        case RttyFskUartState::Stopped: result.state = OutputState::Stopped; break;
        case RttyFskUartState::Preparing: result.state = OutputState::Preparing; break;
        case RttyFskUartState::Prepared: result.state = OutputState::Prepared; break;
        case RttyFskUartState::Starting: result.state = OutputState::Starting; break;
        case RttyFskUartState::Running: result.state = OutputState::Running; break;
        case RttyFskUartState::Finished: result.state = OutputState::Finished; break;
        case RttyFskUartState::Error: result.state = OutputState::Error; break;
        }
        return result;
    }
    const auto line = m_fsk->snapshot();
    result.error = line.error;
    result.acceptedText = line.acceptedText;
    switch (line.state) {
    case RttyFskLineState::Stopped: result.state = OutputState::Stopped; break;
    case RttyFskLineState::Preparing: result.state = OutputState::Preparing; break;
    case RttyFskLineState::Prepared: result.state = OutputState::Prepared; break;
    case RttyFskLineState::Starting: result.state = OutputState::Starting; break;
    case RttyFskLineState::Running: result.state = OutputState::Running; break;
    case RttyFskLineState::Finished: result.state = OutputState::Finished; break;
    case RttyFskLineState::Error: result.state = OutputState::Error; break;
    }
    return result;
}

bool RttyTxSession::outputStopped(OutputState state)
{
    return state == OutputState::Stopped || state == OutputState::Finished
        || state == OutputState::Error;
}

void RttyTxSession::requestOutputStop()
{
    if (m_audio) m_audio->requestStop();
    else if (m_uart) m_uart->requestStop();
    else m_fsk->requestStop();
}

bool RttyTxSession::startOutput(std::string &error)
{
    return m_audio ? m_audio->start(error)
        : m_uart ? m_uart->start(error) : m_fsk->start(error);
}

void RttyTxSession::abort()
{
    if (active(m_snapshot.state)) release(true);
}

void RttyTxSession::release(bool cancelled, const QString &error, bool uncertain)
{
    if (!active(m_snapshot.state)) return;
    if (!error.isEmpty() && m_snapshot.error.isEmpty()) m_snapshot.error = error;
    m_failed |= !error.isEmpty();
    m_recoveryRequired |= uncertain;
    if (m_snapshot.state == RttyTxSessionState::Releasing) return;
    m_cancelled = cancelled;
    requestOutputStop();
    m_snapshot.state = RttyTxSessionState::Releasing;
    m_phase.restart();
    if (m_radio) {
        m_radio->cancelPendingModeChanges();
        m_radio->cancelPendingPttOn();
        if (m_onIssued) {
            m_offSettled = false;
            m_offRequest = nextRequest();
            m_radio->setPtt(m_offRequest, false, m_clientId);
        }
    } else if (m_onIssued) {
        m_recoveryRequired = true;
        m_offSettled = true;
    }
}

void RttyTxSession::finishRelease()
{
    const auto output = outputSnapshot();
    if (output.state == OutputState::Error) {
        m_failed = true;
        m_recoveryRequired |= m_onIssued;
        if (m_snapshot.error.isEmpty()) m_snapshot.error = QString::fromStdString(output.error);
    }
    if (!m_barrierSettled || !m_modeSettled || !m_onSettled || !m_offSettled
        || !outputStopped(output.state)) return;
    if (!m_recoveryRequired) {
        QString error;
        if (!m_radio || !m_radio->releaseTx(m_clientId, error)) {
            m_recoveryRequired = true;
            if (!m_snapshot.error.isEmpty()) m_snapshot.error += QStringLiteral("; ");
            m_snapshot.error += error.isEmpty() ? text("Radio control was lost.") : error;
        } else if (!m_safety->finishClean(error)) {
            m_recoveryRequired = true;
            if (!m_snapshot.error.isEmpty()) m_snapshot.error += QStringLiteral("; ");
            m_snapshot.error += error;
            QString reservationError;
            if (!m_radio->reserveTx(m_clientId, reservationError))
                m_snapshot.error += QStringLiteral("; ") + reservationError;
        }
    }
    if (m_recoveryRequired && m_snapshot.error.isEmpty())
        m_snapshot.error = text("RTTY TX requires recovery.");
    releaseOperatorGate(!m_recoveryRequired, m_snapshot.error);
    m_snapshot.state = m_recoveryRequired ? RttyTxSessionState::RecoveryRequired
        : m_failed ? RttyTxSessionState::Failed
        : m_cancelled ? RttyTxSessionState::Cancelled : RttyTxSessionState::Finished;
}

void RttyTxSession::poll()
{
    if (!active(m_snapshot.state)) return;
    if (m_onIssued && m_snapshot.state != RttyTxSessionState::Releasing
        && m_pttTime.hasExpired(m_config.maxPttMs)) {
        release(true, text("RTTY PTT time limit was exceeded."), true);
        return;
    }
    const auto output = outputSnapshot();
    if (m_snapshot.state == RttyTxSessionState::Releasing) {
        finishRelease();
        if (m_snapshot.state == RttyTxSessionState::Releasing
            && m_phase.hasExpired(m_config.commandTimeoutMs)) {
            m_snapshot.state = RttyTxSessionState::RecoveryRequired;
            if (m_snapshot.error.isEmpty())
                m_snapshot.error = text("RTTY TX cleanup timed out; PTT state may be unknown.");
            releaseOperatorGate(false, m_snapshot.error);
        }
        return;
    }
    if (output.state == OutputState::Error) {
        release(true, QString::fromStdString(output.error), m_onIssued || m_modeRequest != 0);
        return;
    }
    if ((m_snapshot.state == RttyTxSessionState::Preparing
         || m_snapshot.state == RttyTxSessionState::SettingMode
         || m_snapshot.state == RttyTxSessionState::Keying)
        && m_phase.hasExpired(m_config.commandTimeoutMs)) {
        release(true, text("RTTY TX preparation or radio command timed out."),
                m_modeRequest != 0 || !m_barrierSettled);
        return;
    }
    if (m_snapshot.state == RttyTxSessionState::Preparing
        && m_barrierSettled && output.state == OutputState::Prepared) {
        if (!std::isfinite(output.latencySeconds) || output.latencySeconds < 0
            || output.latencySeconds > 10) {
            release(true, text("RTTY output latency is invalid."), false);
            return;
        }
        m_tailDurationMs = m_config.tailMs + static_cast<int>(std::ceil(output.latencySeconds * 1000));
        if (m_config.leadMs + m_tailDurationMs >= m_config.maxPttMs) {
            release(true, text("RTTY PTT limit is too short for the configured audio latency."), false);
            return;
        }
        m_modeRequest = nextRequest();
        m_modeSettled = false;
        m_snapshot.state = RttyTxSessionState::SettingMode;
        m_phase.restart();
        m_radio->setMode(m_modeRequest, m_config.mode, 0, m_clientId);
    } else if (m_snapshot.state == RttyTxSessionState::Lead
               && m_phase.hasExpired(m_config.leadMs)) {
        std::string error;
        if (!startOutput(error)) {
            release(true, QString::fromStdString(error), true);
            return;
        }
        m_snapshot.state = RttyTxSessionState::Transmitting;
    } else if (m_snapshot.state == RttyTxSessionState::Transmitting
               && output.state == OutputState::Finished) {
        m_snapshot.state = RttyTxSessionState::Tail;
        m_phase.restart();
    } else if (m_snapshot.state == RttyTxSessionState::Tail
               && m_phase.hasExpired(m_tailDurationMs)) {
        release(false);
    }
}

void RttyTxSession::txReady(quint64 clientId, bool ready, const QString &error)
{
    if (!active(m_snapshot.state) || clientId != m_clientId || m_barrierSettled) return;
    m_barrierSettled = true;
    if (!ready) {
        release(true, error.isEmpty() ? text("Radio is not ready for RTTY TX.") : error, true);
    }
}

void RttyTxSession::radioSnapshot(const RadioSnapshot &snapshot)
{
    m_radioConnected = snapshot.state == ConnectionState::Connected;
    const auto found = std::find_if(snapshot.vfos.cbegin(), snapshot.vfos.cend(),
                                   [](const Vfo &vfo) { return vfo.number == 0; });
    m_lastFrequencyHz = found != snapshot.vfos.cend() && found->state == ConnectionState::Connected
        ? found->frequencyHz : 0;
    m_lastFocusVfo = snapshot.focusVfo;
    if (!active(m_snapshot.state)) return;
    if (!m_radioConnected) {
        release(true, text("Radio control was lost."), true);
        return;
    }
    if (m_snapshot.state == RttyTxSessionState::Releasing) return;
    if (m_lastFrequencyHz <= 0 || m_lastFrequencyHz != m_frequencyHz || m_lastFocusVfo != 0) {
        release(true, text("Radio frequency or mode changed during RTTY TX."), true);
        return;
    }
    if ((m_snapshot.state == RttyTxSessionState::SettingMode && m_modeAcknowledged)
        || m_modeVerified) {
        if (found == snapshot.vfos.cend() || found->mode != m_expectedMode) {
            release(true, text("Radio frequency or mode changed during RTTY TX."), true);
            return;
        }
        if (!m_modeVerified) {
            m_modeVerified = true;
            m_onIssued = true;
            m_onSettled = false;
            m_onRequest = nextRequest();
            m_snapshot.state = RttyTxSessionState::Keying;
            m_phase.restart();
            m_pttTime.start();
            m_radio->setPtt(m_onRequest, true, m_clientId);
        }
    }
}

void RttyTxSession::modeCompleted(const RadioModeResult &result)
{
    if (!active(m_snapshot.state) || result.clientId != m_clientId
        || result.requestId != m_modeRequest || result.vfo != 0 || result.mode != m_config.mode) return;
    m_modeSettled = true;
    if (m_snapshot.state == RttyTxSessionState::Releasing) {
        if (result.outcome == RadioCommandOutcome::Unknown) {
            m_recoveryRequired = true;
            if (m_snapshot.error.isEmpty()) m_snapshot.error = result.message;
        }
        return;
    }
    if (result.outcome != RadioCommandOutcome::Acknowledged) {
        release(true, result.message.isEmpty() ? text("RTTY radio mode change failed.") : result.message,
                result.outcome == RadioCommandOutcome::Unknown);
        return;
    }
    m_modeAcknowledged = true;
}

void RttyTxSession::pttCompleted(const RadioPttResult &result)
{
    if (!active(m_snapshot.state) || result.clientId != m_clientId) return;
    if (result.requestId == m_onRequest && result.on && m_onIssued) {
        m_onSettled = true;
        if (m_snapshot.state == RttyTxSessionState::Releasing) {
            if (result.outcome == RadioCommandOutcome::Unknown) {
                m_recoveryRequired = true;
                if (m_snapshot.error.isEmpty()) m_snapshot.error = result.message;
            }
            return;
        }
        if (result.outcome != RadioCommandOutcome::Acknowledged) {
            release(true, result.message.isEmpty() ? text("RTTY PTT ON failed.") : result.message,
                    result.outcome == RadioCommandOutcome::Unknown);
            return;
        }
        m_snapshot.state = RttyTxSessionState::Lead;
        m_phase.restart();
    } else if (result.requestId == m_offRequest && !result.on
               && m_snapshot.state == RttyTxSessionState::Releasing) {
        m_offSettled = true;
        if (result.outcome != RadioCommandOutcome::Acknowledged) {
            m_recoveryRequired = true;
            if (m_snapshot.error.isEmpty())
                m_snapshot.error = result.message.isEmpty() ? text("RTTY PTT OFF failed.") : result.message;
        }
    }
}

} // namespace logger
