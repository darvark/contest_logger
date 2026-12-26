// SPDX-License-Identifier: GPL-3.0-only
/*
 * Copyright (C) 2026 Marcin SP6MI.
 */

#include "logger/contest/contest_definition_loader.h"
#include "logger/contest/contest_engine.h"
#include "logger/network/online_scoreboard.h"

#include <QXmlStreamReader>

#include <QtTest>

#include <algorithm>
#include <QDir>
#include <QRegularExpression>
#include <QSet>
#include <utility>

namespace {

const QString SerialContestYaml = QStringLiteral(R"yaml(
schema_version: 1
id: test-serial
name: Test Serial Contest
description: Unit-test contest definition.
bands: [20m, 40m]
modes: [CW]
exchange:
  sent:
    - name: report
      type: rst
      default: "599"
    - name: serial
      type: serial
      generated: true
      width: 3
  received:
    - name: report
      type: rst
    - name: serial
      type: integer
      min: 1
      max: 999
scoring:
  qso_points: 2
  serial_start: 7
  multipliers:
    - type: prefix
      per_band: false
dupe_key: [callsign, band, mode]
)yaml");

const QString GridContestYaml = QStringLiteral(R"yaml(
schema_version: 1
id: test-grid
name: Test Grid Contest
bands: [20m]
modes: [CW, SSB]
exchange:
  sent:
    - name: report
      type: rst
      default: "599"
  received:
    - name: grid
      type: grid
scoring:
  qso_points: 3
  multipliers:
    - type: exchange
      field: grid
      per_band: true
    - type: prefix
      per_band: false
)yaml");

logger::ContestDefinition loadDefinition(const QString &yaml)
{
    logger::ContestDefinition definition;
    QString error;
    const logger::ContestDefinitionLoader loader;
    if (!loader.loadText(yaml, QStringLiteral("test.yaml"), definition, &error)) {
        qFatal("Could not load test definition: %s", qPrintable(error));
    }
    return definition;
}

logger::ContestDefinition loadExample(const QString &filename)
{
    const QString path = QStringLiteral(
        CONTEST_LOGGER_TEST_SOURCE_DIR "/contests/examples/%1").arg(filename);
    logger::ContestDefinition definition;
    QString error;
    if (!logger::ContestDefinitionLoader().loadFile(path, definition, &error)) {
        qFatal("Could not load bundled profile %s: %s",
               qPrintable(filename), qPrintable(error));
    }
    return definition;
}

QString validFieldValue(const logger::ExchangeFieldDefinition &field)
{
    if (!field.defaultValue.isEmpty()) {
        return field.defaultValue;
    }
    if (field.generated) {
        return {};
    }
    QStringList candidates;
    switch (field.type) {
    case logger::ExchangeFieldType::Rst:
        candidates = {QStringLiteral("599"), QStringLiteral("59")};
        break;
    case logger::ExchangeFieldType::Serial:
    case logger::ExchangeFieldType::Integer:
        candidates = {QString::number(qMax(1, field.minimum)), QStringLiteral("1")};
        break;
    case logger::ExchangeFieldType::Grid:
        candidates = {QStringLiteral("JO01")};
        break;
    case logger::ExchangeFieldType::Callsign:
        candidates = {QStringLiteral("K1ABC")};
        break;
    case logger::ExchangeFieldType::Enumeration:
        candidates = field.values;
        break;
    case logger::ExchangeFieldType::Text:
        candidates = {QStringLiteral("JO01"), QStringLiteral("26"),
                      QStringLiteral("M"), QStringLiteral("DX"),
                      QStringLiteral("TEST")};
        break;
    }
    const QRegularExpression pattern = field.pattern.isEmpty()
        ? QRegularExpression()
        : QRegularExpression(QRegularExpression::anchoredPattern(field.pattern));
    for (const QString &candidate : candidates) {
        if ((field.pattern.isEmpty() || pattern.match(candidate).hasMatch())
            && (field.width <= 0 || candidate.size() <= field.width)
            && ((field.type != logger::ExchangeFieldType::Integer
                 && field.type != logger::ExchangeFieldType::Serial)
                || ((field.minimum <= 0 || candidate.toInt() >= field.minimum)
                    && (field.maximum <= 0 || candidate.toInt() <= field.maximum)))) {
            return candidate;
        }
    }
    return {};
}

} // namespace

class ContestDefinitionTest final : public QObject {
    Q_OBJECT

private slots:
    void loadsValidDefinition();
    void loadsCabrilloContestName();
    void rejectsMalformedYamlWithLocation();
    void rejectsDuplicateExchangeFields();
    void loadsBundledExamples();
    void loadsCtyMultiplierType();
    void scoresSpdxProfiles();
    void scoresVerifiedContestProfiles();
    void scoresIaruAndEudxRules();
    void scoresWagDistrictLetterMultipliers();
    void scoresArrlSweepstakesProfiles();
    void scoresArrlDxWveProfiles();
    void scoresArrlTenMeterExchangeClasses();
    void scoresAllBundledExamplesAgainstRegressionCases();
    void scoresWaeQtcMessages();
    void rejectsInvalidReceivedExchange();
    void rejectsUndefinedReceivedExchangeFields();
    void detectsDuplicateCalls();
    void duplicateQsosDoNotScoreOrEarnMultipliers();
    void invalidQsosDoNotScoreOrOccupyDuplicateKeys();
    void generatesNextSerialAndScoresQso();
    void awardsOnlyNewMultipliers();
    void validatesOperatorSentExchange();
    void rebuildsMultiplierContextAndScores();
    void serializesOnlineScoreboardSnapshot();
    void validatesOnlineScoreboardMappings();
    void scoresByBandModeAndMultiplierField();
    void rescoringUsesChronologyAndLocation();
    void generatesNextSerialFromStoredValues();
    void calculatesWpxPrefixes();
    void exposesCallsignValidation();
    void validatesConditionalExchangeAndQsoPointRules();
    void scoresLocationRulesAndStationDependentExchange();
    void rejectsUnknownConditionalRuleFields();
};

void ContestDefinitionTest::loadsValidDefinition()
{
    const auto definition = loadDefinition(SerialContestYaml);
    QCOMPARE(definition.id, QStringLiteral("test-serial"));
    QCOMPARE(definition.bands, QStringList({QStringLiteral("20m"),
                                            QStringLiteral("40m")}));
    QCOMPARE(definition.sentExchange.size(), 2);
    QCOMPARE(definition.receivedExchange.size(), 2);
    QCOMPARE(definition.serialStart, 7);
    QCOMPARE(definition.qsoPoints, 2);
    QCOMPARE(definition.multipliers.size(), 1);
    QVERIFY(definition.cabrilloContest.isEmpty());
}

void ContestDefinitionTest::loadsCabrilloContestName()
{
    QString yaml = SerialContestYaml;
    yaml.replace(QStringLiteral("modes: [CW]\n"),
                 QStringLiteral("modes: [CW]\ncabrillo: {contest: cq-wpx-cw}\n"));
    QCOMPARE(loadDefinition(yaml).cabrilloContest, QStringLiteral("CQ-WPX-CW"));

    logger::ContestDefinition definition;
    QString error;
    QString invalid = SerialContestYaml;
    invalid.replace(QStringLiteral("modes: [CW]\n"),
                    QStringLiteral("modes: [CW]\ncabrillo: {contest: \"CQ WPX\"}\n"));
    QVERIFY(!logger::ContestDefinitionLoader().loadText(
        invalid, QStringLiteral("invalid.yaml"), definition, &error));
    QVERIFY(error.contains(QStringLiteral("contest.cabrillo.contest")));
    invalid = SerialContestYaml;
    invalid.replace(QStringLiteral("modes: [CW]\n"),
                    QStringLiteral("modes: [CW]\ncabrillo: {name: X}\n"));
    QVERIFY(!logger::ContestDefinitionLoader().loadText(
        invalid, QStringLiteral("invalid.yaml"), definition, &error));
    QVERIFY(error.contains(QStringLiteral("contest.cabrillo.name")));
}

void ContestDefinitionTest::rejectsMalformedYamlWithLocation()
{
    logger::ContestDefinition definition;
    QString error;
    const QString malformed = QStringLiteral(
        "schema_version: [\nid: broken\n");
    QVERIFY(!logger::ContestDefinitionLoader().loadText(
        malformed, QStringLiteral("broken-contest.yaml"), definition, &error));
    QVERIFY(error.contains(QStringLiteral("broken-contest.yaml:")));
    QVERIFY(error.contains(QStringLiteral("YAML syntax error")));
}

void ContestDefinitionTest::rejectsDuplicateExchangeFields()
{
    const QString invalid = SerialContestYaml + QStringLiteral(
        "\n# duplicate field definition\n");
    QString duplicate = invalid;
    duplicate.replace(
        QStringLiteral("      width: 3"),
        QStringLiteral("      width: 3\n    - name: serial\n      type: integer"));
    logger::ContestDefinition definition;
    QString error;
    QVERIFY(!logger::ContestDefinitionLoader().loadText(
        duplicate, QStringLiteral("duplicate.yaml"), definition, &error));
    QVERIFY(error.contains(QStringLiteral("duplicate field 'serial'")));
}

