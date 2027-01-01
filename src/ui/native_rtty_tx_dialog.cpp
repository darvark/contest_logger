// SPDX-License-Identifier: GPL-3.0-only
#include "logger/ui/native_rtty_tx_dialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QScrollArea>
#include <QSpinBox>
#include <QThread>
#include <QVariantMap>
#include <QVBoxLayout>

#include <algorithm>
#include <memory>
#include <utility>

namespace logger {
namespace {
struct Devices {
    std::vector<RttyOutputDevice> devices;
    std::string error;
};

QVariantMap deviceData(int index, const QString &name, const QString &host, int channels, bool valid)
{
    return {{QStringLiteral("index"), index}, {QStringLiteral("name"), name},
            {QStringLiteral("host"), host}, {QStringLiteral("channels"), channels},
            {QStringLiteral("valid"), valid}};
}
}

NativeRttyTxDialog::NativeRttyTxDialog(const NativeRttyTxSettings &config,
                                       const QString &settingsError, QWidget *parent,
                                       Enumerate enumerate)
    : QDialog(parent), m_config(config), m_device(new QComboBox(this)),
      m_channel(new QSpinBox(this)), m_sampleRate(new QSpinBox(this)),
      m_baud(new QDoubleSpinBox(this)), m_mark(new QDoubleSpinBox(this)),
      m_shift(new QDoubleSpinBox(this)), m_stopBits(new QComboBox(this)),
      m_finalMark(new QDoubleSpinBox(this)), m_amplitude(new QDoubleSpinBox(this)),
      m_preamble(new QSpinBox(this)), m_reverse(new QCheckBox(this)),
      m_usos(new QCheckBox(this)), m_variant(new QComboBox(this)), m_mode(new QComboBox(this)),
      m_lead(new QSpinBox(this)), m_tail(new QSpinBox(this)),
      m_commandTimeout(new QSpinBox(this)), m_maxPtt(new QSpinBox(this)), m_error(new QLabel(this))
{
    setWindowTitle(tr("Native RTTY AFSK TX settings"));
    auto *layout = new QVBoxLayout(this);
    auto *notice = new QLabel(tr("Configuration only: native TX is not available. "
                                 "Saving these settings does not change GTTY transmission."), this);
    notice->setWordWrap(true);
    layout->addWidget(notice);
    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    auto *content = new QWidget(scroll);
    auto *form = new QFormLayout(content);
    const auto &session = config.session;
    const auto &output = session.audio.output;
    const auto &waveform = session.audio.waveform;
    m_device->setObjectName(QStringLiteral("rttyTxOutputDevice"));
    m_device->addItem(tr("Loading audio devices..."));
    m_device->setEnabled(false);
    const auto setupInt = [](QSpinBox *control, const char *name, int min, int max, int value) {
        control->setObjectName(QLatin1String(name));
        control->setRange(min, max);
        control->setValue(value);
    };
    const auto setupDouble = [](QDoubleSpinBox *control, const char *name, double min, double max,
                                int decimals, double value) {
        control->setObjectName(QLatin1String(name));
        control->setDecimals(decimals);
        control->setRange(min, max);
        control->setValue(value);
    };
    setupInt(m_channel, "rttyTxOutputChannel", 1, 32, output.channel + 1);
    setupInt(m_sampleRate, "rttyTxSampleRate", 4000, 192000, static_cast<int>(output.sampleRate));
    setupDouble(m_baud, "rttyTxBaud", 30, 100, 6, waveform.baud);
    setupDouble(m_mark, "rttyTxMark", 0.000001, 96000, 6, waveform.markHz);
    setupDouble(m_shift, "rttyTxShift", 0.000001, 96000, 6, waveform.shiftHz);
    m_stopBits->setObjectName(QStringLiteral("rttyTxStopBits"));
    for (double bits : {1.0, 1.5, 2.0}) m_stopBits->addItem(QString::number(bits), bits);
    m_stopBits->setCurrentIndex(m_stopBits->findData(waveform.stopBits));
    setupDouble(m_finalMark, "rttyTxFinalMark", 1, 8, 3, waveform.finalMarkBits);
    setupDouble(m_amplitude, "rttyTxAmplitude", 0.000001, 1, 6, waveform.amplitude);
    setupInt(m_preamble, "rttyTxPreamble", 0, 10, waveform.preambleLetters);
    m_reverse->setObjectName(QStringLiteral("rttyTxReverse"));
    m_reverse->setChecked(waveform.reverse);
    m_usos->setObjectName(QStringLiteral("rttyTxUsos"));
    m_usos->setChecked(waveform.unshiftOnSpace);
    m_variant->setObjectName(QStringLiteral("rttyTxVariant"));
    m_variant->addItem(QStringLiteral("ITA2"), QStringLiteral("ita2"));
    m_variant->addItem(QStringLiteral("US TTY"), QStringLiteral("ustty"));
    const QString variant = waveform.variant == RttyBaudotVariant::Ita2 ? QStringLiteral("ita2")
        : waveform.variant == RttyBaudotVariant::UsTty ? QStringLiteral("ustty") : QString();
    m_variant->setCurrentIndex(m_variant->findData(variant));
    m_mode->setObjectName(QStringLiteral("rttyTxMode"));
    m_mode->addItem(QStringLiteral("USB"), static_cast<int>(RadioMode::Usb));
    m_mode->addItem(QStringLiteral("LSB"), static_cast<int>(RadioMode::Lsb));
    m_mode->addItem(QStringLiteral("Packet USB"), static_cast<int>(RadioMode::PacketUsb));
    m_mode->addItem(QStringLiteral("Packet LSB"), static_cast<int>(RadioMode::PacketLsb));
    m_mode->setCurrentIndex(m_mode->findData(static_cast<int>(session.mode)));
    setupInt(m_lead, "rttyTxLead", 0, 10000, session.leadMs);
    setupInt(m_tail, "rttyTxTail", 0, 10000, session.tailMs);
    setupInt(m_commandTimeout, "rttyTxCommandTimeout", 100, 30000, session.commandTimeoutMs);
    setupInt(m_maxPtt, "rttyTxMaxPtt", 100, 600000, session.maxPttMs);
    form->addRow(tr("Output device"), m_device);
    form->addRow(tr("Output channel (1-based)"), m_channel);
    form->addRow(tr("Sample rate (Hz)"), m_sampleRate);
    form->addRow(tr("Baud"), m_baud);
    form->addRow(tr("Mark frequency (Hz)"), m_mark);
    form->addRow(tr("Shift (Hz)"), m_shift);
    form->addRow(tr("Stop bits"), m_stopBits);
    form->addRow(tr("Final mark (bits)"), m_finalMark);
    form->addRow(tr("Amplitude (0–1)"), m_amplitude);
    form->addRow(tr("Preamble LTRS characters"), m_preamble);
    form->addRow(tr("Reverse"), m_reverse);
    form->addRow(tr("Unshift on space"), m_usos);
    form->addRow(tr("Baudot variant"), m_variant);
    form->addRow(tr("Radio mode"), m_mode);
    form->addRow(tr("PTT method"), new QLabel(tr("CAT (experimental)"), content));
    form->addRow(tr("PTT lead (ms)"), m_lead);
    form->addRow(tr("PTT tail (ms)"), m_tail);
    form->addRow(tr("Command timeout (ms)"), m_commandTimeout);
    form->addRow(tr("Maximum PTT time (ms)"), m_maxPtt);
    scroll->setWidget(content);
    layout->addWidget(scroll);
    m_error->setObjectName(QStringLiteral("rttyTxSettingsError"));
    m_error->setWordWrap(true);
    m_error->setText(settingsError);
    layout->addWidget(m_error);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &NativeRttyTxDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
    resize(520, 650);

    auto devices = std::make_shared<Devices>();
    auto *thread = QThread::create([devices, enumerate = std::move(enumerate)] {
        devices->devices = enumerate(devices->error);
    });
    connect(thread, &QThread::finished, this, [this, devices, settingsError] {
        m_enumerating = false;
        m_enumerationError = QString::fromStdString(devices->error);
        m_device->clear();
        const auto defaultDevice = std::find_if(devices->devices.begin(), devices->devices.end(),
            [](const RttyOutputDevice &device) { return device.isDefault && device.outputChannels > 0; });
        const bool hasDefault = defaultDevice != devices->devices.end();
        m_device->addItem(tr("System default"),
                          deviceData(-1, {}, {}, hasDefault ? defaultDevice->outputChannels : 0,
                                     hasDefault));
        int selected = m_config.session.audio.output.deviceIndex == -1 ? 0 : -1;
        for (const auto &device : devices->devices) {
            const auto matches = std::count_if(devices->devices.begin(), devices->devices.end(),
                [&](const RttyOutputDevice &other) {
                    return other.name == device.name && other.hostApi == device.hostApi;
                });
            const QString name = QString::fromStdString(device.name);
            const QString host = QString::fromStdString(device.hostApi);
            m_device->addItem(QStringLiteral("%1 — %2 [%3]").arg(host, name).arg(device.index),
                              deviceData(device.index, name, host, device.outputChannels,
                                         matches == 1 && device.outputChannels > 0));
            const auto &output = m_config.session.audio.output;
            if (device.index == output.deviceIndex && device.name == output.deviceName
                && device.hostApi == output.hostApi) selected = m_device->count() - 1;
        }
        if (selected < 0) {
            m_device->addItem(tr("Previously selected output is unavailable; select a device"),
                              deviceData(-1, {}, {}, 0, false));
            selected = m_device->count() - 1;
        }
        m_device->setCurrentIndex(selected);
        m_device->setEnabled(true);
        QString message = settingsError;
        if (!m_enumerationError.isEmpty()) {
            if (!message.isEmpty()) message += QLatin1Char('\n');
            message += tr("Audio device enumeration failed: %1").arg(m_enumerationError);
        }
        m_error->setText(message);
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit,
            thread, [thread] { thread->wait(); });
    thread->start();
}

void NativeRttyTxDialog::accept()
{
    if (m_enumerating) {
        m_error->setText(tr("Wait for audio device enumeration."));
        return;
    }
    if (!m_enumerationError.isEmpty()) {
        m_error->setText(tr("Audio device enumeration failed: %1").arg(m_enumerationError));
        return;
    }
    const auto device = m_device->currentData().toMap();
    if (!device.value(QStringLiteral("valid")).toBool()) {
        m_error->setText(tr("Select an available, uniquely named audio output."));
        return;
    }
    const int index = device.value(QStringLiteral("index")).toInt();
    const int channel = m_channel->value() - 1;
    if (channel >= device.value(QStringLiteral("channels")).toInt()) {
        m_error->setText(tr("The selected output channel is unavailable."));
        return;
    }
    NativeRttyTxSettings result;
    auto &session = result.session;
    auto &output = session.audio.output;
    auto &waveform = session.audio.waveform;
    output.deviceIndex = index;
    output.deviceName = device.value(QStringLiteral("name")).toString().toStdString();
    output.hostApi = device.value(QStringLiteral("host")).toString().toStdString();
    output.channel = channel;
    output.sampleRate = m_sampleRate->value();
    waveform.sampleRate = output.sampleRate;
    waveform.baud = m_baud->value();
    waveform.markHz = m_mark->value();
    waveform.shiftHz = m_shift->value();
    waveform.stopBits = m_stopBits->currentData().toDouble();
    waveform.finalMarkBits = m_finalMark->value();
    waveform.amplitude = static_cast<float>(m_amplitude->value());
    waveform.preambleLetters = m_preamble->value();
    waveform.reverse = m_reverse->isChecked();
    waveform.unshiftOnSpace = m_usos->isChecked();
    const QString variant = m_variant->currentData().toString();
    if (variant == QLatin1String("ita2")) waveform.variant = RttyBaudotVariant::Ita2;
    else if (variant == QLatin1String("ustty")) waveform.variant = RttyBaudotVariant::UsTty;
    else {
        m_error->setText(tr("Select a supported Baudot variant."));
        return;
    }
    session.mode = static_cast<RadioMode>(m_mode->currentData().toInt());
    session.leadMs = m_lead->value();
    session.tailMs = m_tail->value();
    session.commandTimeoutMs = m_commandTimeout->value();
    session.maxPttMs = m_maxPtt->value();
    QString error;
    if (!validateNativeRttyTxSettings(result, error)) {
        m_error->setText(error);
        return;
    }
    m_config = std::move(result);
    QDialog::accept();
}

NativeRttyFskDialog::NativeRttyFskDialog(const NativeRttyFskSettings &config,
                                         const QString &settingsError, QWidget *parent)
    : QDialog(parent), m_config(config), m_path(new QLineEdit(this)),
      m_output(new QComboBox(this)), m_markAsserted(new QCheckBox(this)),
      m_baud(new QDoubleSpinBox(this)), m_stopBits(new QComboBox(this)),
      m_preamble(new QSpinBox(this)), m_usos(new QCheckBox(this)),
      m_variant(new QComboBox(this)), m_mode(new QComboBox(this)),
      m_lateness(new QSpinBox(this)), m_lead(new QSpinBox(this)),
      m_tail(new QSpinBox(this)), m_commandTimeout(new QSpinBox(this)),
      m_maxPtt(new QSpinBox(this)), m_error(new QLabel(this))
{
    setWindowTitle(tr("Native RTTY FSK TX settings"));
    auto *layout = new QVBoxLayout(this);
    auto *notice = new QLabel(tr("Configuration only: native TX is not available. "
                                 "Saving does not open the port or change GTTY. "
                                 "Opening a serial port can change DTR and RTS; verify that neither "
                                 "controls PTT. UART requires a verified five-bit interface."), this);
    notice->setWordWrap(true);
    layout->addWidget(notice);
    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    auto *content = new QWidget(scroll);
    auto *form = new QFormLayout(content);
    const auto &s = config.session;
    const auto setupInt = [](QSpinBox *control, const char *name, int min, int max, int value) {
        control->setObjectName(QLatin1String(name));
        control->setRange(min, max);
        control->setValue(value);
    };
    m_path->setObjectName(QStringLiteral("rttyFskPath"));
    m_path->setText(config.path);
    m_output->setObjectName(QStringLiteral("rttyFskOutput"));
    m_output->addItem(QStringLiteral("DTR"), static_cast<int>(NativeRttyFskOutput::Dtr));
    m_output->addItem(QStringLiteral("RTS"), static_cast<int>(NativeRttyFskOutput::Rts));
    m_output->addItem(QStringLiteral("UART / TXD"), static_cast<int>(NativeRttyFskOutput::Uart));
    m_output->setCurrentIndex(m_output->findData(static_cast<int>(config.output)));
    m_markAsserted->setObjectName(QStringLiteral("rttyFskMarkAsserted"));
    m_markAsserted->setChecked(config.markAsserted);
    m_baud->setObjectName(QStringLiteral("rttyFskBaud"));
    m_baud->setDecimals(6);
    m_baud->setRange(30, 100);
    m_baud->setValue(s.baud);
    m_stopBits->setObjectName(QStringLiteral("rttyFskStopBits"));
    for (double bits : {1.0, 1.5, 2.0}) m_stopBits->addItem(QString::number(bits), bits);
    m_stopBits->setCurrentIndex(m_stopBits->findData(s.frame.stopBits));
    setupInt(m_preamble, "rttyFskPreamble", 0, 10, s.frame.preambleLetters);
    m_usos->setObjectName(QStringLiteral("rttyFskUsos"));
    m_usos->setChecked(s.frame.unshiftOnSpace);
    m_variant->setObjectName(QStringLiteral("rttyFskVariant"));
    m_variant->addItem(QStringLiteral("ITA2"), static_cast<int>(RttyBaudotVariant::Ita2));
    m_variant->addItem(QStringLiteral("US TTY"), static_cast<int>(RttyBaudotVariant::UsTty));
    m_variant->setCurrentIndex(m_variant->findData(static_cast<int>(s.frame.variant)));
    m_mode->setObjectName(QStringLiteral("rttyFskMode"));
    m_mode->addItem(QStringLiteral("RTTY"), static_cast<int>(RadioMode::Rtty));
    m_mode->addItem(QStringLiteral("RTTY-R"), static_cast<int>(RadioMode::RttyReverse));
    m_mode->setCurrentIndex(m_mode->findData(static_cast<int>(s.mode)));
    setupInt(m_lateness, "rttyFskLateness", 1, 16666, static_cast<int>(
                 std::chrono::duration_cast<std::chrono::microseconds>(s.maxLateness).count()));
    setupInt(m_lead, "rttyFskLead", 0, 10000, s.leadMs);
    setupInt(m_tail, "rttyFskTail", 0, 10000, s.tailMs);
    setupInt(m_commandTimeout, "rttyFskCommandTimeout", 100, 30000, s.commandTimeoutMs);
    setupInt(m_maxPtt, "rttyFskMaxPtt", 100, 600000, s.maxPttMs);
    form->addRow(tr("Serial device"), m_path);
    form->addRow(tr("FSK output"), m_output);
    form->addRow(tr("Mark asserts DTR/RTS"), m_markAsserted);
    form->addRow(tr("Baud"), m_baud);
    form->addRow(tr("Stop bits"), m_stopBits);
    form->addRow(tr("Preamble LTRS characters"), m_preamble);
    form->addRow(tr("Unshift on space"), m_usos);
    form->addRow(tr("Baudot variant"), m_variant);
    form->addRow(tr("Radio mode"), m_mode);
    form->addRow(tr("Maximum line lateness (µs)"), m_lateness);
    form->addRow(tr("PTT method"), new QLabel(tr("CAT (experimental)"), content));
    form->addRow(tr("PTT lead (ms)"), m_lead);
    form->addRow(tr("PTT tail (ms)"), m_tail);
    form->addRow(tr("Command timeout (ms)"), m_commandTimeout);
    form->addRow(tr("Maximum PTT time (ms)"), m_maxPtt);
    const auto updateOutput = [this] {
        const bool line = m_output->currentData().toInt() != static_cast<int>(NativeRttyFskOutput::Uart);
        m_markAsserted->setEnabled(line);
        m_lateness->setEnabled(line);
    };
    connect(m_output, &QComboBox::currentIndexChanged, this, updateOutput);
    updateOutput();
    scroll->setWidget(content);
    layout->addWidget(scroll);
    m_error->setObjectName(QStringLiteral("rttyFskSettingsError"));
    m_error->setWordWrap(true);
    m_error->setText(settingsError);
    layout->addWidget(m_error);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &NativeRttyFskDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
    resize(520, 650);
}

void NativeRttyFskDialog::accept()
{
    NativeRttyFskSettings result;
    result.path = m_path->text();
    result.output = static_cast<NativeRttyFskOutput>(m_output->currentData().toInt());
    result.markAsserted = m_markAsserted->isChecked();
    auto &s = result.session;
    s.baud = m_baud->value();
    s.frame.stopBits = m_stopBits->currentData().toDouble();
    s.frame.preambleLetters = m_preamble->value();
    s.frame.unshiftOnSpace = m_usos->isChecked();
    s.frame.variant = static_cast<RttyBaudotVariant>(m_variant->currentData().toInt());
    s.mode = static_cast<RadioMode>(m_mode->currentData().toInt());
    s.maxLateness = std::chrono::microseconds(m_lateness->value());
    s.leadMs = m_lead->value();
    s.tailMs = m_tail->value();
    s.commandTimeoutMs = m_commandTimeout->value();
    s.maxPttMs = m_maxPtt->value();
    QString error;
    if (m_output->currentIndex() < 0 || m_stopBits->currentIndex() < 0
        || m_variant->currentIndex() < 0 || m_mode->currentIndex() < 0) {
        m_error->setText(tr("Select supported FSK options."));
        return;
    }
    if (!validateNativeRttyFskSettings(result, error)) {
        m_error->setText(error);
        return;
    }
    m_config = std::move(result);
    QDialog::accept();
}

} // namespace logger
