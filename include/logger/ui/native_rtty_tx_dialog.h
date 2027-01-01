// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "logger/ui/native_rtty_settings.h"

#include <QDialog>
#include <functional>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QSpinBox;

namespace logger {

class NativeRttyTxDialog final : public QDialog {
    Q_OBJECT
public:
    using Enumerate = std::function<std::vector<RttyOutputDevice>(std::string &)>;
    explicit NativeRttyTxDialog(const NativeRttyTxSettings &config, const QString &settingsError,
                                QWidget *parent = nullptr,
                                Enumerate enumerate = rttyOutputDevices);
    NativeRttyTxSettings config() const { return m_config; }

protected:
    void accept() override;

private:
    NativeRttyTxSettings m_config;
    QComboBox *m_device;
    QSpinBox *m_channel;
    QSpinBox *m_sampleRate;
    QDoubleSpinBox *m_baud;
    QDoubleSpinBox *m_mark;
    QDoubleSpinBox *m_shift;
    QComboBox *m_stopBits;
    QDoubleSpinBox *m_finalMark;
    QDoubleSpinBox *m_amplitude;
    QSpinBox *m_preamble;
    QCheckBox *m_reverse;
    QCheckBox *m_usos;
    QComboBox *m_variant;
    QComboBox *m_mode;
    QSpinBox *m_lead;
    QSpinBox *m_tail;
    QSpinBox *m_commandTimeout;
    QSpinBox *m_maxPtt;
    QLabel *m_error;
    QString m_enumerationError;
    bool m_enumerating = true;
};

class NativeRttyFskDialog final : public QDialog {
    Q_OBJECT
public:
    explicit NativeRttyFskDialog(const NativeRttyFskSettings &config,
                                  const QString &settingsError, QWidget *parent = nullptr);
    NativeRttyFskSettings config() const { return m_config; }

protected:
    void accept() override;

private:
    NativeRttyFskSettings m_config;
    QLineEdit *m_path;
    QComboBox *m_output;
    QCheckBox *m_markAsserted;
    QDoubleSpinBox *m_baud;
    QComboBox *m_stopBits;
    QSpinBox *m_preamble;
    QCheckBox *m_usos;
    QComboBox *m_variant;
    QComboBox *m_mode;
    QSpinBox *m_lateness;
    QSpinBox *m_lead;
    QSpinBox *m_tail;
    QSpinBox *m_commandTimeout;
    QSpinBox *m_maxPtt;
    QLabel *m_error;
};

} // namespace logger