void ContestDefinitionTest::loadsBundledExamples()
{
    const QString examplesDirectory = QStringLiteral(
        CONTEST_LOGGER_TEST_SOURCE_DIR "/contests/examples");
    const QStringList filenames =
        QDir(examplesDirectory).entryList({QStringLiteral("*.yaml")},
                                         QDir::Files, QDir::Name);
    QCOMPARE(filenames.size(), 24);
    const QStringList requiredProfiles{
        QStringLiteral("cqww-cw.yaml"), QStringLiteral("cqww-ssb.yaml"),
        QStringLiteral("cqwpx-cw.yaml"), QStringLiteral("cqwpx-ssb.yaml"),
        QStringLiteral("iaruhfc.yaml"), QStringLiteral("spdx.yaml"),
        QStringLiteral("spdx-dx.yaml"),
        QStringLiteral("wag.yaml"), QStringLiteral("arrl-dx-cw.yaml"),
        QStringLiteral("arrl-dx-ssb.yaml"), QStringLiteral("arrl-dx-10m.yaml"),
        QStringLiteral("arrl-rtty-roundup.yaml"),
        QStringLiteral("arrl-dx-cw-w-ve.yaml"),
        QStringLiteral("arrl-dx-ssb-w-ve.yaml"),
        QStringLiteral("arrl-ss-cw.yaml"), QStringLiteral("arrl-ss-ssb.yaml"),
        QStringLiteral("eudx.yaml"), QStringLiteral("euhfc.yaml"),
        QStringLiteral("wae-cw.yaml"), QStringLiteral("wae-ssb.yaml"),
        QStringLiteral("wae-rtty.yaml")
    };
    for (const QString &required : requiredProfiles) {
        QVERIFY2(filenames.contains(required), qPrintable(required));
    }
    for (const QString &filename : filenames) {
        logger::ContestDefinition definition;
        QString error;
        QVERIFY2(logger::ContestDefinitionLoader().loadFile(
                     examplesDirectory + QLatin1Char('/') + filename,
                     definition, &error),
                 qPrintable(error));
        QVERIFY(!definition.id.isEmpty());
        QVERIFY(!definition.sentExchange.isEmpty());
        QVERIFY(!definition.receivedExchange.isEmpty());
        const QStringList expectedDupeKey
            = filename.startsWith(QStringLiteral("arrl-ss-"))
            ? QStringList{QStringLiteral("callsign")}
            : filename == QStringLiteral("arrl-rtty-roundup.yaml")
            ? QStringList{QStringLiteral("callsign"), QStringLiteral("band")}
            : QStringList{QStringLiteral("callsign"), QStringLiteral("band"),
                          QStringLiteral("mode")};
        QCOMPARE(definition.dupeKey, expectedDupeKey);
        if (filename == QStringLiteral("cqwpx-cw.yaml")) {
            QCOMPARE(definition.cabrilloContest, QStringLiteral("CQ-WPX-CW"));
        }
        if (filename == QStringLiteral("eudx.yaml")) {
            QCOMPARE(definition.cabrilloContest, QStringLiteral("EUDXC"));
            QCOMPARE(definition.multipliers.size(), 2);
            QCOMPARE(definition.multipliers.first().field,
                     QStringLiteral("region"));
            QCOMPARE(definition.multipliers.last().type, QStringLiteral("dxcc"));
        }
        if (filename == QStringLiteral("arrl-dx-10m.yaml")) {
            const auto stateField = std::find_if(
                definition.receivedExchange.cbegin(),
                definition.receivedExchange.cend(),
                [](const logger::ExchangeFieldDefinition &field) {
                    return field.name == QStringLiteral("state");
                });
            QVERIFY(stateField != definition.receivedExchange.cend());
            QCOMPARE(stateField->values.size(), 96);
            QVERIFY(stateField->values.contains(QStringLiteral("AGS")));
            QVERIFY(stateField->values.contains(QStringLiteral("BAC")));
            QVERIFY(stateField->values.contains(QStringLiteral("CMX")));
            QCOMPARE(definition.multipliers.size(), 3);
            QVERIFY(definition.multipliers.at(0).perMode);
            QVERIFY(definition.multipliers.at(1).perMode);
            QVERIFY(definition.multipliers.at(2).perMode);
        }
        if (filename == QStringLiteral("euhfc.yaml")) {
            QCOMPARE(definition.cabrilloContest, QStringLiteral("EUHFC"));
            QCOMPARE(definition.bands.first(), QStringLiteral("160m"));
            QCOMPARE(definition.multipliers.first().field, QStringLiteral("year"));
            QVERIFY(definition.multipliers.first().perBand);
            QVERIFY(!definition.multipliers.first().perMode);
        }
        if (filename.endsWith(QStringLiteral("-w-ve.yaml"))) {
            QCOMPARE(definition.multipliers.size(), 1);
            QCOMPARE(definition.multipliers.first().type,
                     QStringLiteral("dxcc"));
            QVERIFY(definition.multipliers.first().perBand);
            QCOMPARE(definition.multipliers.first().excludedValues,
                     QStringList({QStringLiteral("United States"),
                                  QStringLiteral("Canada")}));
        }
        if (filename == QStringLiteral("wag.yaml")) {
            QCOMPARE(definition.cabrilloContest, QStringLiteral("WAG"));
            QCOMPARE(definition.qsoPoints, 0);
            QVERIFY(definition.multipliers.first().perBand);
            QVERIFY(definition.multipliers.first().perMode);
        }
        if (filename == QStringLiteral("arrl-ss-cw.yaml")
            || filename == QStringLiteral("arrl-ss-ssb.yaml")) {
            QCOMPARE(definition.receivedExchange.last().values.size(), 85);
            QCOMPARE(definition.dupeKey, QStringList{QStringLiteral("callsign")});
            QCOMPARE(definition.multipliers.size(), 1);
            QCOMPARE(definition.multipliers.first().field, QStringLiteral("section"));
            QVERIFY(!definition.multipliers.first().perBand);
        }
    }
}

void ContestDefinitionTest::loadsCtyMultiplierType()
{
    QString yaml = GridContestYaml;
    yaml.replace(QStringLiteral("    - type: prefix\n      per_band: false"),
                 QStringLiteral("    - type: dxcc\n      per_band: true"));
    const auto definition = loadDefinition(yaml);
    logger::Qso qso;
    qso.callsign = QStringLiteral("DL1ABC");
    qso.band = QStringLiteral("20m");

    const auto keys = logger::ContestEngine().multiplierKeys(
        definition, qso, [](const logger::Qso &) {
            return QMap<QString, QString>{{QStringLiteral("dxcc"),
                                          QStringLiteral("Germany")}};
        });
    QVERIFY(keys.contains(QStringLiteral("dxcc:GERMANY@20m")));
}

void ContestDefinitionTest::scoresSpdxProfiles()
{
    const QString examplesDirectory = QStringLiteral(
        CONTEST_LOGGER_TEST_SOURCE_DIR "/contests/examples");
    logger::ContestDefinition polishProfile;
    logger::ContestDefinition dxProfile;
    QString error;
    const logger::ContestDefinitionLoader loader;
    QVERIFY2(loader.loadFile(examplesDirectory + QStringLiteral("/spdx.yaml"),
                             polishProfile, &error),
             qPrintable(error));
    QVERIFY2(loader.loadFile(examplesDirectory + QStringLiteral("/spdx-dx.yaml"),
                             dxProfile, &error),
             qPrintable(error));

    logger::ContestEvaluationContext context;
    context.resolvedMultiplierValues = {
        {QStringLiteral("continent"), QStringLiteral("EU")},
        {QStringLiteral("dxcc"), QStringLiteral("Germany")}
    };
    const auto euQso = logger::ContestEngine().evaluate(
        polishProfile, QStringLiteral("DL1ABC"), QStringLiteral("20m"),
        QStringLiteral("CW"),
        {{QStringLiteral("report"), QStringLiteral("599")},
         {QStringLiteral("serial"), QStringLiteral("123")}},
        context, std::nullopt, {{QStringLiteral("province"), QStringLiteral("M")}});
    QVERIFY2(euQso.valid, qPrintable(euQso.issues.isEmpty()
                                         ? QString()
                                         : euQso.issues.first().message));
    QCOMPARE(euQso.points, 1);
    QVERIFY(euQso.newMultiplierKeys.contains(
        QStringLiteral("dxcc:GERMANY@20m")));

    context.resolvedMultiplierValues = {
        {QStringLiteral("continent"), QStringLiteral("NA")},
        {QStringLiteral("dxcc"), QStringLiteral("United States")}
    };
    const auto dxQso = logger::ContestEngine().evaluate(
        polishProfile, QStringLiteral("K1ABC"), QStringLiteral("20m"),
        QStringLiteral("CW"),
        {{QStringLiteral("report"), QStringLiteral("599")},
         {QStringLiteral("serial"), QStringLiteral("124")}},
        context, std::nullopt, {{QStringLiteral("province"), QStringLiteral("M")}});
    QVERIFY(dxQso.valid);
    QCOMPARE(dxQso.points, 3);

    context.resolvedMultiplierValues = {
        {QStringLiteral("country"), QStringLiteral("Poland")}
    };
    const auto spQso = logger::ContestEngine().evaluate(
        dxProfile, QStringLiteral("SP9ABC"), QStringLiteral("40m"),
        QStringLiteral("SSB"),
        {{QStringLiteral("report"), QStringLiteral("599")},
         {QStringLiteral("province"), QStringLiteral("M")}},
        context);
    QVERIFY(spQso.valid);
    QCOMPARE(spQso.points, 3);
    QVERIFY(spQso.newMultiplierKeys.contains(
        QStringLiteral("exchange:province:M@40m")));

    context.resolvedMultiplierValues = {
        {QStringLiteral("continent"), QStringLiteral("EU")},
        {QStringLiteral("dxcc"), QStringLiteral("Poland")},
        {QStringLiteral("same_country"), QStringLiteral("true")}
    };
    const auto sameCountryQso = logger::ContestEngine().evaluate(
        polishProfile, QStringLiteral("SP9ABC"), QStringLiteral("20m"),
        QStringLiteral("CW"),
        {{QStringLiteral("report"), QStringLiteral("599")},
         {QStringLiteral("serial"), QStringLiteral("125")}},
        context, std::nullopt, {{QStringLiteral("province"), QStringLiteral("M")}});
    QVERIFY(sameCountryQso.valid);
    QCOMPARE(sameCountryQso.points, 0);
}

void ContestDefinitionTest::scoresVerifiedContestProfiles()
{
    const logger::ContestEngine engine;
    const auto cqww = loadExample(QStringLiteral("cqww-cw.yaml"));
    const QMap<QString, QString> cqwwExchange{
        {QStringLiteral("report"), QStringLiteral("599")},
        {QStringLiteral("zone"), QStringLiteral("05")}
    };
    logger::ContestEvaluationContext context;
    context.resolvedMultiplierValues = {
        {QStringLiteral("continent"), QStringLiteral("NA")},
        {QStringLiteral("same_country"), QStringLiteral("false")},
        {QStringLiteral("same_continent"), QStringLiteral("true")},
        {QStringLiteral("dxcc"), QStringLiteral("Canada")}
    };
    auto result = engine.evaluate(
        cqww, QStringLiteral("VE3ABC"), QStringLiteral("20m"),
        QStringLiteral("CW"), cqwwExchange, context, std::nullopt,
        {{QStringLiteral("zone"), QStringLiteral("05")}});
    QVERIFY(result.valid);
    QCOMPARE(result.points, 2);
    QVERIFY(result.newMultiplierKeys.contains(QStringLiteral("dxcc:CANADA@20m")));

    context.resolvedMultiplierValues.insert(
        QStringLiteral("same_country"), QStringLiteral("true"));
    result = engine.evaluate(
        cqww, QStringLiteral("VE3ABC"), QStringLiteral("20m"),
        QStringLiteral("CW"), cqwwExchange, context, std::nullopt,
        {{QStringLiteral("zone"), QStringLiteral("05")}});
    QVERIFY(result.valid);
    QCOMPARE(result.points, 0);

    const auto wpx = loadExample(QStringLiteral("cqwpx-cw.yaml"));
    const QMap<QString, QString> wpxExchange{
        {QStringLiteral("report"), QStringLiteral("599")},
        {QStringLiteral("serial"), QStringLiteral("001")}
    };
    context.resolvedMultiplierValues = {
        {QStringLiteral("continent"), QStringLiteral("NA")},
        {QStringLiteral("same_country"), QStringLiteral("false")},
        {QStringLiteral("same_continent"), QStringLiteral("true")}
    };
    result = engine.evaluate(wpx, QStringLiteral("VE3ABC"),
                             QStringLiteral("20m"), QStringLiteral("CW"),
                             wpxExchange, context);
    QVERIFY(result.valid);
    QCOMPARE(result.points, 2);

    context.resolvedMultiplierValues.insert(
        QStringLiteral("same_continent"), QStringLiteral("false"));
    result = engine.evaluate(wpx, QStringLiteral("VE3ABC"),
                             QStringLiteral("160m"), QStringLiteral("CW"),
                             wpxExchange, context);
    QVERIFY(result.valid);
    QCOMPARE(result.points, 6);

    const auto euhfc = loadExample(QStringLiteral("euhfc.yaml"));
    const QMap<QString, QString> euhfcExchange{
        {QStringLiteral("report"), QStringLiteral("599")},
        {QStringLiteral("year"), QStringLiteral("82")}
    };
    context.resolvedMultiplierValues = {
        {QStringLiteral("continent"), QStringLiteral("EU")}
    };
    result = engine.evaluate(euhfc, QStringLiteral("DL1ABC"),
                             QStringLiteral("20m"), QStringLiteral("CW"),
                             euhfcExchange, context, std::nullopt,
                             {{QStringLiteral("year"), QStringLiteral("82")}});
    QVERIFY(result.valid);
    QCOMPARE(result.points, 1);
    QVERIFY(result.newMultiplierKeys.contains(
        QStringLiteral("exchange:year:82@20m")));

    context.resolvedMultiplierValues.insert(
        QStringLiteral("continent"), QStringLiteral("NA"));
    result = engine.evaluate(euhfc, QStringLiteral("W1AW"),
                             QStringLiteral("20m"), QStringLiteral("CW"),
                             euhfcExchange, context, std::nullopt,
                             {{QStringLiteral("year"), QStringLiteral("82")}});
    QVERIFY(result.valid);
    QCOMPARE(result.points, 0);

    const auto iaru = loadExample(QStringLiteral("iaruhfc.yaml"));
    context.resolvedMultiplierValues = {
        {QStringLiteral("same_continent"), QStringLiteral("false")}
    };
    result = engine.evaluate(
        iaru, QStringLiteral("W1AW"), QStringLiteral("20m"),
        QStringLiteral("CW"),
        {{QStringLiteral("report"), QStringLiteral("599")},
         {QStringLiteral("itu_zone"), QStringLiteral("08")}},
        context);
    QVERIFY(result.valid);
    QCOMPARE(result.points, 5);
}

