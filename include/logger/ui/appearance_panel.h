// SPDX-License-Identifier: GPL-3.0-only
/*
 * Copyright (C) 2026 Marcin SP6MI.
 */

#pragma once

#include <QColor>
#include <QCoreApplication>
#include <QFont>
#include <QMap>
#include <QPointer>
#include <QString>
#include <QVector>
#include <QWidget>

namespace logger {

struct AppearanceColorRole {
    QString id;
    const char *nameSource = "";
    bool advanced = true;

    QString displayName() const
    {
        return QCoreApplication::translate("logger::AppearanceColorRole", nameSource);
    }
};

struct AppearancePanel {
    QString id;
    const char *nameSource = "";
    QPointer<QWidget> widget;
    QMap<QString, QColor> defaultColors;
    QMap<QString, QFont> defaultFonts;

    QVector<AppearanceColorRole> colorRoles() const;

    QString displayName() const
    {
        return QCoreApplication::translate("logger::AppearancePanel", nameSource);
    }
};

} // namespace logger
