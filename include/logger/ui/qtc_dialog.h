// SPDX-License-Identifier: GPL-3.0-only
/*
 * Copyright (C) 2026 Marcin SP6MI.
 */

#pragma once

#include "logger/domain/types.h"

#include <QDialog>
#include <QVector>

class QComboBox;
class QSpinBox;
class QTableWidget;
class QTextEdit;
class QPushButton;

namespace logger {

class QtcDialog final : public QDialog {
public:
    explicit QtcDialog(const QVector<Qso> &qsos, QWidget *parent = nullptr);
    QtcDialog(const QVector<Qso> &qsos, QtcDirection direction,
              QWidget *parent = nullptr);

    const Qso *partnerQso() const;
    bool transfer(QtcTransfer *result, QString *error = nullptr) const;

private:
    QVector<Qso> m_qsos;
    QComboBox *m_partner = nullptr;
    QComboBox *m_direction = nullptr;
    QSpinBox *m_groupNumber = nullptr;
    QTableWidget *m_messages = nullptr;
    QTextEdit *m_macroPreview = nullptr;
};

} // namespace logger