void ContestDefinitionTest::scoresIaruAndEudxRules()
{
    const logger::ContestEngine engine;
    const auto iaru = loadExample(QStringLiteral("iaruhfc.yaml"));
    logger::ContestEvaluationContext context;
    context.resolvedMultiplierValues.insert(QStringLiteral("same_continent"),
                                            QStringLiteral("true"));

    auto result = engine.evaluate(
        iaru, QStringLiteral("W1AW"), QStringLiteral("20m"),
        QStringLiteral("CW"),
        {{QStringLiteral("report"), QStringLiteral("599")},
         {QStringLiteral("itu_zone"), QStringLiteral("08")}},
        context, std::nullopt, {{QStringLiteral("itu_zone"), QStringLiteral("08")}});
    QVERIFY2(result.valid, qPrintable(result.issues.isEmpty()
                                          ? QString()
                                          : result.issues.first().message));
    QCOMPARE(result.points, 1);

    result = engine.evaluate(
        iaru, QStringLiteral("W1AW"), QStringLiteral("20m"),
        QStringLiteral("CW"),
        {{QStringLiteral("report"), QStringLiteral("599")},
         {QStringLiteral("itu_zone"), QStringLiteral("09")}},
        context, std::nullopt, {{QStringLiteral("itu_zone"), QStringLiteral("08")}});
    QVERIFY(result.valid);
    QCOMPARE(result.points, 3);

    result = engine.evaluate(
        iaru, QStringLiteral("W1AW"), QStringLiteral("20m"),
        QStringLiteral("CW"),
        {{QStringLiteral("report"), QStringLiteral("599")},
         {QStringLiteral("hq"), QStringLiteral("NU1AW")}},
        context, std::nullopt, {{QStringLiteral("itu_zone"), QStringLiteral("08")}});
    QVERIFY(result.valid);
    QCOMPARE(result.points, 5);
    QVERIFY(result.newMultiplierKeys.contains(
        QStringLiteral("exchange:hq:NU1AW@20m")));

    result = engine.evaluate(
        iaru, QStringLiteral("W1AW"), QStringLiteral("20m"),
        QStringLiteral("CW"),
        {{QStringLiteral("report"), QStringLiteral("599")},
         {QStringLiteral("itu_zone"), QStringLiteral("08")},
         {QStringLiteral("hq"), QStringLiteral("NU1AW")}},
        logger::ContestEvaluationContext{.resolvedMultiplierValues = {
            {QStringLiteral("same_continent"), QStringLiteral("true")}
        }});
    QVERIFY(!result.valid);
    QVERIFY(std::any_of(result.issues.cbegin(), result.issues.cend(),
                        [](const logger::ContestValidationIssue &issue) {
                            return issue.field == QStringLiteral("received.exchange");
                        }));

    result = engine.evaluate(
        iaru, QStringLiteral("W1AW"), QStringLiteral("20m"),
        QStringLiteral("CW"),
        {{QStringLiteral("report"), QStringLiteral("599")}},
        logger::ContestEvaluationContext{.resolvedMultiplierValues = {
            {QStringLiteral("same_continent"), QStringLiteral("true")}
        }});
    QVERIFY(!result.valid);

    const auto eudx = loadExample(QStringLiteral("eudx.yaml"));
    context.resolvedMultiplierValues = {
        {QStringLiteral("same_country"), QStringLiteral("false")},
        {QStringLiteral("same_continent"), QStringLiteral("true")},
        {QStringLiteral("dxcc"), QStringLiteral("SPAIN")}
    };
    result = engine.evaluate(
        eudx, QStringLiteral("EA1ABC"), QStringLiteral("20m"),
        QStringLiteral("CW"),
        {{QStringLiteral("report"), QStringLiteral("599")},
         {QStringLiteral("region"), QStringLiteral("FR20")}},
        context);
    QVERIFY2(result.valid, qPrintable(result.issues.isEmpty()
                                          ? QString()
                                          : result.issues.first().message));
    QCOMPARE(result.points, 10);
    QVERIFY(result.newMultiplierKeys.contains(
        QStringLiteral("exchange:region:FR20@20m")));
    QVERIFY(result.newMultiplierKeys.contains(
        QStringLiteral("dxcc:SPAIN@20m")));

    auto invalidRegion = engine.evaluate(
        eudx, QStringLiteral("EA1ABC"), QStringLiteral("20m"),
        QStringLiteral("CW"),
        {{QStringLiteral("report"), QStringLiteral("599")},
         {QStringLiteral("region"), QStringLiteral("EM10")}},
        context);
    QVERIFY(!invalidRegion.valid);

    context.resolvedMultiplierValues.insert(QStringLiteral("same_country"),
                                            QStringLiteral("true"));
    result = engine.evaluate(
        eudx, QStringLiteral("EA1ABC"), QStringLiteral("20m"),
        QStringLiteral("CW"),
        {{QStringLiteral("report"), QStringLiteral("599")},
         {QStringLiteral("region"), QStringLiteral("FR20")}},
        context);
    QVERIFY(result.valid);
    QCOMPARE(result.points, 2);

    context.resolvedMultiplierValues = {
        {QStringLiteral("same_country"), QStringLiteral("false")},
        {QStringLiteral("same_continent"), QStringLiteral("true")}
    };
    result = engine.evaluate(
        eudx, QStringLiteral("W1AW"), QStringLiteral("20m"),
        QStringLiteral("CW"),
        {{QStringLiteral("report"), QStringLiteral("599")},
         {QStringLiteral("itu_zone"), QStringLiteral("05")}},
        context);
    QVERIFY(result.valid);
    QCOMPARE(result.points, 3);

    context.resolvedMultiplierValues.insert(QStringLiteral("same_continent"),
                                            QStringLiteral("false"));
    result = engine.evaluate(
        eudx, QStringLiteral("W1AW"), QStringLiteral("20m"),
        QStringLiteral("CW"),
        {{QStringLiteral("report"), QStringLiteral("599")},
         {QStringLiteral("itu_zone"), QStringLiteral("05")}},
        context);
    QVERIFY(result.valid);
    QCOMPARE(result.points, 5);

    result = engine.evaluate(
        eudx, QStringLiteral("W1AW"), QStringLiteral("20m"),
        QStringLiteral("CW"),
        {{QStringLiteral("report"), QStringLiteral("599")}},
        logger::ContestEvaluationContext{});
    QVERIFY(result.valid);
    QCOMPARE(result.points, 0);
}

void ContestDefinitionTest::scoresWagDistrictLetterMultipliers()
{
    const auto wag = loadExample(QStringLiteral("wag.yaml"));
    const logger::ContestEngine engine;
    logger::ContestEvaluationContext context;
    const QMap<QString, QString> baseExchange{
        {QStringLiteral("report"), QStringLiteral("599")},
        {QStringLiteral("exchange"), QStringLiteral("F11")}
    };
    context.resolvedMultiplierValues.insert(QStringLiteral("country"),
                                            QStringLiteral("Germany"));
    auto result = engine.evaluate(
        wag, QStringLiteral("DL1ABC"), QStringLiteral("20m"),
        QStringLiteral("CW"), baseExchange, context);
    QVERIFY(result.valid);
    QCOMPARE(result.points, 1);
    QCOMPARE(result.newMultiplierKeys,
             QStringList({QStringLiteral(
                 "exchange_prefix:exchange:F@20m@CW")}));

    context.workedMultiplierKeys.insert(
        QStringLiteral("exchange_prefix:exchange:F@20m@CW"));
    result = engine.evaluate(
        wag, QStringLiteral("DL2ABC"), QStringLiteral("20m"),
        QStringLiteral("CW"),
        {{QStringLiteral("report"), QStringLiteral("599")},
         {QStringLiteral("exchange"), QStringLiteral("F24")}},
        context);
    QVERIFY(result.valid);
    QVERIFY(result.newMultiplierKeys.isEmpty());

    result = engine.evaluate(
        wag, QStringLiteral("DL2ABC"), QStringLiteral("20m"),
        QStringLiteral("CW"),
        {{QStringLiteral("report"), QStringLiteral("599")},
         {QStringLiteral("exchange"), QStringLiteral("60CHILD")}},
        context);
    QVERIFY(result.valid);
    QCOMPARE(result.newMultiplierKeys,
             QStringList({QStringLiteral(
                 "exchange_prefix:exchange:C@20m@CW")}));

    result = engine.evaluate(
        wag, QStringLiteral("DL3ABC"), QStringLiteral("40m"),
        QStringLiteral("SSB"),
        {{QStringLiteral("report"), QStringLiteral("59")},
         {QStringLiteral("exchange"), QStringLiteral("C11")}},
        context);
    QVERIFY(result.valid);
    QCOMPARE(result.newMultiplierKeys,
             QStringList({QStringLiteral(
                 "exchange_prefix:exchange:C@40m@SSB")}));

    result = engine.evaluate(
        wag, QStringLiteral("DL4ABC"), QStringLiteral("20m"),
        QStringLiteral("CW"),
        {{QStringLiteral("report"), QStringLiteral("599")},
         {QStringLiteral("exchange"), QStringLiteral("NM")}},
        context);
    QVERIFY(result.valid);
    QVERIFY(result.newMultiplierKeys.isEmpty());

    context.resolvedMultiplierValues.clear();
    result = engine.evaluate(
        wag, QStringLiteral("W1AW"), QStringLiteral("20m"),
        QStringLiteral("CW"), baseExchange, context);
    QVERIFY(result.valid);
    QCOMPARE(result.points, 0);
}

void ContestDefinitionTest::scoresArrlSweepstakesProfiles()
{
    const logger::ContestEngine engine;
    for (const auto &profile : {
             std::pair{QStringLiteral("arrl-ss-cw.yaml"), QStringLiteral("CW")},
             std::pair{QStringLiteral("arrl-ss-ssb.yaml"), QStringLiteral("SSB")}}) {
        const logger::ContestDefinition definition = loadExample(profile.first);
        const QMap<QString, QString> received{
            {QStringLiteral("serial"), QStringLiteral("027")},
            {QStringLiteral("precedence"), QStringLiteral("B")},
            {QStringLiteral("check"), QStringLiteral("72")},
            {QStringLiteral("section"), QStringLiteral("EMA")}
        };
        const QMap<QString, QString> sent{
            {QStringLiteral("precedence"), QStringLiteral("A")},
            {QStringLiteral("check"), QStringLiteral("79")},
            {QStringLiteral("section"), QStringLiteral("CT")}
        };
        logger::ContestEvaluationContext context;
        auto result = engine.evaluate(
            definition, QStringLiteral("W1AW"), QStringLiteral("20m"),
            profile.second, received, context, 1, sent);
        QVERIFY2(result.valid,
                 qPrintable(result.issues.isEmpty()
                                ? QString()
                                : result.issues.first().message));
        QCOMPARE(result.points, 2);
        QVERIFY(result.newMultiplierKeys.contains(
            QStringLiteral("exchange:section:EMA")));

        for (const QString &key : result.newMultiplierKeys) {
            context.workedMultiplierKeys.insert(key);
        }
        result = engine.evaluate(
            definition, QStringLiteral("W1AW"), QStringLiteral("40m"),
            profile.second, received, context, 2, sent);
        QVERIFY(result.valid);
        QCOMPARE(result.points, 2);
        QVERIFY(result.newMultiplierKeys.isEmpty());

        auto invalidSection = received;
        invalidSection[QStringLiteral("section")] = QStringLiteral("XX");
        result = engine.evaluate(
            definition, QStringLiteral("W1AW"), QStringLiteral("20m"),
            profile.second, invalidSection, {}, 1, sent);
        QVERIFY(!result.valid);
    }
}

