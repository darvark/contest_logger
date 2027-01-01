// SPDX-License-Identifier: GPL-3.0-only
/*
 * Copyright (C) 2026 Marcin SP6MI.
 */

#include "logger/radio/radio_service.h"

#include <QTimer>

#include <memory>

#include <mutex>

#ifdef LOGGER_WITH_HAMLIB
#include "hamlib_backends.h"
#endif

namespace logger {

class RadioWorker::Backend {
public:
    virtual ~Backend() = default;
    virtual bool open(const RadioConfig &config, QString *error) = 0;
    virtual void close() = 0;
    virtual bool read(RadioSnapshot &snapshot, QString *error) = 0;
    virtual bool setFrequency(qint64 frequencyHz, int vfo, QString *error) = 0;
    virtual bool setVfoFocus(int vfo, QString *error) = 0;
    virtual bool supportsVfo(int vfo) const = 0;
    virtual bool setMode(const QString &mode, int vfo, QString *error) = 0;
    virtual bool readMode(int vfo, QString *mode, QString *error) = 0;
    virtual bool readVfoFrequency(int vfo, qint64 *frequency, QString *error) = 0;
};

namespace {

bool supportedCatMode(const QString &mode)
{
    return mode == QLatin1String("USB") || mode == QLatin1String("LSB")
        || mode == QLatin1String("PKTUSB") || mode == QLatin1String("PKTLSB")
        || mode == QLatin1String("RTTY") || mode == QLatin1String("RTTYR");
}

QString mockNormalizedMode(const QString &mode)
{
    if (mode == QLatin1String("PKTUSB") || mode == QLatin1String("PKTLSB"))
        return QStringLiteral("DATA");
    return mode;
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
        m_modeBehavior = config.mockModeCommandBehavior;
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
        if (m_failModeRead || (m_modeWritten
            && m_modeBehavior == MockModeCommandBehavior::SnapshotReadError)) {
            if (error != nullptr) {
                *error = QStringLiteral("Mock mode read failed.");
            }
            return false;
        }
        snapshot.dualVfoSupported = true;
        snapshot.dualReceiveSupported = m_dualReceiveSupported;
        snapshot.focusVfo = m_focusVfo;
        snapshot.vfos = {
            {QStringLiteral("A"), 0, m_frequencyHz[0], mockNormalizedMode(m_modes[0]),
             ConnectionState::Connected, m_modes[0]},
            {QStringLiteral("B"), 1, m_frequencyHz[1], mockNormalizedMode(m_modes[1]),
             ConnectionState::Connected, m_modes[1]}
        };
        if (m_modeWritten && m_modeBehavior == MockModeCommandBehavior::SnapshotReadMismatch) {
            snapshot.vfos[m_writtenVfo].catMode = QStringLiteral("CW");
        }
        if (m_modeWritten && m_modeBehavior == MockModeCommandBehavior::SnapshotFrequencyInvalid) {
            snapshot.vfos[m_writtenVfo].frequencyHz = 0;
        }
        snapshot.frequencyHz = m_frequencyHz[m_focusVfo];
        snapshot.mode = mockNormalizedMode(m_modes[m_focusVfo]);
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

    bool supportsVfo(int vfo) const override
    {
        return m_open && vfo >= 0 && vfo < 2;
    }

    bool setMode(const QString &mode, int vfo, QString *error) override
    {
        m_modeWritten = true;
        m_writtenVfo = vfo;
        if (m_modeBehavior != MockModeCommandBehavior::ReadMismatch) {
            m_modes[vfo] = mode;
        }
        if (m_modeBehavior == MockModeCommandBehavior::WriteError) {
            if (error != nullptr) *error = QStringLiteral("Mock mode write failed.");
            return false;
        }
        m_failModeRead = m_modeBehavior == MockModeCommandBehavior::ReadError;
        return true;
    }

    bool readMode(int vfo, QString *mode, QString *error) override
    {
        if (m_failModeRead) {
            if (error != nullptr) *error = QStringLiteral("Mock mode read failed.");
            return false;
        }
        *mode = m_modes[vfo];
        return true;
    }

    bool readVfoFrequency(int vfo, qint64 *frequency, QString *) override
    {
        *frequency = m_frequencyHz[vfo];
        return true;
    }

private:
    bool m_open = false;
    qint64 m_frequencyHz[2]{14'025'000, 7'025'000};
    int m_focusVfo = 0;
    bool m_dualReceiveSupported = true;
    QString m_modes[2]{QStringLiteral("CW"), QStringLiteral("CW")};
    MockModeCommandBehavior m_modeBehavior = MockModeCommandBehavior::Normal;
    bool m_failModeRead = false;
    bool m_modeWritten = false;
    int m_writtenVfo = 0;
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
    if (mode & (RIG_MODE_PKTUSB | RIG_MODE_PKTLSB)) return QStringLiteral("DATA");
    return QStringLiteral("Unknown");
}

QString catModeName(rmode_t mode)
{
    const char *name = rig_strrmode(mode);
    return name != nullptr ? QString::fromLatin1(name) : QString();
}

rmode_t catModeValue(const QString &mode)
{
    if (mode == QLatin1String("USB")) return RIG_MODE_USB;
    if (mode == QLatin1String("LSB")) return RIG_MODE_LSB;
    if (mode == QLatin1String("PKTUSB")) return RIG_MODE_PKTUSB;
    if (mode == QLatin1String("PKTLSB")) return RIG_MODE_PKTLSB;
    if (mode == QLatin1String("RTTY")) return RIG_MODE_RTTY;
    if (mode == QLatin1String("RTTYR")) return RIG_MODE_RTTYR;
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
                ConnectionState::Connected, catModeName(mode)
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

    bool supportsVfo(int vfo) const override
    {
        return m_rig != nullptr && m_open && vfo >= 0
            && vfo <= (m_dualVfoSupported ? 1 : 0);
    }

    bool setMode(const QString &mode, int vfo, QString *error) override
    {
        const int result = rig_set_mode(m_rig, vfoId(vfo), catModeValue(mode),
                                        RIG_PASSBAND_NOCHANGE);
        if (result != RIG_OK) {
            if (error != nullptr) *error = QString::fromLocal8Bit(rigerror(result));
            return false;
        }
        return true;
    }

    bool readMode(int vfo, QString *mode, QString *error) override
    {
        const int timeout = rig_get_cache_timeout_ms(m_rig, HAMLIB_CACHE_MODE);
        if (timeout < 0 && timeout != HAMLIB_CACHE_ALWAYS) {
            if (error != nullptr) *error = QStringLiteral("Cannot inspect Hamlib mode cache.");
            return false;
        }
        const int cacheResult = rig_set_cache_timeout_ms(m_rig, HAMLIB_CACHE_MODE, 0);
        if (cacheResult != RIG_OK) {
            if (error != nullptr) *error = QString::fromLocal8Bit(rigerror(cacheResult));
            return false;
        }
        rmode_t actual = RIG_MODE_NONE;
        pbwidth_t passband = 0;
        const int result = rig_get_mode(m_rig, vfoId(vfo), &actual, &passband);
        const int restoreResult = rig_set_cache_timeout_ms(m_rig, HAMLIB_CACHE_MODE, timeout);
        if (restoreResult != RIG_OK) {
            if (error != nullptr) {
                *error = QStringLiteral("Cannot restore Hamlib mode cache: %1")
                             .arg(QString::fromLocal8Bit(rigerror(restoreResult)));
            }
            return false;
        }
        if (result != RIG_OK) {
            if (error != nullptr) *error = QString::fromLocal8Bit(rigerror(result));
            return false;
        }
        *mode = catModeName(actual);
        return true;
    }

    bool readVfoFrequency(int vfo, qint64 *frequency, QString *error) override
    {
        const int timeout = rig_get_cache_timeout_ms(m_rig, HAMLIB_CACHE_FREQ);
        if (timeout < 0 && timeout != HAMLIB_CACHE_ALWAYS) {
            if (error != nullptr) *error = QStringLiteral("Cannot inspect Hamlib frequency cache.");
            return false;
        }
        const int cacheResult = rig_set_cache_timeout_ms(m_rig, HAMLIB_CACHE_FREQ, 0);
        if (cacheResult != RIG_OK) {
            if (error != nullptr) *error = QString::fromLocal8Bit(rigerror(cacheResult));
            return false;
        }
        freq_t actual = 0;
        const int result = rig_get_freq(m_rig, vfoId(vfo), &actual);
        const int restoreResult = rig_set_cache_timeout_ms(m_rig, HAMLIB_CACHE_FREQ, timeout);
        if (restoreResult != RIG_OK) {
            if (error != nullptr) {
                *error = QStringLiteral("Cannot restore Hamlib frequency cache: %1")
                             .arg(QString::fromLocal8Bit(rigerror(restoreResult)));
            }
            return false;
        }
        if (result != RIG_OK || actual <= 0) {
            if (error != nullptr) {
                *error = result != RIG_OK ? QString::fromLocal8Bit(rigerror(result))
                                          : QStringLiteral("Invalid VFO frequency.");
            }
            return false;
        }
        *frequency = static_cast<qint64>(actual);
        return true;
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

    RIG *m_rig = nullptr;
    bool m_open = false;
    bool m_dualVfoSupported = false;
    bool m_dualReceiveSupported = false;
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

RadioWorker::RadioWorker(QObject *parent)
    : QObject(parent)
{
}

RadioWorker::~RadioWorker()
{
    disconnectRadio();
}

void RadioWorker::connectRadio(const RadioConfig &config)
{
    disconnectRadio();
    RadioSnapshot snapshot;
    snapshot.state = ConnectionState::Connecting;
    snapshot.message = tr("Connecting to radio...");
    emit snapshotChanged(snapshot);

    if (config.backend == RadioBackendType::Mock) {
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
        snapshot.state = ConnectionState::Error;
        snapshot.message = error;
        m_backend->close();
        delete m_backend;
        m_backend = nullptr;
        emit snapshotChanged(snapshot);
        return;
    }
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

void RadioWorker::setFrequency(qint64 frequencyHz, int vfo)
{
    RadioSnapshot snapshot;
    QString error;
    if (m_backend == nullptr) {
        snapshot.state = ConnectionState::Disconnected;
        snapshot.message = tr("Cannot tune: radio is disconnected.");
    } else if (!m_backend->setFrequency(frequencyHz, vfo, &error)) {
        snapshot.state = ConnectionState::Error;
        snapshot.message = tr("Unable to tune radio: %1").arg(error);
    } else if (!m_backend->read(snapshot, &error)) {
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
        snapshot.state = ConnectionState::Error;
        snapshot.message = error;
    } else if (!m_backend->read(snapshot, &error)) {
        snapshot.state = ConnectionState::Error;
        snapshot.message = error;
    } else {
        snapshot.state = ConnectionState::Connected;
        snapshot.message = tr("RX focus changed to VFO %1.").arg(vfo == 0 ? 'A' : 'B');
    }
    emit snapshotChanged(snapshot);
}

void RadioWorker::setMode(quint64 requestId, quint64 generation, const QString &mode, int vfo)
{
    RadioCommandResult result = RadioCommandResult::Rejected;
    QString error;
    if (!supportedCatMode(mode)) {
        error = tr("Unsupported CAT mode: %1").arg(mode);
    } else if (m_backend == nullptr) {
        error = tr("Cannot change mode: radio is disconnected.");
    } else if (!m_backend->supportsVfo(vfo)) {
        error = tr("Selected radio does not support the requested VFO.");
    } else {
        result = RadioCommandResult::Unknown;
        if (m_backend->setMode(mode, vfo, &error)) {
            QString actual;
            if (m_backend->readMode(vfo, &actual, &error)) {
                if (actual == mode) {
                    RadioSnapshot snapshot;
                    qint64 frequency = 0;
                    if (m_backend->read(snapshot, &error)
                        && vfo < snapshot.vfos.size()
                        && snapshot.vfos.at(vfo).number == vfo
                        && snapshot.vfos.at(vfo).catMode == mode
                        && snapshot.vfos.at(vfo).frequencyHz > 0
                        && m_backend->readVfoFrequency(vfo, &frequency, &error)
                        && frequency > 0) {
                        snapshot.vfos[vfo].frequencyHz = frequency;
                        if (snapshot.focusVfo == vfo) snapshot.frequencyHz = frequency;
                        snapshot.state = ConnectionState::Connected;
                        snapshot.message = tr("Radio mode changed.");
                        emit snapshotChanged(snapshot);
                        result = RadioCommandResult::Acknowledged;
                    } else if (error.isEmpty()) {
                        error = tr("Radio status did not confirm the requested VFO mode and frequency.");
                    }
                } else {
                    error = tr("Mode readback did not match: requested %1, received %2.")
                                .arg(mode, actual);
                }
            }
        }
        if (result == RadioCommandResult::Unknown && error.isEmpty()) {
            error = tr("Radio mode could not be confirmed.");
        }
    }
    emit modeCommandFinished(requestId, generation, result, error);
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
        snapshot.state = ConnectionState::Error;
        snapshot.message = error;
        m_pollTimer->stop();
        m_backend->close();
        delete m_backend;
        m_backend = nullptr;
    }
    emit snapshotChanged(snapshot);
}

RadioController::RadioController(QObject *parent)
    : QObject(parent)
    , m_worker(new RadioWorker)
{
    qRegisterMetaType<RadioConfig>();
    qRegisterMetaType<RadioSnapshot>();
    qRegisterMetaType<RadioCommandResult>();
    m_worker->moveToThread(&m_thread);
    connect(this, &RadioController::connectRequested,
            m_worker, &RadioWorker::connectRadio, Qt::QueuedConnection);
    connect(this, &RadioController::disconnectRequested,
            m_worker, &RadioWorker::disconnectRadio, Qt::QueuedConnection);
    connect(this, &RadioController::tuneRequested,
            m_worker, &RadioWorker::setFrequency, Qt::QueuedConnection);
    connect(this, &RadioController::focusRequested,
            m_worker, &RadioWorker::setVfoFocus, Qt::QueuedConnection);
    connect(this, &RadioController::modeRequested,
            m_worker, &RadioWorker::setMode, Qt::QueuedConnection);
    connect(m_worker, &RadioWorker::snapshotChanged,
            this, &RadioController::snapshotChanged, Qt::QueuedConnection);
    connect(m_worker, &RadioWorker::modeCommandFinished, this,
            [this](quint64 requestId, quint64 generation, RadioCommandResult result,
                   const QString &error) {
                if (generation != m_connectionGeneration
                    && result != RadioCommandResult::Rejected) {
                    emit modeCommandFinished(requestId, RadioCommandResult::Unknown,
                                             tr("Radio connection changed before completion."));
                } else {
                    emit modeCommandFinished(requestId, result, error);
                }
            }, Qt::QueuedConnection);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    m_thread.start();
}

RadioController::~RadioController()
{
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
    ++m_connectionGeneration;
    emit connectRequested(config);
}

void RadioController::disconnectRadio()
{
    ++m_connectionGeneration;
    emit disconnectRequested();
}

void RadioController::setFrequency(qint64 frequencyHz, int vfo)
{
    emit tuneRequested(frequencyHz, vfo);
}

void RadioController::setVfoFocus(int vfo)
{
    emit focusRequested(vfo);
}

quint64 RadioController::setMode(const QString &mode, int vfo)
{
    if (++m_nextRequestId == 0) ++m_nextRequestId;
    emit modeRequested(m_nextRequestId, m_connectionGeneration, mode, vfo);
    return m_nextRequestId;
}

} // namespace logger
