// SPDX-License-Identifier: GPL-3.0-only
/*
 * Copyright (C) 2026 Marcin SP6MI.
 */

#pragma once

#include "logger/radio/otrsp_service.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QGroupBox;
class QLabel;
class QLineEdit;
class QSpinBox;

namespace logger {

class OtrspConfigDialog final : public QDialog {
public:
    enum class Action {
        Save,
        Connect,
        Disconnect
    };

    explicit OtrspConfigDialog(const OtrspConfig &config, QWidget *parent = nullptr);

    bool config(OtrspConfig *config, QString *error) const;
    Action action() const;

private:
    void updateTransportFields();
    void runTest();
    void acceptAction(Action action);
    bool parseAuxiliaryMap(const QString &text, QMap<QString, int> *values,
                           QString *error) const;
    void showResult(const QString &text, bool success);

    QCheckBox *m_enabled = nullptr;
    QComboBox *m_transport = nullptr;
    QLineEdit *m_serialPort = nullptr;
    QLineEdit *m_host = nullptr;
    QSpinBox *m_port = nullptr;
    QSpinBox *m_timeout = nullptr;
    QCheckBox *m_verifyTransmitFocus = nullptr;
    QCheckBox *m_autoConnect = nullptr;
    QComboBox *m_receiveMode = nullptr;
    QSpinBox *m_auxiliaryPortA = nullptr;
    QSpinBox *m_auxiliaryPortB = nullptr;
    QLineEdit *m_auxiliaryMapA = nullptr;
    QLineEdit *m_auxiliaryMapB = nullptr;
    QGroupBox *m_serialGroup = nullptr;
    QGroupBox *m_tcpGroup = nullptr;
    QLabel *m_result = nullptr;
    Action m_action = Action::Save;
};

} // namespace logger
