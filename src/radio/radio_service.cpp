// SPDX-License-Identifier: GPL-3.0-only
/*
 * Copyright (C) 2026 Marcin SP6MI.
 */

#include "logger/radio/radio_service.h"
#include "logger/serial/serial_port_reservation.h"

#include <QTimer>

#include <memory>

#include <mutex>

#ifdef LOGGER_WITH_HAMLIB
#include "hamlib_backends.h"
#endif

namespace logger {

namespace {

QString radioModeName(RadioMode mode)
{
    switch (mode) {
    case RadioMode::Cw: return QStringLiteral("CW");
    case RadioMode::Cwr: return QStringLiteral("CWR");
    case RadioMode::Usb: return QStringLiteral("USB");
    case RadioMode::Lsb: return QStringLiteral("LSB");
    case RadioMode::Fm: return QStringLiteral("FM");
    case RadioMode::Am: return QStringLiteral("AM");
    case RadioMode::Rtty: return QStringLiteral("RTTY");
    case RadioMode::RttyReverse: return QStringLiteral("RTTYR");
    case RadioMode::PacketUsb: return QStringLiteral("DATA");
    case RadioMode::PacketLsb: return QStringLiteral("PKTLSB");
    }
    return {};
}

QString serialControlStateName(SerialControlState state)
{
    switch (state) {
    case SerialControlState::Unchanged:
        return QStringLiteral("UNSET");
    case SerialControlState::On:
        return QStringLiteral("ON");
    case SerialControlState::Off:
        return QStringLiteral("OFF");
    }
    return QStringLiteral("UNSET");
}

QString serialParityName(SerialParity parity)
{
    switch (parity) {
    case SerialParity::None: return QStringLiteral("None");
    case SerialParity::Odd: return QStringLiteral("Odd");
    case SerialParity::Even: return QStringLiteral("Even");
    case SerialParity::Mark: return QStringLiteral("Mark");
    case SerialParity::Space: return QStringLiteral("Space");
    }
    return QStringLiteral("None");
}

QString serialHandshakeName(SerialHandshake handshake)
{
    switch (handshake) {
    case SerialHandshake::None: return QStringLiteral("None");
    case SerialHandshake::XonXoff: return QStringLiteral("XONXOFF");
    case SerialHandshake::Hardware: return QStringLiteral("Hardware");
    }
    return QStringLiteral("None");
}

class MockBackend final : public RadioWorker::Backend {
public:
    bool open(const RadioConfig &config, QString *) override
    {
        m_dualReceiveSupported = config.mockDualReceiveSupported;
        m_catPttEnabled = config.enableCatPtt;
        m_open = true;
        return true;
    }

    void close() override { m_open = false; }

    bool read(RadioSnapshot &snapshot, QString *error) override
    {
        if (!m_open) {
            if (error != nullptr) {
                *error = QStringLiteral("Mock radio is not connected.");
            }
            return false;
        }
        snapshot.dualVfoSupported = true;
        snapshot.dualReceiveSupported = m_dualReceiveSupported;
        snapshot.focusVfo = m_focusVfo;
        snapshot.vfos = {
            {QStringLiteral("A"), 0, m_frequencyHz[0], radioModeName(m_modes[0]),
             ConnectionState::Connected},
            {QStringLiteral("B"), 1, m_frequencyHz[1], radioModeName(m_modes[1]),
             ConnectionState::Connected}
        };
        snapshot.frequencyHz = m_frequencyHz[m_focusVfo];
        snapshot.mode = radioModeName(m_modes[m_focusVfo]);
        return true;
    }

    bool setFrequency(qint64 frequencyHz, int vfo, QString *error) override
    {
        if (!m_open || frequencyHz <= 0 || vfo < 0 || vfo > 1) {
            if (error != nullptr) {
                *error = QStringLiteral("Mock radio cannot tune to this frequency.");
            }
            return false;
        }
        m_frequencyHz[vfo] = frequencyHz;
        return true;
    }

    bool setVfoFocus(int vfo, QString *error) override
    {
        if (!m_open || vfo < 0 || vfo > 1) {
            if (error != nullptr) {
                *error = QStringLiteral("Mock radio has no requested VFO.");
            }
            return false;
        }
        m_focusVfo = vfo;
        return true;
    }

    bool setMode(RadioMode mode, int vfo, QString *error) override
    {
        if (!m_open || vfo < 0 || vfo > 1 || radioModeName(mode).isEmpty()) {
            if (error != nullptr) {
                *error = QStringLiteral("Mock radio cannot set the requested mode.");
            }
            return false;
        }
        m_modes[vfo] = mode;
        return true;
    }

