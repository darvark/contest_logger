// SPDX-License-Identifier: GPL-3.0-only
/*
 * Copyright (C) 2026 Marcin SP6MI.
 */

#include "logger/ui/appearance_panel.h"

namespace logger {

QVector<AppearanceColorRole> AppearancePanel::colorRoles() const
{
    static const AppearanceColorRole roles[] = {
        {QStringLiteral("background"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Background"), false},
        {QStringLiteral("foreground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Text"), false},
        {QStringLiteral("selectionBackground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Selection background")},
        {QStringLiteral("selectionForeground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Selected text")},
        {QStringLiteral("headerBackground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Header background")},
        {QStringLiteral("headerForeground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Header text")},
        {QStringLiteral("invalidForeground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Invalid QSO")},
        {QStringLiteral("multiplierForeground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Multiplier text")},
        {QStringLiteral("multiplierBackground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Multiplier background")},
        {QStringLiteral("dupeForeground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Duplicate text")},
        {QStringLiteral("dupeBackground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Duplicate background")},
        {QStringLiteral("workedForeground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Worked callsign text")},
        {QStringLiteral("workedBackground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Worked callsign background")},
        {QStringLiteral("currentForeground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Current band text")},
        {QStringLiteral("currentBackground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Current band background")},
        {QStringLiteral("activeHeaderBackground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Active header background")},
        {QStringLiteral("activeBorder"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Active panel border")},
        {QStringLiteral("border"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Border")},
        {QStringLiteral("inputBorder"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Input border")},
        {QStringLiteral("inputBackground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Input background")},
        {QStringLiteral("inputForeground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Input text")},
        {QStringLiteral("focusBackground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Focused input background")},
        {QStringLiteral("focusBorder"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Focused input border")},
        {QStringLiteral("sentBackground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Sent exchange background")},
        {QStringLiteral("sentForeground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Sent exchange text")},
        {QStringLiteral("captionForeground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Field captions")},
        {QStringLiteral("infoForeground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Callsign information")},
        {QStringLiteral("workedBandForeground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Worked current band")},
        {QStringLiteral("okForeground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "New callsign text")},
        {QStringLiteral("okBackground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "New callsign background")},
        {QStringLiteral("detailForeground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Spot details")},
        {QStringLiteral("newQsoForeground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "New QSO text")},
        {QStringLiteral("axisSelectedForeground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Selected axis spot")},
        {QStringLiteral("axisBackground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Frequency axis background")},
        {QStringLiteral("axisForeground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Frequency axis text")},
        {QStringLiteral("axisGrid"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Frequency axis grid")},
        {QStringLiteral("axisWorkedForeground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Worked axis spot")},
        {QStringLiteral("axisSpotForeground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Unworked axis spot")},
        {QStringLiteral("titleBackground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Title background")},
        {QStringLiteral("titleForeground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Title text")},
        {QStringLiteral("totalBackground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "TOTAL background")},
        {QStringLiteral("totalForeground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "TOTAL text")},
        {QStringLiteral("resultBackground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Final score background")},
        {QStringLiteral("resultForeground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Final score text")},
        {QStringLiteral("chartBackground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Chart background")},
        {QStringLiteral("chartForeground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Chart text")},
        {QStringLiteral("chartGrid"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Chart grid")},
        {QStringLiteral("chartBar"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Chart bars")},
        {QStringLiteral("callsignForeground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Cluster callsign text")},
        {QStringLiteral("ocean"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Ocean")},
        {QStringLiteral("land"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Land")},
        {QStringLiteral("coastline"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Coastlines")},
        {QStringLiteral("sun"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Sun")},
        {QStringLiteral("sunBorder"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Sun outline")},
        {QStringLiteral("home"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Home marker")},
        {QStringLiteral("target"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "DX marker")},
        {QStringLiteral("path"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "DX path")},
        {QStringLiteral("night"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Night overlay")},
        {QStringLiteral("grid"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Map grid")},
        {QStringLiteral("errorForeground"), QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Error text")}
    };
    QVector<AppearanceColorRole> result;
    for (const auto &role : roles) {
        if (defaultColors.contains(role.id)) {
            result.append(role);
            if (id == QLatin1String("checkCall")) {
                // Keep persisted IDs despite their historical, reversed meanings.
                if (role.id == QLatin1String("workedForeground")) {
                    result.last().nameSource =
                        QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "New multiplier text");
                } else if (role.id == QLatin1String("workedBackground")) {
                    result.last().nameSource =
                        QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "New multiplier background");
                } else if (role.id == QLatin1String("multiplierForeground")) {
                    result.last().nameSource =
                        QT_TRANSLATE_NOOP("logger::AppearanceColorRole", "Worked callsign text");
                }
            }
        }
    }
    Q_ASSERT_X(result.size() == defaultColors.size(), Q_FUNC_INFO, qPrintable(id));
    return result;
}

} // namespace logger
