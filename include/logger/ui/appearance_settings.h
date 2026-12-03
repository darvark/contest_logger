// SPDX-License-Identifier: GPL-3.0-only
/*
 * Copyright (C) 2026 Marcin SP6MI.
 */

#pragma once

#include "logger/ui/appearance_panel.h"

#include <QStringList>
#include <QVector>

class QSettings;

namespace logger {

struct PanelAppearanceOverrides {
    QMap<QString, QColor> colors;
    QMap<QString, int> fontPointSizes;

    bool operator==(const PanelAppearanceOverrides &) const = default;
};

using AppearanceOverrides = QMap<QString, PanelAppearanceOverrides>;

struct ResolvedPanelAppearance {
    QMap<QString, QColor> colors;
    QMap<QString, QFont> fonts;
};

// Pass QSettings at its root group. Invalid entries are omitted with diagnostics;
// an I/O failure returns false and leaves the output overrides unchanged.
bool loadAppearanceSettings(QSettings &settings, const QVector<AppearancePanel> &panels,
                            AppearanceOverrides &overrides, QStringList &diagnostics,
                            QString &error);
bool saveAppearanceSettings(QSettings &settings, const QVector<AppearancePanel> &panels,
                            const AppearanceOverrides &overrides, QString &error);
bool resolvePanelAppearance(const AppearancePanel &panel,
                            const PanelAppearanceOverrides &overrides,
                            ResolvedPanelAppearance &resolved, QString &error);

// Colors must be valid; backdrop is the opaque surface behind the panel.
double appearanceContrastRatio(const QColor &foreground, const QColor &background,
                               const QColor &backdrop);
QStringList appearanceContrastWarnings(const AppearancePanel &panel,
                                       const ResolvedPanelAppearance &resolved,
                                       const QColor &backdrop);

} // namespace logger
