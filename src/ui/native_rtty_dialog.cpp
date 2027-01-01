// SPDX-License-Identifier: GPL-3.0-only
#include "logger/ui/native_rtty_dialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QHBoxLayout>
#include <QPushButton>
#include <QSpinBox>
#include <QThread>
#include <QVariantMap>
#include <QVBoxLayout>

#include <algorithm>
#include <memory>

namespace logger {
namespace {
struct Devices {
    std::vector<RttyInputDevice> devices;
    std::string error;
};

QVariantMap deviceData(int index, const QString &name, const QString &host,
                       int channels, bool valid)
{
    return {{QStringLiteral("index"), index}, {QStringLiteral("name"), name},
            {QStringLiteral("host"), host}, {QStringLiteral("channels"), channels},
            {QStringLiteral("valid"), valid}};
}
}

NativeRttyDialog::NativeRttyDialog(const NativeRttySettings &config, const QString &settingsError,
                                   QWidget *parent, Enumerate enumerate)
    : QDialog(parent), m_config(config), m_engine(new QComboBox(this)),
      m_device(new QComboBox(this)), m_channel(new QSpinBox(this)),
      m_sampleRate(new QSpinBox(this)), m_baud(new QDoubleSpinBox(this)),
      m_mark(new QDoubleSpinBox(this)), m_shift(new QDoubleSpinBox(this)),
      m_afcRange(new QDoubleSpinBox(this)), m_squelch(new QDoubleSpinBox(this)),
      m_reverse(new QCheckBox(this)), m_afc(new QCheckBox(this)),
      m_atc(new QCheckBox(this)), m_usos(new QCheckBox(this)), m_error(new QLabel(this))
{
    setWindowTitle(tr("Native RTTY RX settings"));
    auto *layout = new QVBoxLayout(this);
    auto *form = new QFormLayout;
    m_engine->setObjectName(QStringLiteral("rttyEngine"));
    m_engine->addItem(QStringLiteral("GTTY Matched (Selective)"), QStringLiteral("gtty-matched"));
    auto *additional = new QWidget(this);
    auto *additionalLayout = new QVBoxLayout(additional);
    additionalLayout->setContentsMargins(0, 0, 0, 0);
    for (const auto engine : selectableAdditionalRttyEngines()) {
        const bool available = rttyDecoderEngineAvailable(engine);
        const bool selected = std::find(config.receiver.additionalEngines.begin(),
                                        config.receiver.additionalEngines.end(), engine)
            != config.receiver.additionalEngines.end();
        auto *row = new QWidget(additional);
        auto *rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        auto *check = new QCheckBox(available ? additionalRttyEngineLabel(engine)
                                              : tr("%1 (not available)").arg(additionalRttyEngineLabel(engine)),
                                    row);
        check->setObjectName(QStringLiteral("rttyEngine-") + additionalRttyEngineId(engine));
        check->setEnabled(available || selected);
        check->setChecked(selected);
        rowLayout->addWidget(check, 1);
        auto *configure = new QPushButton(tr("Configure..."), row);
        configure->setObjectName(QStringLiteral("rttyEngineSettings-") + additionalRttyEngineId(engine));
        connect(configure, &QPushButton::clicked, this, [this, engine] {
            configureAdditionalDecoder(engine);
        });
        rowLayout->addWidget(configure);
        additionalLayout->addWidget(row);
        m_additionalEngines.emplace_back(engine, check);
    }
    m_device->setObjectName(QStringLiteral("rttyInputDevice"));
    m_device->addItem(tr("Loading audio devices..."));
    m_device->setEnabled(false);
    m_channel->setObjectName(QStringLiteral("rttyInputChannel"));
    m_channel->setRange(0, 256);
    m_channel->setSpecialValueText(tr("Mix first two / mono"));
    m_channel->setValue(config.receiver.input.channel + 1);
    m_sampleRate->setObjectName(QStringLiteral("rttySampleRate"));
    m_sampleRate->setRange(0, 192000);
    m_sampleRate->setSpecialValueText(tr("Device default"));
    m_sampleRate->setSuffix(tr(" Hz"));
    m_sampleRate->setValue(static_cast<int>(config.receiver.input.sampleRate));
    const auto setupDouble = [](QDoubleSpinBox *control, const char *name, double min, double max,
                                int decimals, double value) {
        control->setObjectName(QLatin1String(name));
        control->setDecimals(decimals);
        control->setRange(min, max);
        control->setValue(value);
    };
    const auto &decoder = config.receiver.decoder;
    setupDouble(m_baud, "rttyBaud", 30, 100, 6, decoder.baud);
    setupDouble(m_mark, "rttyMark", 0.000001, 96000, 6, decoder.markHz);
    setupDouble(m_shift, "rttyShift", 0.000001, 96000, 6, decoder.shiftHz);
    setupDouble(m_afcRange, "rttyAfcRange", 0, 96000, 6, decoder.afcRangeHz);
    setupDouble(m_squelch, "rttySquelch", 0, 1, 6, decoder.squelch);
    m_reverse->setObjectName(QStringLiteral("rttyReverse"));
    m_afc->setObjectName(QStringLiteral("rttyAfc"));
    m_atc->setObjectName(QStringLiteral("rttyAtc"));
    m_usos->setObjectName(QStringLiteral("rttyUsos"));
    m_reverse->setChecked(decoder.reverse);
    m_afc->setChecked(decoder.afc);
    m_atc->setChecked(decoder.atc);
    m_usos->setChecked(decoder.unshiftOnSpace);
    form->addRow(tr("Decoder engine"), m_engine);
    form->addRow(tr("Additional decoder engines"), additional);
    form->addRow(tr("Input device"), m_device);
    form->addRow(tr("Input channel (1-based)"), m_channel);
    form->addRow(tr("Sample rate"), m_sampleRate);
    form->addRow(tr("Baud"), m_baud);
    form->addRow(tr("Mark frequency (Hz)"), m_mark);
    form->addRow(tr("Shift (Hz)"), m_shift);
    form->addRow(tr("AFC range (Hz)"), m_afcRange);
    form->addRow(tr("Squelch (0–1)"), m_squelch);
    form->addRow(tr("Reverse"), m_reverse);
    form->addRow(tr("AFC"), m_afc);
    form->addRow(tr("ATC"), m_atc);
    form->addRow(tr("Unshift on space"), m_usos);
    layout->addLayout(form);
    m_error->setObjectName(QStringLiteral("rttySettingsError"));
    m_error->setWordWrap(true);
    m_error->setText(settingsError);
    layout->addWidget(m_error);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &NativeRttyDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    auto devices = std::make_shared<Devices>();
    auto *thread = QThread::create([devices, enumerate = std::move(enumerate)] {
        devices->devices = enumerate(devices->error);
    });
    connect(thread, &QThread::finished, this, [this, devices, settingsError] {
        m_enumerating = false;
        m_device->clear();
        m_device->addItem(tr("System default"), deviceData(-1, {}, {}, 0, true));
        int selected = m_config.receiver.input.deviceIndex == -1 ? 0 : -1;
        for (const auto &device : devices->devices) {
            const auto matches = std::count_if(devices->devices.begin(), devices->devices.end(),
                [&](const RttyInputDevice &other) {
                    return other.name == device.name && other.hostApi == device.hostApi;
                });
            const QString name = QString::fromStdString(device.name);
            const QString host = QString::fromStdString(device.hostApi);
            m_device->addItem(QStringLiteral("%1 — %2 [%3]").arg(host, name).arg(device.index),
                              deviceData(device.index, name, host, device.inputChannels, matches == 1));
            if (device.index == m_config.receiver.input.deviceIndex
                && device.name == m_config.receiver.input.deviceName
                && device.hostApi == m_config.receiver.input.hostApi) {
                selected = m_device->count() - 1;
            }
        }
        if (selected < 0) {
            m_device->addItem(tr("Previously selected input is unavailable; select a device"),
                              deviceData(-1, {}, {}, 0, false));
            selected = m_device->count() - 1;
        }
        m_device->setCurrentIndex(selected);
        m_device->setEnabled(true);
        QString message = settingsError;
        if (!devices->error.empty()) {
            if (!message.isEmpty()) message += QLatin1Char('\n');
            message += tr("Audio device enumeration failed: %1")
                           .arg(QString::fromStdString(devices->error));
        }
        m_error->setText(message);
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit,
            thread, [thread] { thread->wait(); });
    thread->start();
}

RttyDecoderConfig NativeRttyDialog::commonDecoderConfig() const
{
    RttyDecoderConfig decoder;
    decoder.baud = m_baud->value();
    decoder.markHz = m_mark->value();
    decoder.shiftHz = m_shift->value();
    decoder.afcRangeHz = m_afcRange->value();
    decoder.squelch = static_cast<float>(m_squelch->value());
    decoder.reverse = m_reverse->isChecked();
    decoder.afc = m_afc->isChecked();
    decoder.atc = m_atc->isChecked();
    decoder.unshiftOnSpace = m_usos->isChecked();
    return decoder;
}

void NativeRttyDialog::configureAdditionalDecoder(RttyDecoderEngine engine)
{
    auto &profiles = m_config.receiver.additionalDecoderConfigs;
    const auto existing = std::find_if(profiles.begin(), profiles.end(),
        [engine](const RttyDecoderConfig &profile) { return profile.engine == engine; });
    const bool customized = existing != profiles.end();
    const auto initial = customized ? *existing : commonDecoderConfig();
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("rttyDecoderProfileDialog"));
    dialog.setWindowTitle(tr("Decoder settings: %1").arg(additionalRttyEngineLabel(engine)));
    auto *layout = new QVBoxLayout(&dialog);
    auto *shared = new QCheckBox(tr("Use shared decoder settings"), &dialog);
    shared->setObjectName(QStringLiteral("rttyProfileShared"));
    shared->setChecked(!customized);
    layout->addWidget(shared);
    auto *settings = new QWidget(&dialog);
    auto *form = new QFormLayout(settings);
    auto *baud = new QDoubleSpinBox(settings);
    auto *mark = new QDoubleSpinBox(settings);
    auto *shift = new QDoubleSpinBox(settings);
    auto *afcRange = new QDoubleSpinBox(settings);
    auto *squelch = new QDoubleSpinBox(settings);
    const auto setup = [](QDoubleSpinBox *control, const char *name, double min, double max,
                          double value) {
        control->setObjectName(QLatin1String(name));
        control->setDecimals(6);
        control->setRange(min, max);
        control->setValue(value);
    };
    setup(baud, "rttyProfileBaud", 30, 100, initial.baud);
    setup(mark, "rttyProfileMark", 0.000001, 96000, initial.markHz);
    setup(shift, "rttyProfileShift", 0.000001, 96000, initial.shiftHz);
    setup(afcRange, "rttyProfileAfcRange", 0, 96000, initial.afcRangeHz);
    setup(squelch, "rttyProfileSquelch", 0, 1, initial.squelch);
    auto *reverse = new QCheckBox(settings);
    auto *afc = new QCheckBox(settings);
    auto *atc = new QCheckBox(settings);
    auto *usos = new QCheckBox(settings);
    reverse->setChecked(initial.reverse);
    afc->setChecked(initial.afc);
    atc->setChecked(initial.atc);
    usos->setChecked(initial.unshiftOnSpace);
    form->addRow(tr("Baud"), baud);
    form->addRow(tr("Mark frequency (Hz)"), mark);
    form->addRow(tr("Shift (Hz)"), shift);
    form->addRow(tr("AFC range (Hz)"), afcRange);
    form->addRow(tr("Squelch (0–1)"), squelch);
    form->addRow(tr("Reverse"), reverse);
    form->addRow(tr("AFC"), afc);
    form->addRow(tr("ATC"), atc);
    form->addRow(tr("Unshift on space"), usos);
    settings->setEnabled(customized);
    connect(shared, &QCheckBox::toggled, settings, [settings](bool checked) {
        settings->setEnabled(!checked);
    });
    layout->addWidget(settings);
    auto *notice = new QLabel(tr("All decoders share the audio input and sample rate. "
                                 "Some engines ignore AFC or ATC."), &dialog);
    notice->setWordWrap(true);
    layout->addWidget(notice);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted) return;
    if (existing != profiles.end()) profiles.erase(existing);
    if (!shared->isChecked()) {
        RttyDecoderConfig profile;
        profile.engine = engine;
        profile.baud = baud->value();
        profile.markHz = mark->value();
        profile.shiftHz = shift->value();
        profile.afcRangeHz = afcRange->value();
        profile.squelch = static_cast<float>(squelch->value());
        profile.reverse = reverse->isChecked();
        profile.afc = afc->isChecked();
        profile.atc = atc->isChecked();
        profile.unshiftOnSpace = usos->isChecked();
        profiles.push_back(profile);
    }
}

