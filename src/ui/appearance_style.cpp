// SPDX-License-Identifier: GPL-3.0-only
/*
 * Copyright (C) 2026 Marcin SP6MI.
 */

#include "logger/ui/appearance_style.h"

#include <initializer_list>
#include <utility>

namespace logger {

QString panelAppearanceStyleSheet(const AppearancePanel &panel,
                                   const ResolvedPanelAppearance &appearance)
{
    const QString scope = QStringLiteral("*[appearancePanelId=\"%1\"]").arg(panel.id);
    QString result;
    const auto rule = [&](const QString &selector,
                          std::initializer_list<std::pair<const char *, const char *>> properties) {
        QString declarations;
        for (const auto &[property, role] : properties) {
            const auto color = appearance.colors.constFind(QString::fromLatin1(role));
            if (color == appearance.colors.cend()) {
                continue;
            }
            declarations += QStringLiteral("%1: rgba(%2,%3,%4,%5);")
                                .arg(QString::fromLatin1(property))
                                .arg(color->red()).arg(color->green())
                                .arg(color->blue()).arg(color->alpha());
        }
        if (!declarations.isEmpty()) {
            result += selector + QStringLiteral(" {") + declarations + QStringLiteral("}\n");
        }
    };
    rule(scope, {{"background-color", "background"}, {"color", "foreground"},
                 {"selection-background-color", "selectionBackground"},
                 {"selection-color", "selectionForeground"}});
    rule(scope + QStringLiteral(" QAbstractItemView, ") + scope + QStringLiteral(" QScrollArea"),
         {{"background-color", "background"}, {"color", "foreground"},
          {"selection-background-color", "selectionBackground"},
          {"selection-color", "selectionForeground"}});
    rule(scope + QStringLiteral(" QLabel"), {{"color", "foreground"}});
    rule(scope + QStringLiteral(" QHeaderView, ") + scope + QStringLiteral(" QHeaderView::section"),
         {{"background-color", "headerBackground"}, {"color", "headerForeground"}});
    rule(scope + QStringLiteral(" QTableCornerButton::section"),
         {{"background-color", "headerBackground"}});
    rule(scope + QStringLiteral("::item:selected, ")
             + scope + QStringLiteral(" QAbstractItemView::item:selected"),
         {{"background-color", "selectionBackground"}, {"color", "selectionForeground"}});

    if (panel.id == QLatin1String("entryA") || panel.id == QLatin1String("entryB")) {
        rule(scope, {{"border-color", "border"}});
        rule(scope + QStringLiteral("[active=\"true\"]"), {{"border-color", "activeBorder"}});
        rule(scope + QStringLiteral(" QLabel#entryHeader"),
             {{"background-color", "headerBackground"}, {"color", "headerForeground"}});
        rule(scope + QStringLiteral("[active=\"true\"] QLabel#entryHeader"),
             {{"background-color", "activeHeaderBackground"}});
        rule(scope + QStringLiteral(" QLabel#fieldCaption"), {{"color", "captionForeground"}});
        const QFont caption = appearance.fonts.value(QStringLiteral("caption"));
        if (caption.pointSizeF() > 0) {
            result += scope + QStringLiteral(" QLabel#fieldCaption {font-size: %1pt;}\n")
                                  .arg(caption.pointSizeF());
        }
        rule(scope + QStringLiteral(" QLineEdit, ") + scope + QStringLiteral(" QComboBox"),
             {{"background-color", "inputBackground"}, {"color", "inputForeground"},
              {"border-color", "inputBorder"}});
        rule(scope + QStringLiteral(" QLineEdit:focus"),
             {{"background-color", "focusBackground"}, {"border-color", "focusBorder"}});
        rule(scope + QStringLiteral(" QLineEdit[sentField=\"true\"]"),
             {{"background-color", "sentBackground"}, {"color", "sentForeground"}});
        rule(scope + QStringLiteral(" QLabel#dupeBadge[state=\"dupe\"]"),
             {{"background-color", "dupeBackground"}, {"color", "dupeForeground"}});
        rule(scope + QStringLiteral(" QLabel#dupeBadge[state=\"mult\"]"),
             {{"background-color", "multiplierBackground"}, {"color", "multiplierForeground"}});
        rule(scope + QStringLiteral(" QLabel#dupeBadge[state=\"ok\"]"),
             {{"background-color", "okBackground"}, {"color", "okForeground"}});
        rule(scope + QStringLiteral(" QLabel#callInfoA, ") + scope + QStringLiteral(" QLabel#callInfoB"),
             {{"color", "infoForeground"}});
    } else if (panel.id == QLatin1String("summary")) {
        rule(scope + QStringLiteral(" QLabel#finalScore"),
             {{"background-color", "resultBackground"}, {"color", "resultForeground"}});
    } else if (panel.id == QLatin1String("checkCall")) {
        rule(scope + QStringLiteral(" QLabel#checkCallTitle"),
             {{"background-color", "titleBackground"}, {"color", "titleForeground"}});
    } else if (panel.id == QLatin1String("contestInfo")) {
        rule(scope + QStringLiteral(" QLabel, ") + scope + QStringLiteral(" QScrollArea > QWidget"),
             {{"background-color", "background"}});
    } else if (panel.id == QLatin1String("cwInput")) {
        rule(scope + QStringLiteral(" QLineEdit"),
             {{"background-color", "inputBackground"}, {"color", "inputForeground"}});
        rule(scope + QStringLiteral(" QLabel#cwKeyerStatus[appearanceAlert=\"true\"]"),
             {{"color", "errorForeground"}});
    }
    return result;
}

} // namespace logger