void ContestDefinitionTest::scoresArrlDxWveProfiles()
{
    const logger::ContestEngine engine;
    for (const auto &profile : {
             std::pair{QStringLiteral("arrl-dx-cw-w-ve.yaml"),
                       QStringLiteral("CW")},
             std::pair{QStringLiteral("arrl-dx-ssb-w-ve.yaml"),
                       QStringLiteral("SSB")}}) {
        const auto definition = loadExample(profile.first);
        logger::ContestEvaluationContext context;
        context.resolvedMultiplierValues.insert(QStringLiteral("dxcc"),
                                                QStringLiteral("SPAIN"));
        const QMap<QString, QString> received{
            {QStringLiteral("report"),
             profile.second == QStringLiteral("CW")
                 ? QStringLiteral("599") : QStringLiteral("59")},
            {QStringLiteral("power"), QStringLiteral("100")}
        };
        const QMap<QString, QString> sent{
            {QStringLiteral("state_province"), QStringLiteral("CT")}
        };
        auto result = engine.evaluate(
            definition, QStringLiteral("EA1ABC"), QStringLiteral("20m"),
            profile.second, received, context, std::nullopt, sent);
        QVERIFY2(result.valid,
                 qPrintable(result.issues.isEmpty()
                                ? QString()
                                : result.issues.first().message));
        QCOMPARE(result.points, 3);
        QCOMPARE(result.newMultiplierKeys,
                 QStringList({QStringLiteral("dxcc:SPAIN@20m")}));

        context.workedMultiplierKeys.insert(QStringLiteral("dxcc:SPAIN@20m"));
        result = engine.evaluate(
            definition, QStringLiteral("EA2ABC"), QStringLiteral("20m"),
            profile.second, received, context, std::nullopt, sent);
        QVERIFY(result.valid);
        QCOMPARE(result.points, 3);
        QVERIFY(result.newMultiplierKeys.isEmpty());

        result = engine.evaluate(
            definition, QStringLiteral("EA2ABC"), QStringLiteral("40m"),
            profile.second, received, context, std::nullopt, sent);
        QVERIFY(result.valid);
        QCOMPARE(result.newMultiplierKeys,
                 QStringList({QStringLiteral("dxcc:SPAIN@40m")}));

        for (const QString &excludedEntity : {
                 QStringLiteral("United States"), QStringLiteral("Canada")}) {
            context.resolvedMultiplierValues.insert(QStringLiteral("dxcc"),
                                                    excludedEntity);
            result = engine.evaluate(
                definition, QStringLiteral("W1AW"), QStringLiteral("20m"),
                profile.second, received, context, std::nullopt, sent);
            QVERIFY(result.valid);
            QVERIFY(result.newMultiplierKeys.isEmpty());
        }
        context.resolvedMultiplierValues.insert(QStringLiteral("dxcc"),
                                                QStringLiteral("SPAIN"));

        auto invalidPower = received;
        invalidPower[QStringLiteral("power")] = QStringLiteral("0");
        result = engine.evaluate(
            definition, QStringLiteral("EA3ABC"), QStringLiteral("20m"),
            profile.second, invalidPower, context, std::nullopt, sent);
        QVERIFY(!result.valid);
    }
}

void ContestDefinitionTest::scoresAllBundledExamplesAgainstRegressionCases()
{
    struct Scenario {
        QString file;
        QString mode;
        QMap<QString, QString> facts;
        int expectedPoints;
    };
    const QVector<Scenario> scenarios{
        {QStringLiteral("arrl-dx-10m.yaml"), QStringLiteral("CW"),
         {{QStringLiteral("station_class"), QStringLiteral("state")},
          {QStringLiteral("station.station_class"), QStringLiteral("state")}}, 4},
        {QStringLiteral("arrl-dx-10m.yaml"), QStringLiteral("SSB"),
         {{QStringLiteral("station_class"), QStringLiteral("state")},
          {QStringLiteral("station.station_class"), QStringLiteral("state")}}, 2},
        {QStringLiteral("arrl-dx-cw.yaml"), QStringLiteral("CW"), {}, 3},
        {QStringLiteral("arrl-dx-ssb.yaml"), QStringLiteral("SSB"), {}, 3},
        {QStringLiteral("arrl-dx-cw-w-ve.yaml"), QStringLiteral("CW"), {}, 3},
        {QStringLiteral("arrl-dx-ssb-w-ve.yaml"), QStringLiteral("SSB"), {}, 3},
        {QStringLiteral("arrl-rtty-roundup.yaml"), QStringLiteral("RTTY"),
         {{QStringLiteral("station_class"), QStringLiteral("state")},
          {QStringLiteral("station.station_class"), QStringLiteral("state")},
          {QStringLiteral("dxcc"), QStringLiteral("United States")}}, 1},
        {QStringLiteral("arrl-ss-cw.yaml"), QStringLiteral("CW"), {}, 2},
        {QStringLiteral("arrl-ss-ssb.yaml"), QStringLiteral("SSB"), {}, 2},
        {QStringLiteral("cqww-cw.yaml"), QStringLiteral("CW"),
         {{QStringLiteral("continent"), QStringLiteral("EU")},
          {QStringLiteral("same_continent"), QStringLiteral("false")},
          {QStringLiteral("same_country"), QStringLiteral("false")}}, 3},
        {QStringLiteral("cqww-ssb.yaml"), QStringLiteral("SSB"),
         {{QStringLiteral("continent"), QStringLiteral("EU")},
          {QStringLiteral("same_continent"), QStringLiteral("false")},
          {QStringLiteral("same_country"), QStringLiteral("false")}}, 3},
        {QStringLiteral("cqwpx-cw.yaml"), QStringLiteral("CW"),
         {{QStringLiteral("continent"), QStringLiteral("EU")},
          {QStringLiteral("same_continent"), QStringLiteral("false")},
          {QStringLiteral("same_country"), QStringLiteral("false")}}, 3},
        {QStringLiteral("cqwpx-ssb.yaml"), QStringLiteral("SSB"),
         {{QStringLiteral("continent"), QStringLiteral("EU")},
          {QStringLiteral("same_continent"), QStringLiteral("false")},
          {QStringLiteral("same_country"), QStringLiteral("false")}}, 3},
        {QStringLiteral("eudx.yaml"), QStringLiteral("CW"),
         {{QStringLiteral("same_country"), QStringLiteral("false")},
          {QStringLiteral("same_continent"), QStringLiteral("true")}}, 10},
        {QStringLiteral("euhfc.yaml"), QStringLiteral("CW"),
         {{QStringLiteral("continent"), QStringLiteral("EU")}}, 1},
        {QStringLiteral("general-logging.yaml"), QStringLiteral("CW"), {}, 1},
        {QStringLiteral("grid-field-day.yaml"), QStringLiteral("CW"), {}, 1},
        {QStringLiteral("iaruhfc.yaml"), QStringLiteral("CW"),
         {{QStringLiteral("same_continent"), QStringLiteral("false")}}, 5},
        {QStringLiteral("serial-sprint.yaml"), QStringLiteral("CW"), {}, 2},
        {QStringLiteral("spdx-dx.yaml"), QStringLiteral("CW"),
         {{QStringLiteral("country"), QStringLiteral("Poland")}}, 3},
        {QStringLiteral("spdx.yaml"), QStringLiteral("CW"),
         {{QStringLiteral("continent"), QStringLiteral("EU")},
          {QStringLiteral("same_country"), QStringLiteral("false")}}, 1},
        {QStringLiteral("wag.yaml"), QStringLiteral("CW"),
         {{QStringLiteral("country"), QStringLiteral("Germany")}}, 1},
        {QStringLiteral("wae-cw.yaml"), QStringLiteral("CW"), {}, 1},
        {QStringLiteral("wae-ssb.yaml"), QStringLiteral("SSB"), {}, 1},
        {QStringLiteral("wae-rtty.yaml"), QStringLiteral("RTTY"), {}, 1}
    };
    QSet<QString> coveredFiles;
    for (const Scenario &scenario : scenarios) {
        const logger::ContestDefinition definition = loadExample(scenario.file);
        QVERIFY2(definition.modes.contains(scenario.mode),
                 qPrintable(scenario.file + QStringLiteral(": test mode is not allowed")));

        QMap<QString, QString> received;
        for (const auto &field : definition.receivedExchange) {
            const QString value = validFieldValue(field);
            if (!value.isEmpty()) {
                received.insert(field.name, value);
            }
        }
        if (scenario.file == QStringLiteral("iaruhfc.yaml")) {
            received.remove(QStringLiteral("hq"));
        }
        QMap<QString, QString> sent;
        for (const auto &field : definition.sentExchange) {
            if (!field.generated) {
                const QString value = validFieldValue(field);
                if (!value.isEmpty()) {
                    sent.insert(field.name, value);
                }
            }
        }
        logger::ContestEvaluationContext context;
        context.resolvedMultiplierValues = scenario.facts;
        const QString band = definition.bands.contains(QStringLiteral("20m"))
            ? QStringLiteral("20m") : definition.bands.first();
        const auto result = logger::ContestEngine().evaluate(
            definition, QStringLiteral("K1ABC"), band,
            scenario.mode, received, context, 1, sent);
        QVERIFY2(result.valid,
                 qPrintable(scenario.file + QStringLiteral(": ")
                            + (result.issues.isEmpty()
                                   ? QStringLiteral("evaluation failed")
                                   : result.issues.first().message)));
        QCOMPARE(result.points, scenario.expectedPoints);
        coveredFiles.insert(scenario.file);
    }

    const QString examplesDirectory = QStringLiteral(
        CONTEST_LOGGER_TEST_SOURCE_DIR "/contests/examples");
    const QStringList filenames =
        QDir(examplesDirectory).entryList({QStringLiteral("*.yaml")},
                                         QDir::Files, QDir::Name);
    QCOMPARE(coveredFiles.size(), filenames.size());
    for (const QString &filename : filenames) {
        QVERIFY2(coveredFiles.contains(filename), qPrintable(filename));
    }
}

