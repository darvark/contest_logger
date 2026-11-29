#include "logger/network/online_scoreboard.h"

#include "logger/contest/contest_engine.h"

#include <QCoreApplication>
#include <QRegularExpression>
#include <QSet>
#include <QXmlStreamWriter>

namespace logger {
namespace {

void setError(QString *error, const QString &message)
{
    if (error != nullptr) {
        *error = message;
    }
}

QString wireMode(const QString &mode)
{
    const QString value = mode.trimmed().toUpper();
    if (value == QStringLiteral("SSB") || value == QStringLiteral("USB")
        || value == QStringLiteral("LSB") || value == QStringLiteral("PH")) {
        return QStringLiteral("PH");
    }
    return value == QStringLiteral("CW") ? value : QString();
}

QString wireBand(const QString &band)
{
    const QString value = band.trimmed().toLower();
    static const QSet<QString> bands{QStringLiteral("160m"), QStringLiteral("80m"),
        QStringLiteral("40m"), QStringLiteral("20m"), QStringLiteral("15m"),
        QStringLiteral("10m")};
    return bands.contains(value) ? value.left(value.size() - 1) : QString();
}

} // namespace

std::optional<OnlineScoreSnapshot> OnlineScoreboard::snapshot(
    const ContestDefinition &definition, const Contest &contest,
    const Station &station, const ContestScore &score,
    const QDateTime &timestamp, QString *error)
{
    setError(error, QString());
    OnlineScoreSnapshot result;
    const QString id = definition.id.trimmed().toLower();
    const bool cqww = id == QStringLiteral("cqww-cw")
        || id == QStringLiteral("cqww-ssb");
    const bool cqwpx = id == QStringLiteral("cqwpx-cw")
        || id == QStringLiteral("cqwpx-ssb");
    if (cqww) {
        result.contestId = id.endsWith(QStringLiteral("-cw"))
            ? QStringLiteral("CQ-WW-CW") : QStringLiteral("CQ-WW-SSB");
        result.multiplierTypes[QStringLiteral("exchange")][QStringLiteral("zone")]
            = QStringLiteral("zone");
        result.multiplierTypes[QStringLiteral("dxcc")][QString()]
            = QStringLiteral("country");
    } else if (cqwpx) {
        result.contestId = id.endsWith(QStringLiteral("-cw"))
            ? QStringLiteral("CQ-WPX-CW") : QStringLiteral("CQ-WPX-SSB");
        result.multiplierTypes[QStringLiteral("prefix")][QString()]
            = QStringLiteral("wpxprefix");
    } else {
        setError(error, QCoreApplication::translate("logger::OnlineScoreboard",
             "Contest is not supported by the online scoreboard."));
        return std::nullopt;
    }
    if (definition.cabrilloContest.compare(result.contestId, Qt::CaseInsensitive) != 0
        || definition.multipliers.size() != (cqww ? 2 : 1)) {
        setError(error, QCoreApplication::translate("logger::OnlineScoreboard",
             "Contest definition does not match the scoreboard mapping."));
        return std::nullopt;
    }
    QSet<QString> mapped;
    for (const MultiplierDefinition &multiplier : definition.multipliers) {
        const QString type = multiplier.type.trimmed().toLower();
        const QString field = multiplier.field.trimmed().toLower();
        const QString wireType = result.multiplierTypes.value(type).value(field);
        if (type != multiplier.type || field != multiplier.field
            || wireType.isEmpty() || mapped.contains(wireType)
            || multiplier.perBand != cqww || multiplier.perMode
            || !multiplier.excludedValues.isEmpty() || !multiplier.when.isEmpty()) {
            setError(error, QCoreApplication::translate("logger::OnlineScoreboard",
                     "Contest multipliers do not match the scoreboard mapping."));
            return std::nullopt;
        }
        mapped.insert(wireType);
    }
    if (!score.unresolvedMultiplierKeys.isEmpty()) {
        setError(error, QCoreApplication::translate("logger::OnlineScoreboard",
             "Contest score has unresolved multipliers."));
        return std::nullopt;
    }
    result.callsign = (contest.stationCallsign.trimmed().isEmpty()
        ? station.callsign : contest.stationCallsign).trimmed().toUpper();
    if (!ContestEngine::isValidCallsign(result.callsign) || !timestamp.isValid()) {
        setError(error, QCoreApplication::translate("logger::OnlineScoreboard",
             "A valid station callsign and timestamp are required."));
        return std::nullopt;
    }
    QStringList operators = contest.properties.value(QStringLiteral("OPERATORS"))
        .toUpper().split(QRegularExpression(QStringLiteral("[,\\s]+")), Qt::SkipEmptyParts);
    for (const QString &operatorCall : operators) {
        if (!ContestEngine::isValidCallsign(operatorCall)) {
            setError(error, QCoreApplication::translate("logger::OnlineScoreboard",
                     "Operator list contains an invalid callsign."));
            return std::nullopt;
        }
    }
    result.operators = operators.join(QLatin1Char(','));
    if (result.operators.size() > 250) {
        setError(error, QCoreApplication::translate("logger::OnlineScoreboard",
             "Operator list is too long."));
        return std::nullopt;
    }
    result.club = contest.properties.value(QStringLiteral("CLUB")).trimmed();
    result.grid = station.grid.trimmed().toUpper();
    const QMap<QString, QString> categoryTags{
        {QStringLiteral("CATEGORY-POWER"), QStringLiteral("power")},
        {QStringLiteral("CATEGORY-ASSISTED"), QStringLiteral("assisted")},
        {QStringLiteral("CATEGORY-TRANSMITTER"), QStringLiteral("transmitter")},
        {QStringLiteral("CATEGORY-OPERATOR"), QStringLiteral("ops")},
        {QStringLiteral("CATEGORY-BAND"), QStringLiteral("bands")},
        {QStringLiteral("CATEGORY-MODE"), QStringLiteral("mode")},
        {QStringLiteral("CATEGORY-OVERLAY"), QStringLiteral("overlay")}};
    const QMap<QString, QSet<QString>> allowedCategories{
        {QStringLiteral("power"), {QStringLiteral("LOW"), QStringLiteral("HIGH"),
                                    QStringLiteral("QRP")}},
        {QStringLiteral("assisted"), {QStringLiteral("NON-ASSISTED"),
                                       QStringLiteral("ASSISTED")}},
        {QStringLiteral("transmitter"), {QStringLiteral("ONE"), QStringLiteral("TWO"),
                                          QStringLiteral("UNLIMITED")}},
        {QStringLiteral("ops"), {QStringLiteral("SINGLE-OP"), QStringLiteral("MULTI-OP"),
                                  QStringLiteral("MULTI-ONE"), QStringLiteral("MULTI-TWO"),
                                  QStringLiteral("MULTI-MULTI")}},
        {QStringLiteral("bands"), {QStringLiteral("ALL"), QStringLiteral("160M"),
                                    QStringLiteral("80M"), QStringLiteral("40M"),
                                    QStringLiteral("20M"), QStringLiteral("15M"),
                                    QStringLiteral("10M")}},
        {QStringLiteral("mode"), {QStringLiteral("MIXED"), QStringLiteral("CW"),
                                   QStringLiteral("PH"), QStringLiteral("RTTY"),
                                   QStringLiteral("PSK"), QStringLiteral("FT8"),
                                   QStringLiteral("FT4"), QStringLiteral("DIGI")}},
        {QStringLiteral("overlay"), {QStringLiteral("N/A"), QStringLiteral("TB-WIRES"),
                                      QStringLiteral("ROOKIE"), QStringLiteral("CLASSIC"),
                                      QStringLiteral("WIRE-ONLY")}}};
    for (auto tag = categoryTags.cbegin(); tag != categoryTags.cend(); ++tag) {
        QString value = contest.properties.value(tag.key()).trimmed().toUpper();
        if (tag.value() == QStringLiteral("mode") && value == QStringLiteral("SSB")) {
            value = QStringLiteral("PH");
        }
        if (!value.isEmpty()) {
            if (!allowedCategories.value(tag.value()).contains(value)) {
                setError(error, QCoreApplication::translate("logger::OnlineScoreboard",
                                    "Unsupported scoreboard category %1: %2")
                                    .arg(tag.key(), value));
                return std::nullopt;
            }
            result.categories.insert(tag.value(), value);
        }
    }
    for (auto band = score.perBandMode.cbegin(); band != score.perBandMode.cend(); ++band) {
        for (auto mode = band->cbegin(); mode != band->cend(); ++mode) {
            const QString expectedMode = id.endsWith(QStringLiteral("-cw"))
                ? QStringLiteral("CW") : QStringLiteral("PH");
            if (wireBand(band.key()).isEmpty() || wireMode(mode.key()) != expectedMode) {
                setError(error, QCoreApplication::translate("logger::OnlineScoreboard",
                         "Score contains an unsupported band or mode."));
                return std::nullopt;
            }
        }
    }
    result.timestampUtc = timestamp.toUTC();
    result.score = score;
    return result;
}

QByteArray OnlineScoreboard::toXml(const OnlineScoreSnapshot &snapshot,
                                   const QString &version)
{
    QByteArray xml;
    QXmlStreamWriter writer(&xml);
    writer.writeStartDocument();
    writer.writeStartElement(QStringLiteral("dynamicresults"));
    writer.writeTextElement(QStringLiteral("contest"), snapshot.contestId);
    writer.writeTextElement(QStringLiteral("call"), snapshot.callsign);
    if (!snapshot.operators.isEmpty()) {
        writer.writeTextElement(QStringLiteral("ops"), snapshot.operators);
    }
    writer.writeStartElement(QStringLiteral("class"));
    for (auto category = snapshot.categories.cbegin(); category != snapshot.categories.cend();
         ++category) {
        writer.writeAttribute(category.key(), category.value());
    }
    writer.writeEndElement();
    if (!snapshot.club.isEmpty()) {
        writer.writeTextElement(QStringLiteral("club"), snapshot.club);
    }
    writer.writeTextElement(QStringLiteral("soft"), QStringLiteral("Contest Logger"));
    writer.writeTextElement(QStringLiteral("version"), version);
    if (snapshot.grid.size() == 4 || snapshot.grid.size() == 6) {
        writer.writeStartElement(QStringLiteral("qth"));
        writer.writeTextElement(snapshot.grid.size() == 4 ? QStringLiteral("grid4")
                                                         : QStringLiteral("grid6"), snapshot.grid);
        writer.writeEndElement();
    }
    writer.writeStartElement(QStringLiteral("breakdown"));
    const auto value = [&writer](const QString &element, const QString &band,
                                 const QString &mode, int count,
                                 const QString &type = QString()) {
        writer.writeStartElement(element);
        writer.writeAttribute(QStringLiteral("band"), band);
        writer.writeAttribute(QStringLiteral("mode"), mode);
        if (!type.isEmpty()) {
            writer.writeAttribute(QStringLiteral("type"), type);
        }
        writer.writeCharacters(QString::number(count));
        writer.writeEndElement();
    };
    const auto multipliers = [&snapshot, &value](const auto &counts,
                                                  const QString &band,
                                                  const QString &mode) {
        for (auto type = snapshot.multiplierTypes.cbegin();
             type != snapshot.multiplierTypes.cend(); ++type) {
            for (auto field = type->cbegin(); field != type->cend(); ++field) {
                value(QStringLiteral("mult"), band, mode,
                      counts.value(type.key()).value(field.key()), field.value());
            }
        }
    };
    QMap<QString, QMap<QString, ContestBandScore>> breakdown;
    for (auto band = snapshot.score.perBandMode.cbegin();
         band != snapshot.score.perBandMode.cend(); ++band) {
        for (auto mode = band->cbegin(); mode != band->cend(); ++mode) {
            ContestBandScore &entry = breakdown[wireBand(band.key())][wireMode(mode.key())];
            entry.qsos += mode->qsos;
            entry.points += mode->points;
            for (auto type = mode->multiplierCountsByField.cbegin();
                 type != mode->multiplierCountsByField.cend(); ++type) {
                for (auto field = type->cbegin(); field != type->cend(); ++field) {
                    entry.multiplierCountsByField[type.key()][field.key()] += field.value();
                }
            }
        }
    }
    for (auto band = breakdown.cbegin(); band != breakdown.cend(); ++band) {
        for (auto mode = band->cbegin(); mode != band->cend(); ++mode) {
            value(QStringLiteral("qso"), band.key(), mode.key(), mode->qsos);
            multipliers(mode->multiplierCountsByField, band.key(), mode.key());
            value(QStringLiteral("point"), band.key(), mode.key(), mode->points);
        }
    }
    value(QStringLiteral("qso"), QStringLiteral("total"), QStringLiteral("ALL"),
          snapshot.score.totalQsos);
    multipliers(snapshot.score.multiplierCountsByField,
                QStringLiteral("total"), QStringLiteral("ALL"));
    value(QStringLiteral("point"), QStringLiteral("total"), QStringLiteral("ALL"),
          snapshot.score.totalPoints);
    writer.writeEndElement();
    writer.writeTextElement(QStringLiteral("score"), QString::number(snapshot.score.finalScore));
    writer.writeTextElement(QStringLiteral("timestamp"), snapshot.timestampUtc.toString(
        QStringLiteral("yyyy-MM-dd HH:mm:ss")));
    writer.writeEndElement();
    writer.writeEndDocument();
    return xml;
}

} // namespace logger