    RadioCommandOutcome setPtt(bool on, QString *error) override
    {
        if (!m_open || !m_catPttEnabled) {
            if (error != nullptr) *error = QStringLiteral("CAT PTT is not enabled.");
            return RadioCommandOutcome::Rejected;
        }
        Q_UNUSED(on);
        return RadioCommandOutcome::Acknowledged;
    }

private:
    bool m_open = false;
    qint64 m_frequencyHz[2]{14'025'000, 7'025'000};
    RadioMode m_modes[2]{RadioMode::Cw, RadioMode::Cw};
    int m_focusVfo = 0;
    bool m_dualReceiveSupported = true;
    bool m_catPttEnabled = false;
};

#ifdef LOGGER_WITH_HAMLIB
int collectRadioModel(const struct rig_caps *caps, rig_ptr_t data)
{
    if (caps == nullptr || data == nullptr) {
        return 1;
    }
    auto *models = static_cast<QVector<RadioModel> *>(data);
    models->append({static_cast<int>(caps->rig_model),
                    QString::fromLocal8Bit(caps->model_name)});
    return 1;
}

QString modeName(rmode_t mode)
{
    if (mode & RIG_MODE_CW) return QStringLiteral("CW");
    if (mode & RIG_MODE_CWR) return QStringLiteral("CWR");
    if (mode & RIG_MODE_USB) return QStringLiteral("USB");
    if (mode & RIG_MODE_LSB) return QStringLiteral("LSB");
    if (mode & RIG_MODE_FM) return QStringLiteral("FM");
    if (mode & RIG_MODE_AM) return QStringLiteral("AM");
    if (mode & RIG_MODE_RTTY) return QStringLiteral("RTTY");
    if (mode & RIG_MODE_RTTYR) return QStringLiteral("RTTYR");
    if (mode & RIG_MODE_PKTUSB) return QStringLiteral("DATA");
    if (mode & RIG_MODE_PKTLSB) return QStringLiteral("PKTLSB");
    return QStringLiteral("Unknown");
}

rmode_t hamlibMode(RadioMode mode)
{
    switch (mode) {
    case RadioMode::Cw: return RIG_MODE_CW;
    case RadioMode::Cwr: return RIG_MODE_CWR;
    case RadioMode::Usb: return RIG_MODE_USB;
    case RadioMode::Lsb: return RIG_MODE_LSB;
    case RadioMode::Fm: return RIG_MODE_FM;
    case RadioMode::Am: return RIG_MODE_AM;
    case RadioMode::Rtty: return RIG_MODE_RTTY;
    case RadioMode::RttyReverse: return RIG_MODE_RTTYR;
    case RadioMode::PacketUsb: return RIG_MODE_PKTUSB;
    case RadioMode::PacketLsb: return RIG_MODE_PKTLSB;
    }
    return RIG_MODE_NONE;
}

class HamlibBackend final : public RadioWorker::Backend {
public:
    ~HamlibBackend() override { close(); }