void ContestDefinitionTest::scoresWaeQtcMessages()
{
    logger::Qso qso;
    qso.id = 1;
    qso.callsign = QStringLiteral("DL1ABC");
    qso.band = QStringLiteral("20m");
    qso.mode = QStringLiteral("CW");
    qso.timestampUtc =
        QDateTime::fromString(QStringLiteral("2026-10-15T10:00:00.000Z"),
                              Qt::ISODateWithMs);
    qso.points = 1;
    logger::QtcTransfer transfer;
    transfer.messages = {
        {QDateTime::fromString(QStringLiteral("2026-10-15T09:40:00.000Z"),
                               Qt::ISODateWithMs),
         QStringLiteral("DL2XYZ"), 18},
        {QDateTime::fromString(QStringLiteral("2026-10-15T09:42:00.000Z"),
                               Qt::ISODateWithMs),
         QStringLiteral("DL3XYZ"), 19}
    };
    qso.qtcTransfers.append(transfer);

    const logger::ContestDefinition definition =
        loadExample(QStringLiteral("wae-cw.yaml"));
    logger::Qso secondQso = qso;
    secondQso.id = 2;
    secondQso.callsign = QStringLiteral("G1XYZ");
    secondQso.band = QStringLiteral("40m");
    secondQso.qtcTransfers.clear();
    const auto score = logger::ContestEngine().score(
        definition, {qso, secondQso},
        [](const logger::Qso &contact) {
            return QMap<QString, QString>{
                {QStringLiteral("dxcc"),
                 contact.callsign == QStringLiteral("DL1ABC")
                     ? QStringLiteral("Germany") : QStringLiteral("United Kingdom")}
            };
        });
    QCOMPARE(score.totalPoints, 4);
    QCOMPARE(score.totalMultipliers, 2);
    QCOMPARE(score.finalScore, 20);
    QCOMPARE(score.perBand.value(QStringLiteral("20m")).points, 3);
    QCOMPARE(score.perBand.value(QStringLiteral("40m")).points, 1);
    QCOMPARE(score.perMode.value(QStringLiteral("CW")).points, 4);
    QCOMPARE(score.perBandMode.value(QStringLiteral("20m"))
                 .value(QStringLiteral("CW")).points, 3);
    QCOMPARE(score.perBandMode.value(QStringLiteral("40m"))
                 .value(QStringLiteral("CW")).points, 1);
    QCOMPARE(score.perBandMode.value(QStringLiteral("20m"))
                 .value(QStringLiteral("CW")).multipliers, 1);

    for (const QString &profile : {QStringLiteral("wae-cw.yaml"),
                                   QStringLiteral("wae-ssb.yaml"),
                                   QStringLiteral("wae-rtty.yaml")}) {
        const auto wae = loadExample(profile);
        QCOMPARE(wae.multiplierBandWeights.value(QStringLiteral("80m")), 4);
        QCOMPARE(wae.multiplierBandWeights.value(QStringLiteral("40m")), 3);
        QCOMPARE(wae.multiplierBandWeights.value(QStringLiteral("20m")), 2);
        QCOMPARE(wae.multipliers.size(), 1);
        QVERIFY(wae.multipliers.first().perBand);
    }

    const logger::ContestDefinition nonWaeDefinition =
        loadExample(QStringLiteral("general-logging.yaml"));
    const logger::ContestScore nonWaeScore =
        logger::ContestEngine().score(nonWaeDefinition, {qso});
    QCOMPARE(nonWaeScore.totalPoints, 1);
}

void ContestDefinitionTest::scoresArrlTenMeterExchangeClasses()
{
    const auto definition = loadExample(QStringLiteral("arrl-dx-10m.yaml"));
    logger::ContestEngine engine;

    logger::ContestEvaluationContext context;
    context.resolvedMultiplierValues = {
        {QStringLiteral("station_class"), QStringLiteral("state")},
        {QStringLiteral("station.station_class"), QStringLiteral("state")},
        {QStringLiteral("dxcc"), QStringLiteral("United States")}
    };
    auto result = engine.evaluate(
        definition, QStringLiteral("W1AW"), QStringLiteral("10m"),
        QStringLiteral("CW"),
        {{QStringLiteral("report"), QStringLiteral("599")},
         {QStringLiteral("state"), QStringLiteral("CA")}},
        context, std::nullopt, {{QStringLiteral("state"), QStringLiteral("NY")}});
    QVERIFY2(result.valid, qPrintable(result.issues.isEmpty()
                                          ? QString()
                                          : result.issues.first().message));
    QCOMPARE(result.points, 4);
    QCOMPARE(result.sentExchange.value(QStringLiteral("state")),
             QStringLiteral("NY"));
    QVERIFY(result.newMultiplierKeys.contains(
        QStringLiteral("exchange:state:CA@CW")));

    context.resolvedMultiplierValues = {
        {QStringLiteral("station_class"), QStringLiteral("dx")},
        {QStringLiteral("station.station_class"), QStringLiteral("state")},
        {QStringLiteral("dxcc"), QStringLiteral("Germany")}
    };
    result = engine.evaluate(
        definition, QStringLiteral("DL1ABC"), QStringLiteral("10m"),
        QStringLiteral("SSB"),
        {{QStringLiteral("report"), QStringLiteral("59")},
         {QStringLiteral("serial"), QStringLiteral("123")}},
        context, std::nullopt, {{QStringLiteral("state"), QStringLiteral("NY")}});
    QVERIFY(result.valid);
    QCOMPARE(result.points, 2);
    QVERIFY(result.newMultiplierKeys.contains(
        QStringLiteral("dxcc:GERMANY@SSB")));

    context.resolvedMultiplierValues = {
        {QStringLiteral("station_class"), QStringLiteral("maritime")},
        {QStringLiteral("station.station_class"), QStringLiteral("dx")},
        {QStringLiteral("dxcc"), QStringLiteral("Maritime Mobile")}
    };
    result = engine.evaluate(
        definition, QStringLiteral("MM0ABC/MM"), QStringLiteral("10m"),
        QStringLiteral("CW"),
        {{QStringLiteral("report"), QStringLiteral("599")},
         {QStringLiteral("itu_region"), QStringLiteral("2")}},
        context);
    QVERIFY(result.valid);
    QCOMPARE(result.points, 4);
    QVERIFY(result.newMultiplierKeys.contains(
        QStringLiteral("exchange:itu_region:2@CW")));
}

void ContestDefinitionTest::rejectsInvalidReceivedExchange()
{
    const auto definition = loadDefinition(SerialContestYaml);
    logger::ContestEvaluationContext context;
    const auto result = logger::ContestEngine().evaluate(
        definition, QStringLiteral("K1ABC"), QStringLiteral("20m"),
        QStringLiteral("CW"),
        {{QStringLiteral("report"), QStringLiteral("599")},
         {QStringLiteral("serial"), QStringLiteral("not-a-number")}},
        context);
    QVERIFY(!result.valid);
    QVERIFY(!result.issues.isEmpty());
    QCOMPARE(result.issues.first().field, QStringLiteral("received.serial"));
}

void ContestDefinitionTest::rejectsUndefinedReceivedExchangeFields()
{
    const auto definition = loadDefinition(SerialContestYaml);
    const auto result = logger::ContestEngine().evaluate(
        definition, QStringLiteral("K1ABC"), QStringLiteral("20m"),
        QStringLiteral("CW"),
        {{QStringLiteral("report"), QStringLiteral("599")},
         {QStringLiteral("serial"), QStringLiteral("15")},
         {QStringLiteral("county"), QStringLiteral("X")}},
        {});
    QVERIFY(!result.valid);
    QVERIFY(std::any_of(result.issues.cbegin(), result.issues.cend(),
                        [](const logger::ContestValidationIssue &issue) {
                            return issue.field == QStringLiteral("received.county");
                        }));
}

void ContestDefinitionTest::detectsDuplicateCalls()
{
    const auto definition = loadDefinition(SerialContestYaml);
    logger::ContestEvaluationContext context;
    logger::Qso previous;
    previous.callsign = QStringLiteral("K1ABC");
    previous.band = QStringLiteral("20m");
    previous.mode = QStringLiteral("CW");
    context.previousQsos.append(previous);

    const auto duplicate = logger::ContestEngine().evaluate(
        definition, QStringLiteral("k1abc"), QStringLiteral("20m"),
        QStringLiteral("cw"),
        {{QStringLiteral("report"), QStringLiteral("599")},
         {QStringLiteral("serial"), QStringLiteral("42")}},
        context);
    QVERIFY(duplicate.duplicate);
    QVERIFY(!duplicate.valid);

    const auto otherBand = logger::ContestEngine().evaluate(
        definition, QStringLiteral("K1ABC"), QStringLiteral("40m"),
        QStringLiteral("CW"),
        {{QStringLiteral("report"), QStringLiteral("599")},
         {QStringLiteral("serial"), QStringLiteral("42")}},
        context);
    QVERIFY(otherBand.valid);
    QVERIFY(!otherBand.duplicate);
}

void ContestDefinitionTest::duplicateQsosDoNotScoreOrEarnMultipliers()
{
    logger::ContestDefinition definition;
    definition.qsoPoints = 3;
    definition.receivedExchange.append(
        {QStringLiteral("state"), QStringLiteral("State"),
         logger::ExchangeFieldType::Text, false});
    definition.multipliers.append(
        {QStringLiteral("exchange"), QStringLiteral("state"), false, false});
    QVector<logger::Qso> qsos(2);
    qsos[0].id = 1;
    qsos[0].callsign = QStringLiteral("K1ABC");
    qsos[0].band = QStringLiteral("20m");
    qsos[0].mode = QStringLiteral("CW");
    qsos[0].points = 3;
    qsos[0].receivedExchangeFields.insert(QStringLiteral("state"), QStringLiteral("CA"));
    qsos[1] = qsos[0];
    qsos[1].id = 2;
    qsos[1].points = 99;
    qsos[1].receivedExchangeFields.insert(QStringLiteral("state"), QStringLiteral("NY"));

    const logger::ContestEngine engine;
    const logger::ContestScore score = engine.score(definition, qsos);
    QCOMPARE(score.totalQsos, 2);
    QCOMPARE(score.totalPoints, 3);
    QCOMPARE(score.totalMultipliers, 1);
    QCOMPARE(score.newMultipliersByQsoId.value(1), 1);
    QCOMPARE(score.newMultipliersByQsoId.value(2), 0);
    QCOMPARE(score.finalScore, 3);

    const auto context = engine.buildContext(definition, {qsos.at(1), qsos.at(0)});
    QVERIFY(context.workedMultiplierKeys.contains(QStringLiteral("exchange:state:CA")));
    QVERIFY(!context.workedMultiplierKeys.contains(QStringLiteral("exchange:state:NY")));
}

void ContestDefinitionTest::invalidQsosDoNotScoreOrOccupyDuplicateKeys()
{
    logger::ContestDefinition definition;
    definition.qsoPoints = 3;
    definition.dupeKey = {QStringLiteral("callsign")};
    definition.receivedExchange.append(
        {QStringLiteral("state"), QStringLiteral("State"),
         logger::ExchangeFieldType::Text, false});
    definition.multipliers.append(
        {QStringLiteral("exchange"), QStringLiteral("state"), false, false});
    QVector<logger::Qso> qsos(3);
    qsos[0].id = 1;
    qsos[0].callsign = QStringLiteral("K1ABC");
    qsos[0].band = QStringLiteral("20m");
    qsos[0].mode = QStringLiteral("CW");
    qsos[0].points = 3;
    qsos[0].invalid = true;
    qsos[0].receivedExchangeFields.insert(QStringLiteral("state"), QStringLiteral("CA"));
    qsos[1] = qsos[0];
    qsos[1].id = 2;
    qsos[1].invalid = false;
    qsos[1].receivedExchangeFields.insert(QStringLiteral("state"), QStringLiteral("NY"));
    qsos[2] = qsos[1];
    qsos[2].id = 3;
    qsos[2].receivedExchangeFields.insert(QStringLiteral("state"), QStringLiteral("MA"));

    const logger::ContestEngine engine;
    const logger::ContestScore score = engine.score(definition, qsos);
    QCOMPARE(score.totalQsos, 2);
    QCOMPARE(score.totalPoints, 3);
    QCOMPARE(score.totalMultipliers, 1);
    QCOMPARE(score.newMultipliersByQsoId.value(2), 1);
    QCOMPARE(score.newMultipliersByQsoId.value(3), 0);

    const auto context = engine.buildContext(definition, {qsos.at(0)});
    QVERIFY(context.workedMultiplierKeys.isEmpty());
    logger::Qso another = qsos.at(1);
    another.callsign = QStringLiteral("K2ABC");
    const auto evaluation = engine.evaluate(
        definition, another.callsign, another.band, another.mode,
        another.receivedExchangeFields,
        engine.buildContext(definition, {qsos.at(0)}));
    QVERIFY(!evaluation.duplicate);
}

