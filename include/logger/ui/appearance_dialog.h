// SPDX-License-Identifier: GPL-3.0-only
/*
 * Copyright (C) 2026 Marcin SP6MI.
 */

#pragma once

#include "logger/ui/appearance_settings.h"

#include <QDialog>

class QDialogButtonBox;
class QGroupBox;
class QLabel;
class QListWidget;
class QPlainTextEdit;
class QScrollArea;

namespace logger {

class MainWindow;

class AppearanceDialog final : public QDialog {
    Q_OBJECT

public:
    explicit AppearanceDialog(MainWindow &window, const QString &panelId = {},
                              QWidget *parent = nullptr);
    void selectPanel(const QString &panelId);
    void accept() override;
    void reject() override;

protected:
    void changeEvent(QEvent *event) override;

private:
    void rebuildPanelList();
    void rebuildControls();
    void preview();
    bool save();
    void showError(const QString &error);
    void updateMessages();
    void prunePanel();
    QString currentPanelId() const;
    QString fontRoleName(const QString &role) const;
    const AppearancePanel &currentPanel() const;

    MainWindow &m_window;
    AppearanceOverrides m_committed;
    AppearanceOverrides m_draft;
    QMap<QString, QString> m_invalidColors;
    QListWidget *m_panels = nullptr;
    QScrollArea *m_scroll = nullptr;
    QGroupBox *m_advanced = nullptr;
    QPlainTextEdit *m_warning = nullptr;
    QLabel *m_error = nullptr;
    QDialogButtonBox *m_buttons = nullptr;
    int m_currentRow = 0;
};

} // namespace logger