    bool open(const RadioConfig &config, QString *error) override
    {
        loadHamlibBackends();

        if (config.modelId <= 0) {
            if (error != nullptr) {
                *error = QStringLiteral("Hamlib model ID must be a positive number.");
            }
            return false;
        }
        if (config.transport == RadioTransport::Tcp && config.modelId != 2) {
            if (error != nullptr) {
                *error = QStringLiteral("TCP / rigctld transport requires Hamlib model 2 (NET rigctl).");
            }
            return false;
        }
        if (config.transport == RadioTransport::Serial && config.modelId == 2) {
            if (error != nullptr) {
                *error = QStringLiteral("Hamlib model 2 (NET rigctl) requires TCP / rigctld transport.");
            }
            return false;
        }
        if (config.transport == RadioTransport::Serial && config.devicePath.trimmed().isEmpty()) {
            if (error != nullptr) {
                *error = QStringLiteral("A serial device path is required (for example /dev/ttyUSB0 or COM3).");
            }
            return false;
        }
        if (config.transport == RadioTransport::Tcp
            && (config.host.trimmed().isEmpty() || config.port < 1 || config.port > 65535)) {
            if (error != nullptr) {
                *error = QStringLiteral("A valid rigctld host and TCP port (1–65535) are required.");
            }
            return false;
        }

        m_rig = initRig(static_cast<rig_model_t>(config.modelId));
        if (m_rig == nullptr || m_rig->caps == nullptr) {
            if (error != nullptr) {
                *error = QStringLiteral("Hamlib does not recognize model ID %1 or has no capabilities for it.")
                             .arg(config.modelId);
            }
            close();
            return false;
        }

        if (config.transport == RadioTransport::Tcp) {
            if (!setConfiguration(QStringLiteral("rig_pathname"),
                                  QStringLiteral("%1:%2").arg(config.host).arg(config.port),
                                  error, true)
                || !setConfiguration(QStringLiteral("timeout"), QString::number(qMax(1, config.timeoutMs)), error)) {
                close();
                return false;
            }
        } else {
            const int serialMin = m_rig->caps->serial_rate_min;
            const int serialMax = m_rig->caps->serial_rate_max;
            if (serialMin > 0 && serialMax > 0
                && (config.baudRate < serialMin || config.baudRate > serialMax)) {
                if (error != nullptr) {
                    *error = QStringLiteral("Baud rate %1 is outside this radio's supported range (%2–%3).")
                                 .arg(config.baudRate).arg(serialMin).arg(serialMax);
                }
                close();
                return false;
            }
            if (config.baudRate <= 0) {
                if (error != nullptr) {
                    *error = QStringLiteral("Serial baud rate must be a positive number.");
                }
                close();
                return false;
            }
            const bool hasSerialRateRange = serialMin > 0 && serialMax >= serialMin;
            if (!setConfiguration(QStringLiteral("rig_pathname"), config.devicePath,
                                  error, true)
                || !setConfiguration(QStringLiteral("serial_speed"),
                                     QString::number(config.baudRate), error,
                                     hasSerialRateRange)
                || !setConfiguration(QStringLiteral("data_bits"),
                                     QString::number(config.dataBits), error,
                                     config.dataBits != 8)
                || !setConfiguration(QStringLiteral("stop_bits"),
                                     QString::number(config.stopBits), error,
                                     config.stopBits != 1)
                || !setConfiguration(QStringLiteral("serial_parity"),
                                     serialParityName(config.parity), error,
                                     config.parity != SerialParity::None)
                || !setConfiguration(QStringLiteral("serial_handshake"),
                                     serialHandshakeName(config.handshake), error,
                                     config.handshake != SerialHandshake::None)
                || (config.rtsState != SerialControlState::Unchanged
                    && !setConfiguration(QStringLiteral("rts_state"),
                                         serialControlStateName(config.rtsState), error))
                || (config.dtrState != SerialControlState::Unchanged
                    && !setConfiguration(QStringLiteral("dtr_state"),
                                         serialControlStateName(config.dtrState), error))
                || !setConfiguration(QStringLiteral("timeout"), QString::number(qMax(1, config.timeoutMs)), error)) {
                close();
                return false;
            }
        }

        if (config.enableCatPtt
            && !setConfiguration(QStringLiteral("ptt_type"), QStringLiteral("RIG"), error, true)) {
            close();
            return false;
        }
        m_catPttEnabled = config.enableCatPtt;
        if (config.transport == RadioTransport::Serial) {
            m_serialReservation = SerialPortReservation::acquire(
                config.devicePath, SerialPortUse::Existing, error);
            if (!m_serialReservation) {
                close();
                return false;
            }
        }
        const int result = rig_open(m_rig);
        if (result != RIG_OK) {
            if (error != nullptr) {
                *error = QString::fromLocal8Bit(rigerror(result));
            }
            close();
            return false;
        }
        m_open = true;
        char vfoNames[4096]{};
        const int vfoResult = rig_get_vfo_list(m_rig, vfoNames, sizeof(vfoNames));
        if (vfoResult != RIG_OK) {
            if (error != nullptr) {
                *error = QString::fromLocal8Bit(rigerror(vfoResult));
            }
            close();
            return false;
        }
        vfo_t vfoList = RIG_VFO_NONE;
        for (const QByteArray &name : QByteArray(vfoNames).split(' ')) {
            if (!name.isEmpty()) {
                vfoList |= rig_parse_vfo(name.constData());
            }
        }
        m_dualVfoSupported =
            (vfoList & (RIG_VFO_A | RIG_VFO_B)) == (RIG_VFO_A | RIG_VFO_B);
        m_dualReceiveSupported = rig_has_get_func(m_rig, RIG_FUNC_DUAL_WATCH)
                                     || rig_has_set_func(m_rig, RIG_FUNC_DUAL_WATCH)
            || ((vfoList & (RIG_VFO_MAIN | RIG_VFO_SUB))
                == (RIG_VFO_MAIN | RIG_VFO_SUB))
            || (vfoList & (RIG_VFO_SUB_A | RIG_VFO_SUB_B)) != 0;
        if (m_dualVfoSupported) {
            const int aResult = rig_get_freq(m_rig, RIG_VFO_A, &m_frequencies[0]);
            const int bResult = rig_get_freq(m_rig, RIG_VFO_B, &m_frequencies[1]);
            m_dualVfoSupported = aResult == RIG_OK && bResult == RIG_OK;
        }
        return true;
    }

    void close() override
    {
        if (m_rig == nullptr) {
            return;
        }
        if (m_open) {
            rig_close(m_rig);
            m_open = false;
        }
        rig_cleanup(m_rig);
        m_rig = nullptr;
        m_serialReservation.reset();
    }