void ContestDefinitionTest::generatesNextSerialAndScoresQso()
{
    const auto definition = loadDefinition(SerialContestYaml);
    logger::ContestEvaluationContext context;
    context.previousQsos.resize(2);
    const auto result = logger::ContestEngine().evaluate(
        definition, QStringLiteral("K1ABC"), QStringLiteral("20m"),
        QStringLiteral("CW"),
        {{QStringLiteral("report"), QStringLiteral("599")},
         {QStringLiteral("serial"), QStringLiteral("15")}},
        context);

    QVERIFY(result.valid);
    QCOMPARE(result.serialNumber, 7);
    QCOMPARE(result.sentExchange.value(QStringLiteral("serial")),
             QStringLiteral("007"));
    QCOMPARE(result.points, 2);
}

void ContestDefinitionTest::awardsOnlyNewMultipliers()
{
    const auto definition = loadDefinition(GridContestYaml);
    logger::ContestEvaluationContext context;
    context.workedMultiplierKeys.insert(QStringLiteral("exchange:grid:FN20@20m"));
    context.resolvedMultiplierValues.insert(QStringLiteral("prefix"),
                                            QStringLiteral("W1"));

    const auto result = logger::ContestEngine().evaluate(
        definition, QStringLiteral("W1AW"), QStringLiteral("20m"),
        QStringLiteral("CW"),
        {{QStringLiteral("grid"), QStringLiteral("FN20")}},
        context);
    QVERIFY(result.valid);
    QCOMPARE(result.points, 3);
    QCOMPARE(result.newMultiplierKeys,
             QStringList({QStringLiteral("prefix:W1")}));

    const auto unresolved = logger::ContestEngine().evaluate(
        definition, QStringLiteral("W1AW"), QStringLiteral("20m"),
        QStringLiteral("CW"), {{QStringLiteral("grid"), QStringLiteral("FN20")}});
    QVERIFY(unresolved.valid);
    QVERIFY(unresolved.newMultiplierKeys.contains(QStringLiteral("prefix:W1")));
    QVERIFY(unresolved.warnings.isEmpty());
}

void ContestDefinitionTest::validatesOperatorSentExchange()
{
    auto definition = loadDefinition(GridContestYaml);
    logger::ExchangeFieldDefinition zone;
    zone.name = QStringLiteral("zone");
    zone.label = QStringLiteral("CQ Zone (station)");
    zone.type = logger::ExchangeFieldType::Integer;
    zone.minimum = 1;
    zone.maximum = 40;
    definition.sentExchange.append(zone);

    const QMap<QString, QString> received{
        {QStringLiteral("grid"), QStringLiteral("FN20")}
    };
    const auto missing = logger::ContestEngine().evaluate(
        definition, QStringLiteral("W1AW"), QStringLiteral("20m"),
        QStringLiteral("CW"), received);
    QVERIFY(!missing.valid);
    QVERIFY(std::any_of(missing.issues.cbegin(), missing.issues.cend(),
                        [](const logger::ContestValidationIssue &issue) {
                            return issue.field == QStringLiteral("sent.zone");
                        }));

    const auto supplied = logger::ContestEngine().evaluate(
        definition, QStringLiteral("W1AW"), QStringLiteral("20m"),
        QStringLiteral("CW"), received, {},
        std::nullopt, {{QStringLiteral("zone"), QStringLiteral("5")}});
    QVERIFY(supplied.valid);
    QCOMPARE(supplied.sentExchange.value(QStringLiteral("zone")),
             QStringLiteral("5"));
}

void ContestDefinitionTest::serializesOnlineScoreboardSnapshot()
{
    const auto definition = loadExample(QStringLiteral("cqww-ssb.yaml"));
    logger::Qso qso;
    qso.id = 1;
    qso.callsign = QStringLiteral("DL1ABC");
    qso.band = QStringLiteral("20m");
    qso.mode = QStringLiteral("SSB");
    qso.points = 3;
    qso.timestampUtc = QDateTime::fromSecsSinceEpoch(100).toUTC();
    qso.receivedExchangeFields.insert(QStringLiteral("zone"), QStringLiteral("14"));
    const auto score = logger::ContestEngine().score(
        definition, {qso}, [](const logger::Qso &) {
            return QMap<QString, QString>{{QStringLiteral("dxcc"), QStringLiteral("DL")}};
        });
    logger::Contest contest;
    contest.stationCallsign = QStringLiteral("SP6ABC");
    contest.properties = {{QStringLiteral("OPERATORS"), QStringLiteral("SP6ABC, SP6XYZ")},
                          {QStringLiteral("CLUB"), QStringLiteral("A & B")},
                          {QStringLiteral("CATEGORY-MODE"), QStringLiteral("SSB")}};
    logger::Station station;
    station.callsign = QStringLiteral("SP6OTHER");
    station.grid = QStringLiteral("JO80ab");
    const QDateTime timestamp = QDateTime::fromString(
        QStringLiteral("2026-10-25T10:00:00Z"), Qt::ISODate);
    QString error;
    const auto snapshot = logger::OnlineScoreboard::snapshot(
        definition, contest, station, score, timestamp, &error);
    QVERIFY2(snapshot.has_value(), qPrintable(error));
    const QByteArray xml = logger::OnlineScoreboard::toXml(*snapshot, QStringLiteral("0.2.0"));
    QXmlStreamReader reader(xml);
    QMap<QString, QString> values;
    while (!reader.atEnd()) {
        reader.readNext();
        if (!reader.isStartElement()) {
            continue;
        }
        const QString name = reader.name().toString();
        if (name == QStringLiteral("class")) {
            values.insert(QStringLiteral("class.mode"),
                          reader.attributes().value(QStringLiteral("mode")).toString());
        } else if (name == QStringLiteral("qso") || name == QStringLiteral("point")
                   || name == QStringLiteral("mult")) {
            const auto attributes = reader.attributes();
            const QString key = name + QLatin1Char(':')
                + attributes.value(QStringLiteral("band")).toString() + QLatin1Char(':')
                + attributes.value(QStringLiteral("mode")).toString() + QLatin1Char(':')
                + attributes.value(QStringLiteral("type")).toString();
            QVERIFY(!values.contains(key));
            values.insert(key, reader.readElementText());
        } else if (name == QStringLiteral("contest") || name == QStringLiteral("call")
                   || name == QStringLiteral("ops") || name == QStringLiteral("club")
                   || name == QStringLiteral("grid6") || name == QStringLiteral("score")
                   || name == QStringLiteral("timestamp")) {
            values.insert(name, reader.readElementText());
        }
    }
    QVERIFY2(!reader.hasError(), qPrintable(reader.errorString()));
    QCOMPARE(values.value(QStringLiteral("contest")), QStringLiteral("CQ-WW-SSB"));
    QCOMPARE(values.value(QStringLiteral("call")), QStringLiteral("SP6ABC"));
    QCOMPARE(values.value(QStringLiteral("ops")), QStringLiteral("SP6ABC,SP6XYZ"));
    QCOMPARE(values.value(QStringLiteral("club")), QStringLiteral("A & B"));
    QCOMPARE(values.value(QStringLiteral("grid6")), QStringLiteral("JO80AB"));
    QCOMPARE(values.value(QStringLiteral("class.mode")), QStringLiteral("PH"));
    QCOMPARE(values.value(QStringLiteral("qso:20:PH:")), QStringLiteral("1"));
    QCOMPARE(values.value(QStringLiteral("point:20:PH:")), QStringLiteral("3"));
    QCOMPARE(values.value(QStringLiteral("mult:20:PH:zone")), QStringLiteral("1"));
    QCOMPARE(values.value(QStringLiteral("mult:total:ALL:country")), QStringLiteral("1"));
    QCOMPARE(values.value(QStringLiteral("score")), QStringLiteral("6"));
    QCOMPARE(values.value(QStringLiteral("timestamp")), QStringLiteral("2026-10-25 10:00:00"));

    auto unsupported = definition;
    unsupported.id = QStringLiteral("unknown");
    QVERIFY(!logger::OnlineScoreboard::snapshot(
        unsupported, contest, station, score, timestamp, &error));
    QVERIFY(!error.isEmpty());
}

void ContestDefinitionTest::validatesOnlineScoreboardMappings()
{
    const QDateTime now = QDateTime::fromString(QStringLiteral("2026-10-25T10:00:00Z"),
                                                Qt::ISODate);
    logger::Station station;
    station.callsign = QStringLiteral("SP6ABC");
    logger::Contest contest;
    for (const QString &file : {QStringLiteral("cqww-cw.yaml"),
                                QStringLiteral("cqww-ssb.yaml"),
                                QStringLiteral("cqwpx-cw.yaml"),
                                QStringLiteral("cqwpx-ssb.yaml")}) {
        const auto definition = loadExample(file);
        const bool phone = file.contains(QStringLiteral("ssb"));
        const bool wpx = file.contains(QStringLiteral("wpx"));
        logger::Qso first;
        first.id = 1;
        first.callsign = QStringLiteral("DL1ABC");
        first.band = QStringLiteral("20m");
        first.mode = phone ? QStringLiteral("SSB") : QStringLiteral("CW");
        first.points = 3;
        first.timestampUtc = now;
        first.receivedExchangeFields.insert(QStringLiteral("zone"), QStringLiteral("14"));
        logger::Qso second = first;
        second.id = 2;
        second.callsign = QStringLiteral("DK2ABC");
        second.mode = phone ? QStringLiteral("USB") : QStringLiteral("CW");
        second.timestampUtc = now.addSecs(1);
        logger::Qso duplicate = first;
        duplicate.id = 3;
        duplicate.timestampUtc = now.addSecs(2);
        logger::Qso invalid = first;
        invalid.id = 4;
        invalid.invalid = true;
        const auto score = logger::ContestEngine().score(
            definition, {first, second, duplicate, invalid}, [](const logger::Qso &) {
                return QMap<QString, QString>{{QStringLiteral("dxcc"), QStringLiteral("DL")}};
            });
        QString error;
        const auto snapshot = logger::OnlineScoreboard::snapshot(
            definition, contest, station, score, now, &error);
        QVERIFY2(snapshot.has_value(), qPrintable(file + QStringLiteral(": ") + error));
        QCOMPARE(snapshot->callsign, station.callsign);
        const QByteArray xml = logger::OnlineScoreboard::toXml(*snapshot, QStringLiteral("test"));
        QXmlStreamReader reader(xml);
        QMap<QString, QString> values;
        while (!reader.atEnd()) {
            reader.readNext();
            if (!reader.isStartElement()) {
                continue;
            }
            const QString name = reader.name().toString();
            if (name != QStringLiteral("qso") && name != QStringLiteral("point")
                && name != QStringLiteral("mult")) {
                continue;
            }
            const auto attributes = reader.attributes();
            const QString key = name + QLatin1Char(':')
                + attributes.value(QStringLiteral("band")).toString() + QLatin1Char(':')
                + attributes.value(QStringLiteral("mode")).toString() + QLatin1Char(':')
                + attributes.value(QStringLiteral("type")).toString();
            QVERIFY(!values.contains(key));
            values.insert(key, reader.readElementText());
        }
        QVERIFY2(!reader.hasError(), qPrintable(reader.errorString()));
        const QString mode = phone ? QStringLiteral("PH") : QStringLiteral("CW");
        QCOMPARE(values.value(QStringLiteral("qso:20:") + mode + QLatin1Char(':')),
                 QStringLiteral("3"));
        QCOMPARE(values.value(QStringLiteral("point:20:") + mode + QLatin1Char(':')),
                 QStringLiteral("6"));
        QCOMPARE(values.value(QStringLiteral("mult:total:ALL:")
                                  + (wpx ? QStringLiteral("wpxprefix")
                                         : QStringLiteral("country"))),
                 wpx ? QStringLiteral("2") : QStringLiteral("1"));
        QCOMPARE(score.finalScore, 12);

        auto modified = definition;
        modified.multipliers[0].perMode = true;
        QVERIFY(!logger::OnlineScoreboard::snapshot(modified, contest, station, score, now, &error));
        QVERIFY(!error.isEmpty());
        auto incomplete = score;
        incomplete.unresolvedMultiplierKeys.append(QStringLiteral("dxcc:UNKNOWN"));
        QVERIFY(!logger::OnlineScoreboard::snapshot(definition, contest, station, incomplete,
                                                    now, &error));
        auto badContest = contest;
        badContest.properties.insert(QStringLiteral("CATEGORY-TRANSMITTER"),
                                     QStringLiteral("SWL"));
        QVERIFY(!logger::OnlineScoreboard::snapshot(definition, badContest, station, score,
                                                    now, &error));
        badContest.properties.clear();
        badContest.properties.insert(QStringLiteral("OPERATORS"), QStringLiteral("SP6ABC, BAD!"));
        QVERIFY(!logger::OnlineScoreboard::snapshot(definition, badContest, station, score,
                                                    now, &error));
        QVERIFY(!logger::OnlineScoreboard::snapshot(definition, contest, station, score,
                                                    QDateTime(), &error));
        auto badScore = score;
        badScore.perBandMode[QStringLiteral("6m")][QStringLiteral("CW")].qsos = 1;
        QVERIFY(!logger::OnlineScoreboard::snapshot(definition, contest, station, badScore,
                                                    now, &error));
    }
    const auto wae = loadExample(QStringLiteral("wae-cw.yaml"));
    QString error;
    QVERIFY(!logger::OnlineScoreboard::snapshot(wae, contest, station, {}, now, &error));
    QVERIFY(!error.isEmpty());
}

