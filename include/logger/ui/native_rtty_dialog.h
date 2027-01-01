// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "logger/ui/native_rtty_settings.h"

#include <QDialog>
#include <functional>
#include <utility>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QSpinBox;

namespace logger {

class NativeRttyDialog final : public QDialog {
    Q_OBJECT
public:
    using Enumerate = std::function<std::vector<RttyInputDevice>(std::string &)>;
    explicit NativeRttyDialog(const NativeRttySettings &config, const QString &settingsError,
                              QWidget *parent = nullptr,
                              Enumerate enumerate = rttyInputDevices);
    NativeRttySettings config() const { return m_config; }

protected:
    void accept() override;

private:
    RttyDecoderConfig commonDecoderConfig() const;
    void configureAdditionalDecoder(RttyDecoderEngine engine);

    NativeRttySettings m_config;
    QComboBox *m_engine;
    std::vector<std::pair<RttyDecoderEngine, QCheckBox *>> m_additionalEngines;
    QComboBox *m_device;
    QSpinBox *m_channel;
    QSpinBox *m_sampleRate;
    QDoubleSpinBox *m_baud;
    QDoubleSpinBox *m_mark;
    QDoubleSpinBox *m_shift;
    QDoubleSpinBox *m_afcRange;
    QDoubleSpinBox *m_squelch;
    QCheckBox *m_reverse;
    QCheckBox *m_afc;
    QCheckBox *m_atc;
    QCheckBox *m_usos;
    QLabel *m_error;
    bool m_enumerating = true;
};

} // namespace logger