    bool read(RadioSnapshot &snapshot, QString *error) override
    {
        if (m_rig == nullptr) {
            if (error != nullptr) {
                *error = QStringLiteral("Hamlib radio is not initialized.");
            }
            return false;
        }
        snapshot.dualVfoSupported = m_dualVfoSupported;
        snapshot.dualReceiveSupported = m_dualReceiveSupported;
        snapshot.focusVfo = m_focusVfo;
        const int count = m_dualVfoSupported ? 2 : 1;
        snapshot.vfos.clear();
        for (int index = 0; index < count; ++index) {
            const vfo_t vfo = vfoId(index);
            freq_t frequency = 0;
            rmode_t mode = RIG_MODE_NONE;
            pbwidth_t passband = 0;
            const int freqResult = rig_get_freq(m_rig, vfo, &frequency);
            const int modeResult = rig_get_mode(m_rig, vfo, &mode, &passband);
            if (freqResult != RIG_OK || modeResult != RIG_OK) {
                if (error != nullptr) {
                    const int result = freqResult != RIG_OK ? freqResult : modeResult;
                    *error = QString::fromLocal8Bit(rigerror(result));
                }
                return false;
            }
            m_frequencies[index] = frequency;
            snapshot.vfos.append({
                index == 0 ? QStringLiteral("A") : QStringLiteral("B"),
                index, static_cast<qint64>(frequency), modeName(mode),
                ConnectionState::Connected
            });
        }
        freq_t currentFrequency = 0;
        if (rig_get_freq(m_rig, RIG_VFO_CURR, &currentFrequency) == RIG_OK
            && currentFrequency > 0) {
            m_frequencies[m_focusVfo] = currentFrequency;
            snapshot.vfos[m_focusVfo].frequencyHz =
                static_cast<qint64>(currentFrequency);
        }
        snapshot.frequencyHz =
            snapshot.vfos.at(qMin(m_focusVfo, snapshot.vfos.size() - 1)).frequencyHz;
        snapshot.mode =
            snapshot.vfos.at(qMin(m_focusVfo, snapshot.vfos.size() - 1)).mode;
        return true;
    }

    bool setFrequency(qint64 frequencyHz, int vfo, QString *error) override
    {
        if (m_rig == nullptr || !m_open || frequencyHz <= 0 || vfo < 0
            || vfo > (m_dualVfoSupported ? 1 : 0)) {
            if (error != nullptr) {
                *error = QStringLiteral("Radio is not connected or frequency is invalid.");
            }
            return false;
        }
        const int result = rig_set_freq(m_rig, vfoId(vfo),
                                        static_cast<freq_t>(frequencyHz));
        if (result != RIG_OK) {
            if (error != nullptr) {
                *error = QString::fromLocal8Bit(rigerror(result));
            }
            return false;
        }
        return true;
    }

    bool setVfoFocus(int vfo, QString *error) override
    {
        if (!m_open || vfo < 0 || vfo > 1 || (vfo == 1 && !m_dualVfoSupported)) {
            if (error != nullptr) {
                *error = QStringLiteral("Selected radio does not support the requested VFO.");
            }
            return false;
        }
        const int result = rig_set_vfo(m_rig, vfoId(vfo));
        if (result != RIG_OK) {
            if (error != nullptr) {
                *error = QString::fromLocal8Bit(rigerror(result));
            }
            return false;
        }
        m_focusVfo = vfo;
        return true;
    }

    bool setMode(RadioMode mode, int vfo, QString *error) override
    {
        if (!m_open || m_rig == nullptr || vfo < 0
            || vfo > (m_dualVfoSupported ? 1 : 0) || hamlibMode(mode) == RIG_MODE_NONE) {
            if (error != nullptr) {
                *error = QStringLiteral("Radio cannot set the requested mode or VFO.");
            }
            return false;
        }
        const int result = rig_set_mode(m_rig, vfoId(vfo), hamlibMode(mode),
                                        RIG_PASSBAND_NOCHANGE);
        if (result != RIG_OK) {
            if (error != nullptr) {
                *error = QString::fromLocal8Bit(rigerror(result));
            }
            return false;
        }
        return true;
    }

    RadioCommandOutcome setPtt(bool on, QString *error) override
    {
        if (!m_rig || !m_open || !m_catPttEnabled) {
            if (error != nullptr) *error = QStringLiteral("CAT PTT is not enabled.");
            return RadioCommandOutcome::Rejected;
        }
        const int result = rig_set_ptt(m_rig, RIG_VFO_CURR, on ? RIG_PTT_ON : RIG_PTT_OFF);
        if (result != RIG_OK) {
            if (error != nullptr) *error = QString::fromLocal8Bit(rigerror(result));
            return RadioCommandOutcome::Unknown;
        }
        return RadioCommandOutcome::Acknowledged;
    }

private:
    vfo_t vfoId(int index) const
    {
        return index == 0 ? RIG_VFO_A : RIG_VFO_B;
    }

    bool setConfiguration(const QString &name, const QString &value, QString *error,
                          bool required = false)
    {
        if (m_rig == nullptr) {
            return false;
        }
        const QByteArray key = name.toLocal8Bit();
        const QByteArray setting = value.toLocal8Bit();
        const auto token = rig_token_lookup(m_rig, key.constData());
        if (token == RIG_CONF_END) {
            if (required && error != nullptr) {
                *error = QStringLiteral("Hamlib model %1 does not expose required setting '%2'.")
                             .arg(m_rig->caps != nullptr
                                      ? QString::fromLocal8Bit(m_rig->caps->model_name)
                                      : QStringLiteral("unknown"), name);
            }
            return !required;
        }
        const int result = rig_set_conf(m_rig, token, setting.data());
        if (result != RIG_OK) {
            if (error != nullptr) {
                *error = QString::fromLocal8Bit(rigerror(result));
            }
            return false;
        }
        return true;
    }