void ContestDefinitionTest::scoresByBandModeAndMultiplierField()
{
    auto definition = loadDefinition(GridContestYaml);
    definition.multipliers.append(
        {QStringLiteral("exchange"), QStringLiteral("state"), true});
    logger::Qso first;
    first.id = 1;
    first.callsign = QStringLiteral("W1AA");
    first.band = QStringLiteral(" 20M ");
    first.mode = QStringLiteral(" cw ");
    first.timestampUtc = QDateTime::fromSecsSinceEpoch(1).toUTC();
    first.receivedExchangeFields = {{QStringLiteral("grid"), QStringLiteral("FN20")},
                                    {QStringLiteral("state"), QStringLiteral("PA")}};
    logger::Qso duplicate = first;
    duplicate.id = 2;
    duplicate.timestampUtc = first.timestampUtc.addSecs(1);
    logger::Qso otherMode = first;
    otherMode.id = 3;
    otherMode.callsign = QStringLiteral("K2BB");
    otherMode.mode = QStringLiteral("SSB");
    otherMode.timestampUtc = first.timestampUtc.addSecs(2);
    logger::Qso invalid = first;
    invalid.id = 4;
    invalid.callsign = QStringLiteral("K3CC");
    invalid.invalid = true;

    const logger::ContestEngine engine;
    const auto score = engine.score(definition, {first, duplicate, otherMode, invalid});
    const auto cw = score.perBandMode.value(QStringLiteral("20m")).value(QStringLiteral("CW"));
    const auto ssb = score.perBandMode.value(QStringLiteral("20m")).value(QStringLiteral("SSB"));
    QCOMPARE(cw.qsos, 2);
    QCOMPARE(ssb.qsos, 1);
    QCOMPARE(cw.points, 3);
    QCOMPARE(ssb.points, 3);
    QCOMPARE(cw.points + ssb.points, score.totalPoints);
    QCOMPARE(cw.multipliers + ssb.multipliers, score.totalMultipliers);
    QCOMPARE(score.totalQsos, 3);
    QCOMPARE(score.perBand.value(QStringLiteral("20m")).qsos, cw.qsos + ssb.qsos);
    QCOMPARE(score.perMode.value(QStringLiteral("CW")).points, cw.points);
    QCOMPARE(score.multiplierCountsByField.value(QStringLiteral("exchange"))
                 .value(QStringLiteral("grid")), 1);
    QCOMPARE(score.multiplierCountsByField.value(QStringLiteral("exchange"))
                 .value(QStringLiteral("state")), 1);
    QCOMPARE(cw.multiplierCountsByField.value(QStringLiteral("exchange"))
                 .value(QStringLiteral("grid")), 1);
    QCOMPARE(cw.multiplierCountsByField.value(QStringLiteral("exchange"))
                 .value(QStringLiteral("state")), 1);

    otherMode.band = QStringLiteral("40m");
    const auto edited = engine.score(definition, {first, duplicate, otherMode, invalid});
    QCOMPARE(edited.perBandMode.value(QStringLiteral("40m"))
                 .value(QStringLiteral("SSB")).qsos, 1);
    QVERIFY(!edited.perBandMode.value(QStringLiteral("20m")).contains(QStringLiteral("SSB")));
    QCOMPARE(edited.perBandMode.value(QStringLiteral("20m"))
                 .value(QStringLiteral("CW")).multipliers
                 + edited.perBandMode.value(QStringLiteral("40m"))
                       .value(QStringLiteral("SSB")).multipliers,
             edited.totalMultipliers);
}

void ContestDefinitionTest::rebuildsMultiplierContextAndScores()
{
    auto definition = loadDefinition(GridContestYaml);
    definition.bands.append(QStringLiteral("40m"));
    QVector<logger::Qso> qsos;
    const auto addQso = [&qsos](const QString &call, const QString &band,
                                const QString &grid, int seconds) {
        logger::Qso qso;
        qso.callsign = call;
        qso.band = band;
        qso.mode = QStringLiteral("CW");
        qso.timestampUtc = QDateTime::fromSecsSinceEpoch(seconds).toUTC();
        qso.receivedExchangeFields.insert(QStringLiteral("grid"), grid);
        qsos.append(qso);
    };
    addQso(QStringLiteral("W1AA"), QStringLiteral("20m"), QStringLiteral("FN20"), 1);
    addQso(QStringLiteral("W1BB"), QStringLiteral("20m"), QStringLiteral("FN20"), 2);
    addQso(QStringLiteral("K2CC"), QStringLiteral("40m"), QStringLiteral("FN20"), 3);
    qsos[0].id = 101;
    qsos[1].id = 102;
    qsos[2].id = 103;
    for (logger::Qso &qso : qsos) {
        qso.receivedExchangeFields.insert(QStringLiteral("state"), QStringLiteral("FN20"));
    }
    logger::ExchangeFieldDefinition stateField;
    stateField.name = QStringLiteral("state");
    stateField.type = logger::ExchangeFieldType::Text;
    definition.receivedExchange.append(stateField);
    definition.multipliers.append(
        {QStringLiteral("exchange"), QStringLiteral("state"), true});

    const logger::ContestEngine engine;
    const auto context = engine.buildContext(
        definition, {qsos.at(0), qsos.at(1)});
    QVERIFY(context.workedMultiplierKeys.contains(
        QStringLiteral("exchange:grid:FN20@20m")));
    QVERIFY(context.workedMultiplierKeys.contains(QStringLiteral("prefix:W1")));
    const auto second = engine.evaluate(
        definition, qsos.at(1).callsign, qsos.at(1).band, qsos.at(1).mode,
        qsos.at(1).receivedExchangeFields, engine.buildContext(definition, {qsos.at(0)}));
    QVERIFY(second.newMultiplierKeys.isEmpty());

    const auto score = engine.score(definition, qsos);
    QCOMPARE(score.totalQsos, 3);
    QCOMPARE(score.totalPoints, 9);
    QCOMPARE(score.totalMultipliers, 6);
    QCOMPARE(score.multiplierCounts.value(QStringLiteral("exchange")), 4);
    QCOMPARE(score.multiplierCounts.value(QStringLiteral("prefix")), 2);
    QCOMPARE(score.finalScore, 54);
    QCOMPARE(score.perBand.value(QStringLiteral("20m")).multipliers, 3);
    QCOMPARE(score.perBand.value(QStringLiteral("40m")).multipliers, 3);
    QCOMPARE(score.newMultipliersByQsoId.value(101), 3);
    QCOMPARE(score.newMultipliersByQsoId.value(102), 0);
    QCOMPARE(score.newMultipliersByQsoId.value(103), 3);
    QCOMPARE(engine.multiplierKeys(definition, qsos.first()).size(), 3);

    const auto sameValue = engine.evaluate(
        definition, QStringLiteral("W2ZZ"), QStringLiteral("20m"),
        QStringLiteral("CW"), {{QStringLiteral("grid"), QStringLiteral("FN20")},
                                {QStringLiteral("state"), QStringLiteral("FN20")}});
    QVERIFY(sameValue.newMultiplierKeys.contains(
        QStringLiteral("exchange:grid:FN20@20m")));
    QVERIFY(sameValue.newMultiplierKeys.contains(
        QStringLiteral("exchange:state:FN20@20m")));

    qsos[0].points = 7;
    const auto storedPoints = engine.score(definition, qsos);
    QCOMPARE(storedPoints.totalPoints, 13);
    QCOMPARE(storedPoints.finalScore, 78);
    const auto rescored = engine.rescore(definition, qsos);
    QCOMPARE(rescored.at(0).points, 3);
    QCOMPARE(engine.score(definition, rescored).totalPoints, 9);
}

void ContestDefinitionTest::rescoringUsesChronologyAndLocation()
{
    logger::ContestDefinition definition;
    definition.qsoPoints = 1;
    definition.multipliers.append({QStringLiteral("dxcc"), {}, false});
    definition.qsoPointRules.append({5, {{QStringLiteral("continent"), QStringLiteral("NA")},
                                         {QStringLiteral("new_multiplier"), QStringLiteral("true")}}});
    definition.qsoPointRules.append({0, {{QStringLiteral("continent"), QStringLiteral("EU")}}});
    QVector<logger::Qso> qsos(4);
    for (qsizetype index = 0; index < qsos.size(); ++index) {
        qsos[index].id = index + 1;
        qsos[index].callsign = index == 2 ? QStringLiteral("W1AA")
            : index == 3 ? QStringLiteral("DL1AA") : QStringLiteral("W%1AA").arg(index + 1);
        qsos[index].band = QStringLiteral("20m");
        qsos[index].mode = QStringLiteral("CW");
        qsos[index].timestampUtc = QDateTime::fromSecsSinceEpoch(index + 1).toUTC();
        qsos[index].points = 9;
    }
    const auto resolver = [](const logger::Qso &qso) {
        const bool european = qso.callsign.startsWith(QStringLiteral("DL"));
        return QMap<QString, QString>{
            {QStringLiteral("continent"), european ? QStringLiteral("EU") : QStringLiteral("NA")},
            {QStringLiteral("dxcc"), european ? QStringLiteral("Germany") : QStringLiteral("United States")}};
    };
    std::reverse(qsos.begin(), qsos.end());
    const auto rescored = logger::ContestEngine().rescore(definition, qsos, resolver);
    QCOMPARE(rescored.at(0).points, 0);
    QCOMPARE(rescored.at(1).points, 0);
    QCOMPARE(rescored.at(2).points, 1);
    QCOMPARE(rescored.at(3).points, 5);
    QCOMPARE(logger::ContestEngine().score(definition, rescored, resolver).totalPoints, 6);
    qsos[3].invalid = true;
    const auto withInvalid = logger::ContestEngine().rescore(definition, qsos, resolver);
    QCOMPARE(withInvalid.at(3).points, 0);
    QCOMPARE(withInvalid.at(2).points, 5);
}