void NativeRttyDialog::accept()
{
    if (m_enumerating) {
        m_error->setText(tr("Wait for audio device enumeration."));
        return;
    }
    const QVariantMap device = m_device->currentData().toMap();
    if (!device.value(QStringLiteral("valid")).toBool()) {
        m_error->setText(tr("Select an available, uniquely named audio input."));
        return;
    }
    const int channel = m_channel->value() - 1;
    const int index = device.value(QStringLiteral("index")).toInt();
    if (index >= 0 && channel >= device.value(QStringLiteral("channels")).toInt()) {
        m_error->setText(tr("The selected input channel is unavailable."));
        return;
    }
    NativeRttySettings result;
    result.engine = m_engine->currentData().toString();
    result.receiver.additionalDecoderConfigs = m_config.receiver.additionalDecoderConfigs;
    for (const auto &[engine, check] : m_additionalEngines) {
        if (check->isChecked()) result.receiver.additionalEngines.push_back(engine);
    }
    auto &input = result.receiver.input;
    input.deviceIndex = index;
    input.deviceName = device.value(QStringLiteral("name")).toString().toStdString();
    input.hostApi = device.value(QStringLiteral("host")).toString().toStdString();
    input.channel = channel;
    input.sampleRate = m_sampleRate->value();
    result.receiver.decoder = commonDecoderConfig();
    QString error;
    if (!validateNativeRttySettings(result, error)) {
        m_error->setText(error);
        return;
    }
    m_config = std::move(result);
    QDialog::accept();
}

} // namespace logger