    std::unique_ptr<SerialPortReservation> m_serialReservation;
    RIG *m_rig = nullptr;
    bool m_open = false;
    bool m_dualVfoSupported = false;
    bool m_dualReceiveSupported = false;
    bool m_catPttEnabled = false;
    int m_focusVfo = 0;
    freq_t m_frequencies[2]{};
};
#endif

} // namespace

QVector<RadioModel> availableRadioModels()
{
#ifdef LOGGER_WITH_HAMLIB
    loadHamlibBackends();
    QVector<RadioModel> models;
    rig_list_foreach(collectRadioModel, &models);
    std::sort(models.begin(), models.end(), [](const RadioModel &left,
                                               const RadioModel &right) {
        return QString::localeAwareCompare(left.name, right.name) < 0;
    });
    return models;
#else
    return {};
#endif
}

RadioProbeResult probeRadio(const RadioConfig &config, int timeoutMs)
{
    RadioProbeResult result;
    std::unique_ptr<RadioWorker::Backend> backend;
    if (config.backend == RadioBackendType::Mock) {
        backend = std::make_unique<MockBackend>();
    } else {
#ifdef LOGGER_WITH_HAMLIB
        backend = std::make_unique<HamlibBackend>();
#else
        result.message = QStringLiteral("This build does not include Hamlib support.");
        return result;
#endif
    }

    RadioConfig probeConfig = config;
    probeConfig.timeoutMs = qMax(1, timeoutMs);
    QString error;
    if (!backend->open(probeConfig, &error)) {
        result.message = error.isEmpty()
            ? QStringLiteral("Unable to open the radio connection.") : error;
        backend->close();
        return result;
    }

    RadioSnapshot snapshot;
    if (!backend->read(snapshot, &error)) {
        result.message = error.isEmpty()
            ? QStringLiteral("The radio opened, but frequency and mode could not be read.")
            : QStringLiteral("Radio opened, but reading status failed: %1").arg(error);
        backend->close();
        return result;
    }
    backend->close();
    result.ok = true;
    result.frequencyHz = snapshot.frequencyHz;
    result.mode = snapshot.mode;
    result.vfoCount = snapshot.vfos.size();
    result.dualVfo = snapshot.dualVfoSupported;
    result.dualReceive = snapshot.dualReceiveSupported;
    result.message = QStringLiteral(
                         "Connected: %1 Hz, %2; %3 VFO%4; dual VFO access %5; dual receive %6.")
                         .arg(result.frequencyHz)
                         .arg(result.mode)
                         .arg(result.vfoCount)
                         .arg(result.vfoCount == 1 ? QString() : QStringLiteral("s"))
                         .arg(result.dualVfo ? QStringLiteral("supported")
                                             : QStringLiteral("not detected"))
                         .arg(result.dualReceive ? QStringLiteral("supported")
                                                 : QStringLiteral("not detected"));
    return result;
}

RadioWorker::RadioWorker(QObject *parent, std::shared_ptr<std::atomic<quint64>> pttGeneration,
                         BackendFactory backendFactory,
                         std::shared_ptr<std::atomic<quint64>> modeGeneration)
    : QObject(parent),
      m_pttGeneration(pttGeneration ? std::move(pttGeneration)
                                    : std::make_shared<std::atomic<quint64>>(0)),
      m_backendFactory(std::move(backendFactory)),
      m_modeGeneration(modeGeneration ? std::move(modeGeneration)
                                      : std::make_shared<std::atomic<quint64>>(0))
{
    connect(this, &RadioWorker::snapshotChanged, this, [this](const RadioSnapshot &snapshot) {
        emit snapshotForController(snapshot, m_connectionGeneration);
    }, Qt::DirectConnection);
}

RadioWorker::~RadioWorker()
{
    disconnectRadio();
}

void RadioWorker::connectRadioForGeneration(const RadioConfig &config, quint64 generation)
{
    m_connectionGeneration = generation;
    connectRadio(config);
}

void RadioWorker::disconnectRadioForGeneration(quint64 generation)
{
    m_connectionGeneration = generation;
    disconnectRadio();
}

void RadioWorker::connectRadio(const RadioConfig &config)
{
    disconnectRadio();
    m_pttEnabled = config.enableCatPtt;
    RadioSnapshot snapshot;
    snapshot.state = ConnectionState::Connecting;
    snapshot.message = tr("Connecting to radio...");
    emit snapshotChanged(snapshot);

    if (m_backendFactory) {
        m_backend = m_backendFactory(config).release();
        if (!m_backend) {
            markControlUncertain();
            snapshot.state = ConnectionState::Error;
            snapshot.message = tr("Unable to create the radio backend.");
            emit snapshotChanged(snapshot);
            return;
        }
    } else if (config.backend == RadioBackendType::Mock) {
        m_backend = new MockBackend;
    } else {
#ifdef LOGGER_WITH_HAMLIB
        m_backend = new HamlibBackend;
#else
        snapshot.state = ConnectionState::Unsupported;
        snapshot.message = tr("This build does not include Hamlib support.");
        emit snapshotChanged(snapshot);
        return;
#endif
    }

    QString error;
    if (!m_backend->open(config, &error)) {
        markControlUncertain();
        delete m_backend;
        m_backend = nullptr;
        snapshot.state = ConnectionState::Error;
        snapshot.message = error;
        emit snapshotChanged(snapshot);
        return;
    }

    snapshot.state = ConnectionState::Connected;
    snapshot.message = tr("Radio connected.");
    if (!m_backend->read(snapshot, &error)) {
        markControlUncertain();
        snapshot.state = ConnectionState::Error;
        snapshot.message = error;
        m_backend->close();
        delete m_backend;
        m_backend = nullptr;
        emit snapshotChanged(snapshot);
        return;
    }
    m_controlUncertain = false;
    emit snapshotChanged(snapshot);

    if (m_pollTimer == nullptr) {
        m_pollTimer = new QTimer(this);
        connect(m_pollTimer, &QTimer::timeout, this, &RadioWorker::pollRadio);
    }
    m_pollTimer->setInterval(qBound(100, config.pollIntervalMs, 10000));
    m_pollTimer->start();
}

void RadioWorker::disconnectRadio()
{
    m_controlUncertain = true;
    if (m_pttMayBeOn) m_pttRecoveryRequired = true;
    if (m_pollTimer != nullptr) {
        m_pollTimer->stop();
    }
    if (m_backend != nullptr) {
        m_backend->close();
        delete m_backend;
        m_backend = nullptr;
    }
    RadioSnapshot snapshot;
    snapshot.state = ConnectionState::Disconnected;
    snapshot.message = tr("Radio disconnected.");
    emit snapshotChanged(snapshot);
}

void RadioWorker::markControlUncertain()
{
    m_controlUncertain = true;
    if (m_pttEnabled || m_pttMayBeOn) m_pttRecoveryRequired = true;
}

void RadioWorker::setFrequency(qint64 frequencyHz, int vfo)
{
    RadioSnapshot snapshot;
    QString error;
    if (m_backend == nullptr) {
        snapshot.state = ConnectionState::Disconnected;
        snapshot.message = tr("Cannot tune: radio is disconnected.");
    } else if (!m_backend->setFrequency(frequencyHz, vfo, &error)) {
        markControlUncertain();
        snapshot.state = ConnectionState::Error;
        snapshot.message = tr("Unable to tune radio: %1").arg(error);
    } else if (!m_backend->read(snapshot, &error)) {
        markControlUncertain();
        snapshot.state = ConnectionState::Error;
        snapshot.message = error;
    } else {
        snapshot.state = ConnectionState::Connected;
        snapshot.message = tr("Radio tuned.");
    }
    emit snapshotChanged(snapshot);
}

void RadioWorker::setVfoFocus(int vfo)
{
    RadioSnapshot snapshot;
    QString error;
    if (m_backend == nullptr) {
        snapshot.state = ConnectionState::Disconnected;
        snapshot.message = tr("Cannot change VFO focus: radio is disconnected.");
    } else if (!m_backend->setVfoFocus(vfo, &error)) {
        markControlUncertain();
        snapshot.state = ConnectionState::Error;
        snapshot.message = error;
    } else if (!m_backend->read(snapshot, &error)) {
        markControlUncertain();
        snapshot.state = ConnectionState::Error;
        snapshot.message = error;
    } else {
        snapshot.state = ConnectionState::Connected;
        snapshot.message = tr("RX focus changed to VFO %1.").arg(vfo == 0 ? 'A' : 'B');
    }
    emit snapshotChanged(snapshot);
}

void RadioWorker::setMode(quint64 requestId, RadioMode mode, int vfo, quint64 generation,
                          quint64 clientId)
{
    RadioModeResult result{requestId, vfo, mode, RadioCommandOutcome::Rejected, {}, clientId};
    if (generation != m_modeGeneration->load()) {
        result.message = tr("Mode change was cancelled before dispatch.");
    } else if (m_backend == nullptr) {
        result.message = tr("Cannot change mode: radio is disconnected.");
    } else if (vfo < 0 || vfo > 1 || radioModeName(mode).isEmpty()) {
        result.message = tr("Cannot change mode: invalid mode or VFO.");
    } else {
        QString error;
        if (m_backend->setMode(mode, vfo, &error)) {
            result.outcome = RadioCommandOutcome::Acknowledged;
        } else {
            markControlUncertain();
            result.outcome = RadioCommandOutcome::Unknown;
            result.message = tr("Unable to change radio mode: %1").arg(error);
        }
        if (generation != m_modeGeneration->load()) {
            markControlUncertain();
            result.outcome = RadioCommandOutcome::Unknown;
            result.message = tr("Mode change was cancelled after dispatch; the radio state is unknown.");
        }
    }
    emit modeCompleted(result);
    if (result.outcome == RadioCommandOutcome::Acknowledged) {
        pollRadio();
    }
}

void RadioWorker::setPtt(quint64 requestId, bool on, quint64 generation, quint64 clientId)
{
    RadioPttResult result{requestId, on, RadioCommandOutcome::Rejected, {}, clientId};
    if (on && generation != m_pttGeneration->load()) {
        result.message = tr("PTT ON was cancelled before dispatch.");
    } else if (!m_backend) {
        result.message = tr("Cannot change PTT: radio is disconnected; PTT state is unknown.");
    } else if (on && (m_controlUncertain || m_pttRecoveryRequired)) {
        result.message = tr("Cannot enable PTT: radio control or PTT state requires recovery.");
    } else {
        result.outcome = m_backend->setPtt(on, &result.message);
        if (result.outcome != RadioCommandOutcome::Acknowledged && result.message.isEmpty())
            result.message = tr("PTT command was rejected or failed.");
        if (on && result.outcome != RadioCommandOutcome::Rejected
            && generation != m_pttGeneration->load()) {
            m_pttMayBeOn = true;
            markControlUncertain();
            QString offError;
            const auto offResult = m_backend->setPtt(false, &offError);
            result.outcome = RadioCommandOutcome::Unknown;
            result.message = tr("PTT ON was cancelled after dispatch; PTT OFF was attempted, but the physical state is unknown.");
            if (offResult != RadioCommandOutcome::Acknowledged) {
                result.message += tr(" PTT OFF failed or was rejected.");
                if (!offError.isEmpty()) result.message += QStringLiteral(" ") + offError;
            }
            emit pttCompleted(result);
            return;
        }
        if (result.outcome == RadioCommandOutcome::Unknown) {
            if (on) m_pttMayBeOn = true;
            markControlUncertain();
        } else if (on && result.outcome == RadioCommandOutcome::Acknowledged) {
            m_pttMayBeOn = true;
        } else if (!on && (m_controlUncertain || m_pttRecoveryRequired)
                   && result.outcome == RadioCommandOutcome::Acknowledged) {
            result.outcome = RadioCommandOutcome::Unknown;
            result.message = tr("PTT state remains unknown until recovery.");
        } else if (!on && result.outcome == RadioCommandOutcome::Acknowledged) {
            m_pttMayBeOn = false;
        }
    }
    emit pttCompleted(result);
}

void RadioWorker::checkTxReady(quint64 clientId)
{
    if (!m_backend || m_controlUncertain || m_pttRecoveryRequired || m_pttMayBeOn) {
        emit txReady(clientId, false, tr("Radio control or PTT state is not ready for TX."));
        return;
    }
    RadioSnapshot snapshot;
    QString error;
    if (!m_backend->read(snapshot, &error)) {
        markControlUncertain();
        snapshot.state = ConnectionState::Error;
        snapshot.message = error.isEmpty() ? tr("Cannot read radio before TX.") : error;
        emit snapshotChanged(snapshot);
        emit txReady(clientId, false, snapshot.message);
        return;
    }
    snapshot.state = ConnectionState::Connected;
    emit snapshotChanged(snapshot);
    emit txReady(clientId, true, {});
}

void RadioWorker::pollRadio()
{
    if (m_backend == nullptr) {
        return;
    }
    RadioSnapshot snapshot;
    snapshot.state = ConnectionState::Connected;
    QString error;
    if (!m_backend->read(snapshot, &error)) {
        markControlUncertain();
        snapshot.state = ConnectionState::Error;
        snapshot.message = error;
        m_pollTimer->stop();
        m_backend->close();
        delete m_backend;
        m_backend = nullptr;
    }
    emit snapshotChanged(snapshot);
}

RadioController::RadioController(QObject *parent, RadioWorker::BackendFactory backendFactory)
    : QObject(parent)
    , m_pttGeneration(std::make_shared<std::atomic<quint64>>(0))
    , m_modeGeneration(std::make_shared<std::atomic<quint64>>(0))
    , m_worker(new RadioWorker(nullptr, m_pttGeneration, std::move(backendFactory), m_modeGeneration))
{
    qRegisterMetaType<RadioConfig>();
    qRegisterMetaType<RadioSnapshot>();
    qRegisterMetaType<RadioMode>();
    qRegisterMetaType<RadioModeResult>();
    qRegisterMetaType<RadioPttResult>();
    m_worker->moveToThread(&m_thread);
    connect(this, &RadioController::connectRequested,
            m_worker, &RadioWorker::connectRadioForGeneration, Qt::QueuedConnection);
    connect(this, &RadioController::disconnectRequested,
            m_worker, &RadioWorker::disconnectRadioForGeneration, Qt::QueuedConnection);
    connect(this, &RadioController::tuneRequested,
            m_worker, &RadioWorker::setFrequency, Qt::QueuedConnection);
    connect(this, &RadioController::focusRequested,
            m_worker, &RadioWorker::setVfoFocus, Qt::QueuedConnection);
    connect(this, &RadioController::modeRequested,
            m_worker, &RadioWorker::setMode, Qt::QueuedConnection);
    connect(this, &RadioController::pttRequested,
            m_worker, &RadioWorker::setPtt, Qt::QueuedConnection);
    connect(this, &RadioController::txReadyRequested,
            m_worker, &RadioWorker::checkTxReady, Qt::QueuedConnection);
    connect(m_worker, &RadioWorker::snapshotForController,
            this, [this](const RadioSnapshot &snapshot, quint64 generation) {
               if (generation != m_connectionGeneration) return;
               m_snapshot = snapshot;
               emit snapshotChanged(snapshot);
            }, Qt::QueuedConnection);
    connect(m_worker, &RadioWorker::modeCompleted,
            this, &RadioController::modeCompleted, Qt::QueuedConnection);
    connect(m_worker, &RadioWorker::pttCompleted,
            this, &RadioController::pttCompleted, Qt::QueuedConnection);
    connect(m_worker, &RadioWorker::txReady,
            this, &RadioController::txReady, Qt::QueuedConnection);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    m_thread.start();
}

RadioController::~RadioController()
{
    cancelPendingPttOn();
    cancelPendingModeChanges();
    if (m_thread.isRunning()) {
        QMetaObject::invokeMethod(m_worker, "disconnectRadio",
                                  Qt::BlockingQueuedConnection);
        m_thread.quit();
        m_thread.wait();
    }
    m_worker = nullptr;
}

void RadioController::connectRadio(const RadioConfig &config)
{
    if (m_txOwner) {
        emit controlRejected(tr("Cannot reconnect radio while RTTY TX owns it."));
        return;
    }
    cancelPendingPttOn();
    cancelPendingModeChanges();
    m_snapshot = {};
    const quint64 generation = ++m_connectionGeneration;
    emit connectionInvalidated();
    if (generation == m_connectionGeneration) emit connectRequested(config, generation);
}

void RadioController::disconnectRadio()
{
    if (m_txOwner) {
        emit controlRejected(tr("Cannot disconnect radio while RTTY TX owns it."));
        return;
    }
    cancelPendingPttOn();
    cancelPendingModeChanges();
    m_snapshot = {};
    const quint64 generation = ++m_connectionGeneration;
    emit connectionInvalidated();
    if (generation == m_connectionGeneration) emit disconnectRequested(generation);
}

void RadioController::setFrequency(qint64 frequencyHz, int vfo)
{
    if (m_txOwner) {
        emit controlRejected(tr("Cannot tune radio while RTTY TX owns it."));
        return;
    }
    emit tuneRequested(frequencyHz, vfo);
}

void RadioController::setVfoFocus(int vfo)
{
    if (m_txOwner) {
        emit controlRejected(tr("Cannot change VFO focus while RTTY TX owns the radio."));
        return;
    }
    emit focusRequested(vfo);
}

bool RadioController::reserveTx(quint64 clientId, QString &error)
{
    error.clear();
    if (!clientId || m_txOwner) {
        error = tr("Radio is already reserved for TX or the client is invalid.");
        return false;
    }
    m_txOwner = clientId;
    cancelPendingPttOn();
    cancelPendingModeChanges();
    return true;
}

bool RadioController::requestTxReady(quint64 clientId, QString &error)
{
    error.clear();
    if (!clientId || m_txOwner != clientId) {
        error = tr("Radio TX reservation is not owned by this client.");
        return false;
    }
    emit txReadyRequested(clientId);
    return true;
}

bool RadioController::releaseTx(quint64 clientId, QString &error)
{
    error.clear();
    if (!clientId || m_txOwner != clientId) {
        error = tr("Radio TX reservation is not owned by this client.");
        return false;
    }
    m_txOwner = 0;
    return true;
}

void RadioController::setMode(quint64 requestId, RadioMode mode, int vfo, quint64 clientId)
{
    if (m_txOwner && m_txOwner != clientId) {
        emit modeCompleted({requestId, vfo, mode, RadioCommandOutcome::Rejected,
                            tr("Radio is reserved for another TX client."), clientId});
        return;
    }
    emit modeRequested(requestId, mode, vfo, m_modeGeneration->load(), clientId);
}

void RadioController::cancelPendingModeChanges()
{
    m_modeGeneration->fetch_add(1);
}

void RadioController::setPtt(quint64 requestId, bool on, quint64 clientId)
{
    if (m_txOwner && m_txOwner != clientId) {
        if (on) {
            emit pttCompleted({requestId, on, RadioCommandOutcome::Rejected,
                               tr("Radio is reserved for another TX client."), clientId});
            return;
        }
        emit txInterrupted(m_txOwner);
    }
    if (!on) cancelPendingPttOn();
    emit pttRequested(requestId, on, m_pttGeneration->load(), clientId);
}

void RadioController::cancelPendingPttOn()
{
    m_pttGeneration->fetch_add(1);
}

} // namespace logger