void ContestDefinitionTest::generatesNextSerialFromStoredValues()
{
    const auto definition = loadDefinition(SerialContestYaml);
    QVector<logger::Qso> qsos(4);
    qsos[0].sentExchangeFields.insert(QStringLiteral("serial"), QStringLiteral("007"));
    qsos[1].sentExchangeFields.insert(QStringLiteral("serial"), QStringLiteral("021"));
    qsos[2].sentExchangeFields.insert(QStringLiteral("serial"), QStringLiteral("bad"));
    qsos[3].sentExchange = QStringLiteral("599 045");
    QCOMPARE(logger::ContestEngine().nextSerialNumber(definition, qsos), 46);
    qsos[3].sentExchange = QStringLiteral("599 006");
    QCOMPARE(logger::ContestEngine().nextSerialNumber(definition, qsos), 22);

    const auto evaluated = logger::ContestEngine().evaluate(
        definition, QStringLiteral("K1ABC"), QStringLiteral("20m"),
        QStringLiteral("CW"), {{QStringLiteral("report"), QStringLiteral("599")}},
        logger::ContestEngine().buildContext(definition, qsos));
    QCOMPARE(evaluated.serialNumber, 22);
}

void ContestDefinitionTest::calculatesWpxPrefixes()
{
    QCOMPARE(logger::ContestEngine::wpxPrefix(QStringLiteral("K1ABC")),
             QStringLiteral("K1"));
    QCOMPARE(logger::ContestEngine::wpxPrefix(QStringLiteral("DL/K1ABC")),
             QStringLiteral("K1"));
    QCOMPARE(logger::ContestEngine::wpxPrefix(QStringLiteral("K1ABC/P")),
             QStringLiteral("K1"));
    QCOMPARE(logger::ContestEngine::wpxPrefix(QStringLiteral("K1ABC/4")),
             QStringLiteral("K4"));
    QCOMPARE(logger::ContestEngine::wpxPrefix(QStringLiteral("GMM")),
             QStringLiteral("GMM0"));
}

void ContestDefinitionTest::exposesCallsignValidation()
{
    QVERIFY(logger::ContestEngine::isValidCallsign(QStringLiteral(" k1abc/p ")));
    QVERIFY(!logger::ContestEngine::isValidCallsign(QStringLiteral("bad!")));
}

void ContestDefinitionTest::validatesConditionalExchangeAndQsoPointRules()
{
    const auto definition = loadDefinition(QStringLiteral(R"yaml(
schema_version: 1
id: conditional-scoring
name: Conditional scoring
bands: [20m, 40m]
modes: [CW]
exchange:
  sent:
    - {name: report, type: rst, default: "599"}
  received:
    - {name: report, type: rst}
    - name: state
      type: text
      required: false
      required_when:
        continent: NA
scoring:
  qso_points: 1
  qso_point_rules:
    - points: 5
      when:
        continent: NA
        band: 20m
    - points: 3
      when:
        country: United States
)yaml"));

    logger::ContestEvaluationContext context;
    context.resolvedMultiplierValues = {
        {QStringLiteral("continent"), QStringLiteral("NA")},
        {QStringLiteral("dxcc"), QStringLiteral("United States")}
    };
    const auto missingRequiredField = logger::ContestEngine().evaluate(
        definition, QStringLiteral("W1AW"), QStringLiteral("20m"),
        QStringLiteral("CW"),
        {{QStringLiteral("report"), QStringLiteral("599")}}, context);
    QVERIFY(!missingRequiredField.valid);
    QVERIFY(std::any_of(
        missingRequiredField.issues.cbegin(), missingRequiredField.issues.cend(),
        [](const logger::ContestValidationIssue &issue) {
            return issue.field == QStringLiteral("received.state");
        }));

    const auto twentyMeters = logger::ContestEngine().evaluate(
        definition, QStringLiteral("W1AW"), QStringLiteral("20m"),
        QStringLiteral("CW"),
        {{QStringLiteral("report"), QStringLiteral("599")},
         {QStringLiteral("state"), QStringLiteral("NY")}},
        context);
    QVERIFY(twentyMeters.valid);
    QCOMPARE(twentyMeters.points, 5);

    auto otherContinent = context;
    otherContinent.resolvedMultiplierValues.insert(
        QStringLiteral("continent"), QStringLiteral("EU"));
    const auto fortyMeters = logger::ContestEngine().evaluate(
        definition, QStringLiteral("W1AW"), QStringLiteral("40m"),
        QStringLiteral("CW"),
        {{QStringLiteral("report"), QStringLiteral("599")}},
        otherContinent);
    QVERIFY(fortyMeters.valid);
    QCOMPARE(fortyMeters.points, 3);

    logger::Qso qso;
    qso.callsign = QStringLiteral("W1AW");
    qso.band = QStringLiteral("20m");
    qso.mode = QStringLiteral("CW");
    qso.timestampUtc = QDateTime::fromSecsSinceEpoch(1).toUTC();
    qso.receivedExchangeFields = {
        {QStringLiteral("report"), QStringLiteral("599")},
        {QStringLiteral("state"), QStringLiteral("NY")}
    };
    const auto score = logger::ContestEngine().score(
        definition, {qso}, [&context](const logger::Qso &) {
            return context.resolvedMultiplierValues;
        });
    QCOMPARE(score.totalPoints, 5);
}

void ContestDefinitionTest::scoresLocationRulesAndStationDependentExchange()
{
    const auto definition = loadDefinition(QStringList{
        QStringLiteral("schema_version: 1"),
        QStringLiteral("id: station-scoring"),
        QStringLiteral("name: Station scoring"),
        QStringLiteral("bands: [20m]"),
        QStringLiteral("modes: [CW, SSB]"),
        QStringLiteral("exchange:"),
        QStringLiteral("  sent:"),
        QStringLiteral("    - {name: report, type: rst, default: \"599\"}"),
        QStringLiteral("    - name: state"),
        QStringLiteral("      type: text"),
        QStringLiteral("      when:"),
        QStringLiteral("        station.country: Poland"),
        QStringLiteral("    - name: province"),
        QStringLiteral("      type: text"),
        QStringLiteral("      when:"),
        QStringLiteral("        station.country: Canada"),
        QStringLiteral("  received:"),
        QStringLiteral("    - {name: report, type: rst}"),
        QStringLiteral("scoring:"),
        QStringLiteral("  qso_points: 1"),
        QStringLiteral("  qso_point_rules:"),
        QStringLiteral("    - {points: 5, when: {same_country: true}}"),
        QStringLiteral("    - {points: 3, when: {same_continent: true}}"),
        QStringLiteral("  multipliers:"),
        QStringLiteral("    - {type: country, per_mode: true}")}
                                               .join(QLatin1Char('\n')));

    logger::ContestEvaluationContext context;
    context.resolvedMultiplierValues
        = {{QStringLiteral("dxcc"), QStringLiteral("Poland")},
           {QStringLiteral("continent"), QStringLiteral("EU")},
           {QStringLiteral("station.dxcc"), QStringLiteral("Poland")},
           {QStringLiteral("station.continent"), QStringLiteral("EU")},
           {QStringLiteral("same_country"), QStringLiteral("true")},
           {QStringLiteral("same_continent"), QStringLiteral("true")},
           {QStringLiteral("country"), QStringLiteral("Poland")}};
    const auto localQso = logger::ContestEngine().evaluate(
        definition, QStringLiteral("SP9ABC"), QStringLiteral("20m"),
        QStringLiteral("CW"),
        {{QStringLiteral("report"), QStringLiteral("599")}}, context,
        std::nullopt,
        {{QStringLiteral("state"), QStringLiteral("MA")},
         {QStringLiteral("province"), QStringLiteral("ON")}});
    QVERIFY(localQso.valid);
    QCOMPARE(localQso.points, 5);
    QCOMPARE(localQso.sentExchange.value(QStringLiteral("state")),
             QStringLiteral("MA"));
    QVERIFY(!localQso.sentExchange.contains(QStringLiteral("province")));

    auto remoteContext = context;
    remoteContext.resolvedMultiplierValues.insert(
        QStringLiteral("same_country"), QStringLiteral("false"));
    const auto remoteQso = logger::ContestEngine().evaluate(
        definition, QStringLiteral("DL1ABC"), QStringLiteral("20m"),
        QStringLiteral("CW"),
        {{QStringLiteral("report"), QStringLiteral("599")}}, remoteContext,
        std::nullopt, {{QStringLiteral("state"), QStringLiteral("MA")}});
    QVERIFY(remoteQso.valid);
    QCOMPARE(remoteQso.points, 3);

    QVector<logger::Qso> qsos(2);
    qsos[0].id = 1;
    qsos[0].callsign = QStringLiteral("DL1ABC");
    qsos[0].band = QStringLiteral("20m");
    qsos[0].mode = QStringLiteral("CW");
    qsos[0].timestampUtc = QDateTime::fromSecsSinceEpoch(1).toUTC();
    qsos[1] = qsos[0];
    qsos[1].id = 2;
    qsos[1].callsign = QStringLiteral("JA1ABC");
    qsos[1].mode = QStringLiteral("SSB");
    qsos[1].timestampUtc = QDateTime::fromSecsSinceEpoch(2).toUTC();
    const auto score = logger::ContestEngine().score(
        definition, qsos, [&context](const logger::Qso &) {
            return context.resolvedMultiplierValues;
        });
    QCOMPARE(score.totalMultipliers, 2);
    QCOMPARE(score.perMode.value(QStringLiteral("CW")).multipliers, 1);
    QCOMPARE(score.perMode.value(QStringLiteral("SSB")).multipliers, 1);
    QVERIFY(score.multiplierCounts.value(QStringLiteral("country")) == 2);

    const auto missingStationLocation = logger::ContestEngine().evaluate(
        definition, QStringLiteral("SP9ABC"), QStringLiteral("20m"),
        QStringLiteral("CW"),
        {{QStringLiteral("report"), QStringLiteral("599")}});
    QVERIFY(!missingStationLocation.valid);
}

void ContestDefinitionTest::rejectsUnknownConditionalRuleFields()
{
    const QString yaml = QStringLiteral(R"yaml(
schema_version: 1
id: invalid-condition
name: Invalid condition
bands: [20m]
modes: [CW]
exchange:
  sent:
    - {name: report, type: rst, default: "599"}
  received:
    - {name: report, type: rst}
scoring:
  qso_points: 1
  qso_point_rules:
    - points: 5
      when:
        dxcc_group: NA
)yaml");
    logger::ContestDefinition definition;
    QString error;
    QVERIFY(!logger::ContestDefinitionLoader().loadText(
        yaml, QStringLiteral("invalid-condition.yaml"), definition, &error));
    QVERIFY(
        error.contains(QStringLiteral("unsupported condition 'dxcc_group'")));
}

QTEST_GUILESS_MAIN(ContestDefinitionTest)

#include "test_contest_definitions.moc"
