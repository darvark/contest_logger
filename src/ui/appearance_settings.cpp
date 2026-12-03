// SPDX-License-Identifier: GPL-3.0-only
/*
 * Copyright (C) 2026 Marcin SP6MI.
 */

#include "logger/ui/appearance_settings.h"

#include <QMetaType>
#include <QSettings>
#include <QVariant>

#include <algorithm>
#include <cmath>
#include <utility>

namespace logger {
namespace {

constexpr int minimumPointSize = 8;
constexpr int maximumPointSize = 32;

QColor compositeOnOpaqueSurface(const QColor &front, const QColor &back)
{
    const qreal alpha = front.alphaF();
    return QColor::fromRgbF(front.redF() * alpha + back.redF() * (1 - alpha),
                            front.greenF() * alpha + back.greenF() * (1 - alpha),
                            front.blueF() * alpha + back.blueF() * (1 - alpha));
}

QString fontKey(const QString &role)
{
    return role == QLatin1String("text") ? QStringLiteral("fontPointSize")
                                       : role + QStringLiteral("PointSize");
}

QString settingKey(const QString &panel, const QString &role)
{
    return QStringLiteral("ui/appearance/%1/%2").arg(panel, role);
}

QString invalidValue(const QString &key)
{
    return QCoreApplication::translate(
               "logger::AppearanceSettings", "Invalid appearance setting: %1.").arg(key);
}

QString unknownSetting(const QString &key)
{
    return QCoreApplication::translate(
               "logger::AppearanceSettings", "Unknown appearance setting: %1.").arg(key);
}

bool validPointSize(int size)
{
    return size >= minimumPointSize && size <= maximumPointSize;
}

bool readPointSize(const QVariant &value, int &size)
{
    switch (value.metaType().id()) {
    case QMetaType::Int:
    case QMetaType::UInt:
    case QMetaType::LongLong:
    case QMetaType::ULongLong:
    case QMetaType::QString:
        break;
    default:
        return false;
    }
    bool ok = false;
    const qlonglong parsed = value.toLongLong(&ok);
    if (!ok || parsed < minimumPointSize || parsed > maximumPointSize) {
        return false;
    }
    size = static_cast<int>(parsed);
    return true;
}

QColor readColor(const QVariant &value)
{
    if (value.metaType().id() == QMetaType::QColor) {
        return value.value<QColor>();
    }
    if (value.metaType().id() == QMetaType::QString) {
        return QColor(value.toString());
    }
    return {};
}

bool validatePanel(const AppearancePanel &panel, const PanelAppearanceOverrides &overrides,
                   QString &error)
{
    for (auto it = overrides.colors.cbegin(); it != overrides.colors.cend(); ++it) {
        const QString key = settingKey(panel.id, it.key());
        if (!panel.defaultColors.contains(it.key())) {
            error = unknownSetting(key);
            return false;
        }
        if (!it.value().isValid()) {
            error = invalidValue(key);
            return false;
        }
    }
    for (auto it = overrides.fontPointSizes.cbegin(); it != overrides.fontPointSizes.cend(); ++it) {
        const QString key = settingKey(panel.id, fontKey(it.key()));
        if (!panel.defaultFonts.contains(it.key())) {
            error = unknownSetting(key);
            return false;
        }
        if (!validPointSize(it.value())) {
            error = invalidValue(key);
            return false;
        }
    }
    return true;
}

bool checkSettings(QSettings &settings, QString &error)
{
    if (!settings.group().isEmpty()) {
        error = QCoreApplication::translate(
            "logger::AppearanceSettings", "Appearance settings require the root settings group.");
        return false;
    }
    settings.sync();
    if (settings.status() != QSettings::NoError) {
        error = QCoreApplication::translate(
                    "logger::AppearanceSettings", "Unable to access appearance settings in %1.")
                    .arg(settings.fileName());
        return false;
    }
    return true;
}

} // namespace

bool loadAppearanceSettings(QSettings &settings, const QVector<AppearancePanel> &panels,
                            AppearanceOverrides &overrides, QStringList &diagnostics,
                            QString &error)
{
    error.clear();
    diagnostics.clear();
    if (!checkSettings(settings, error)) {
        return false;
    }
    AppearanceOverrides loaded;
    settings.beginGroup(QStringLiteral("ui/appearance"));
    const QStringList keys = settings.allKeys();
    for (const QString &key : keys) {
        const qsizetype separator = key.indexOf(QLatin1Char('/'));
        const QString panelId = key.left(separator);
        const QString role = key.mid(separator + 1);
        const QString fullKey = QStringLiteral("ui/appearance/") + key;
        const auto panel = std::find_if(panels.cbegin(), panels.cend(),
                                       [&panelId](const AppearancePanel &entry) {
                                           return entry.id == panelId;
                                       });
        if (separator <= 0 || panel == panels.cend()) {
            diagnostics.append(unknownSetting(fullKey));
            continue;
        }
        const QVariant value = settings.value(key);
        if (panel->defaultColors.contains(role)) {
            const QColor color = readColor(value);
            if (!color.isValid()) {
                diagnostics.append(invalidValue(fullKey));
                continue;
            }
            loaded[panelId].colors.insert(role, color);
            continue;
        }
        const auto font = std::find_if(panel->defaultFonts.keyBegin(), panel->defaultFonts.keyEnd(),
                                       [&role](const QString &fontRole) {
                                           return fontKey(fontRole) == role;
                                       });
        if (font == panel->defaultFonts.keyEnd()) {
            diagnostics.append(unknownSetting(fullKey));
            continue;
        }
        int size = 0;
        if (!readPointSize(value, size)) {
            diagnostics.append(invalidValue(fullKey));
            continue;
        }
        loaded[panelId].fontPointSizes.insert(*font, size);
    }
    settings.endGroup();
    if (settings.status() != QSettings::NoError) {
        error = QCoreApplication::translate(
                    "logger::AppearanceSettings", "Unable to read appearance settings from %1.")
                    .arg(settings.fileName());
        return false;
    }
    overrides = std::move(loaded);
    return true;
}

bool saveAppearanceSettings(QSettings &settings, const QVector<AppearancePanel> &panels,
                            const AppearanceOverrides &overrides, QString &error)
{
    error.clear();
    for (auto it = overrides.cbegin(); it != overrides.cend(); ++it) {
        const auto panel = std::find_if(panels.cbegin(), panels.cend(),
                                       [&it](const AppearancePanel &entry) {
                                           return entry.id == it.key();
                                       });
        if (panel == panels.cend()) {
            error = unknownSetting(QStringLiteral("ui/appearance/") + it.key());
            return false;
        }
        if (!validatePanel(*panel, it.value(), error)) {
            return false;
        }
    }
    if (!checkSettings(settings, error)) {
        return false;
    }
    settings.remove(QStringLiteral("ui/appearance"));
    for (auto panel = overrides.cbegin(); panel != overrides.cend(); ++panel) {
        for (auto it = panel->colors.cbegin(); it != panel->colors.cend(); ++it) {
            settings.setValue(settingKey(panel.key(), it.key()), it.value().name(QColor::HexArgb));
        }
        for (auto it = panel->fontPointSizes.cbegin(); it != panel->fontPointSizes.cend(); ++it) {
            settings.setValue(settingKey(panel.key(), fontKey(it.key())), it.value());
        }
    }
    settings.sync();
    if (settings.status() != QSettings::NoError) {
        error = QCoreApplication::translate(
                    "logger::AppearanceSettings", "Unable to save appearance settings to %1.")
                    .arg(settings.fileName());
        return false;
    }
    return true;
}

bool resolvePanelAppearance(const AppearancePanel &panel,
                            const PanelAppearanceOverrides &overrides,
                            ResolvedPanelAppearance &resolved, QString &error)
{
    error.clear();
    if (!validatePanel(panel, overrides, error)) {
        return false;
    }
    ResolvedPanelAppearance result{panel.defaultColors, panel.defaultFonts};
    // Related display roles follow an explicitly changed base, unless overridden.
    const auto inheritColor = [&](const QString &base, const QString &role) {
        if (overrides.colors.contains(base) && result.colors.contains(role)
            && !overrides.colors.contains(role)) {
            result.colors[role] = overrides.colors.value(base);
        }
    };
    if (panel.defaultColors.contains(QStringLiteral("headerBackground"))
        && panel.defaultColors.value(QStringLiteral("headerBackground"))
            == panel.defaultColors.value(QStringLiteral("background"))) {
        inheritColor(QStringLiteral("background"), QStringLiteral("headerBackground"));
    }
    for (const auto &role : {QStringLiteral("axisBackground"), QStringLiteral("chartBackground")}) {
        inheritColor(QStringLiteral("background"), role);
    }
    for (const auto &role : {QStringLiteral("detailForeground"), QStringLiteral("axisForeground"),
                              QStringLiteral("chartForeground")}) {
        inheritColor(QStringLiteral("foreground"), role);
    }
    const auto textSize = overrides.fontPointSizes.constFind(QStringLiteral("text"));
    if (textSize != overrides.fontPointSizes.cend()) {
        const QFont base = panel.defaultFonts.value(QStringLiteral("text"));
        for (auto it = result.fonts.begin(); it != result.fonts.end(); ++it) {
            if (!overrides.fontPointSizes.contains(it.key())
                && (it->pointSizeF() == base.pointSizeF()
                    || it.key() == QLatin1String("invalid")
                    || it.key() == QLatin1String("axis")
                    || it.key() == QLatin1String("chart"))) {
                it->setPointSize(textSize.value());
            }
        }
    }
    for (auto it = overrides.colors.cbegin(); it != overrides.colors.cend(); ++it) {
        result.colors.insert(it.key(), it.value());
    }
    for (auto it = overrides.fontPointSizes.cbegin(); it != overrides.fontPointSizes.cend(); ++it) {
        result.fonts[it.key()].setPointSize(it.value());
    }
    resolved = std::move(result);
    return true;
}

double appearanceContrastRatio(const QColor &foreground, const QColor &background,
                               const QColor &backdrop)
{
    Q_ASSERT(foreground.isValid() && background.isValid()
             && backdrop.isValid() && backdrop.alpha() == 255);
    const auto luminance = [](const QColor &color) {
        const auto linear = [](double component) {
            return component <= 0.04045 ? component / 12.92
                                        : std::pow((component + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF())
            + 0.0722 * linear(color.blueF());
    };
    const QColor effectiveBackground = compositeOnOpaqueSurface(background, backdrop);
    const double bg = luminance(effectiveBackground);
    const double fg = luminance(compositeOnOpaqueSurface(foreground, effectiveBackground));
    return (qMax(fg, bg) + 0.05) / (qMin(fg, bg) + 0.05);
}

QStringList appearanceContrastWarnings(const AppearancePanel &panel,
                                       const ResolvedPanelAppearance &resolved,
                                       const QColor &backdrop)
{
    const std::pair<const char *, const char *> pairs[] = {
        {"foreground", "background"},
        {"inputForeground", "inputBackground"},
        {"inputForeground", "focusBackground"},
        {"sentForeground", "sentBackground"},
        {"selectionForeground", "selectionBackground"},
        {"detailForeground", "background"},
        {"axisForeground", "axisBackground"},
        {"chartForeground", "chartBackground"}
    };
    const auto roles = panel.colorRoles();
    const auto roleName = [&roles](const QString &id) {
        const auto role = std::find_if(roles.cbegin(), roles.cend(),
                                      [&id](const auto &entry) { return entry.id == id; });
        Q_ASSERT(role != roles.cend());
        return role->displayName();
    };
    QStringList warnings;
    const QColor panelSurface =
        compositeOnOpaqueSurface(resolved.colors.value(QStringLiteral("background")), backdrop);
    for (const auto &[foregroundId, backgroundId] : pairs) {
        const QString foreground = QString::fromLatin1(foregroundId);
        const QString background = QString::fromLatin1(backgroundId);
        if (!resolved.colors.contains(foreground) || !resolved.colors.contains(background)
            || (resolved.colors.value(foreground) == panel.defaultColors.value(foreground)
                && resolved.colors.value(background) == panel.defaultColors.value(background))) {
            continue;
        }
        const double ratio = appearanceContrastRatio(
            resolved.colors.value(foreground), resolved.colors.value(background),
            background == QLatin1String("background") ? backdrop : panelSurface);
        if (ratio < 4.5) {
            warnings.append(QCoreApplication::translate(
                "logger::AppearanceSettings",
                "%1: low contrast for %2 on %3 (%4:1; recommended at least 4.5:1).")
                .arg(panel.displayName(), roleName(foreground), roleName(background),
                     QString::number(ratio, 'f', 2)));
        }
    }
    return warnings;
}

} // namespace logger
