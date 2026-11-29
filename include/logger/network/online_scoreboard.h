#pragma once

#include "logger/domain/contest_definition.h"

#include <optional>

namespace logger {

struct OnlineScoreSnapshot {
    QString contestId;
    QString callsign;
    QString operators;
    QString club;
    QString grid;
    QMap<QString, QString> categories;
    QDateTime timestampUtc;
    ContestScore score;
    QMap<QString, QMap<QString, QString>> multiplierTypes;
};

class OnlineScoreboard final {
public:
    static std::optional<OnlineScoreSnapshot> snapshot(
        const ContestDefinition &definition, const Contest &contest,
        const Station &station, const ContestScore &score,
        const QDateTime &timestamp, QString *error = nullptr);
    static QByteArray toXml(const OnlineScoreSnapshot &snapshot,
                            const QString &version);
};

} // namespace logger