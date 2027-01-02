// SPDX-License-Identifier: GPL-3.0-only
/*
 * Copyright (C) 2026 Marcin SP6MI.
 */

#include "logger/data/sqlite_repository.h"
#include "logger/data/application_data.h"
#include "logger/contest/contest_definition_loader.h"
#include "logger/ui/main_window.h"
#include "logger/ui/appearance_settings.h"
#include "logger/ui/appearance_dialog.h"
#include "logger/ui/new_log_dialog.h"
#include "logger/network/sync_client.h"
#include "logger/network/sync_server.h"
#include "logger/network/station_presence.h"
#include "logger/network/online_score_publisher.h"
#include "logger/network/gtty_client.h"

#include <QElapsedTimer>
#include <QApplication>
#include <QAction>
#include <QCheckBox>
#include <QColor>
#include <QColorDialog>
#include <QClipboard>
#include <QCryptographicHash>
#include <QComboBox>
#include <QCheckBox>
#include <QDateEdit>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QEvent>
#include <QJsonDocument>
#include <QFrame>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetrics>
#include <QDir>
#include <QJsonArray>
#include <QGroupBox>
#include <QHostInfo>
#include <QHeaderView>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMenu>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPlainTextEdit>
#include <QProcess>
#include <QRegularExpression>
#include <QPalette>
#include <QPushButton>
#include <QSpinBox>
#include <QStatusBar>
#include <QSettings>
#include <QScopeGuard>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalSpy>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTableWidget>
#include <QTextBrowser>
#include <QTemporaryDir>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>
#include <QTimer>
#include <QTranslator>
#include <QUuid>
#include <QWheelEvent>
#include <QXmlStreamReader>

#include <functional>
#include <algorithm>
#include <memory>
#include <cstring>
#include <utility>

using namespace logger;

#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define LOGGER_UI_ADDRESS_SANITIZER 1
#endif
#endif

class FakeGtty final : public QTcpServer {
public:
    QString call;
    QString exchange;
    QStringList requests;
    QStringList arguments;
    QString mode = QStringLiteral("RTTY");
    bool faultMacro = false;
    bool faultAbort = false;
    bool holdMacro = false;
    bool holdMode = false;
    bool noClickInterface = false;
    bool overflow = false;
    QString nextClickResponse;
    QString session = QStringLiteral("a1");
    QVector<QPair<QString, QString>> clicks;
    QPointer<QTcpSocket> pending;
    QByteArray pendingResponse;

    void click(const QString &kind, const QString &word)
    {
        clicks.append({kind, word});
    }

    QString clickResponse(const QString &cursor)
    {
        if (!nextClickResponse.isEmpty()) return std::exchange(nextClickResponse, QString());
        QString state = QStringLiteral("ok");
        int since = 0;
        if (cursor.isEmpty()) state = QStringLiteral("initial");
        else if (!cursor.startsWith(session + QLatin1Char(':'))) state = QStringLiteral("reset");
        else if (overflow) { state = QStringLiteral("overflow"); overflow = false; }
        else since = cursor.mid(session.size() + 1).toInt();
        QString result = QStringLiteral("v1|%1|%2|%3").arg(session).arg(clicks.size()).arg(state);
        if (state == QLatin1String("ok")) {
            for (int i = since; i < clicks.size(); ++i)
                result += QStringLiteral("\n%1|%2|%3")
                              .arg(i + 1).arg(clicks.at(i).first, clicks.at(i).second);
        }
        return result;
    }

    void releaseMacro()
    {
        if (pending) {
            pending->write(pendingResponse);
            pending->disconnectFromHost();
            pending.clear();
        }
    }

    FakeGtty()
    {
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *socket = nextPendingConnection()) {
                auto data = std::make_shared<QByteArray>();
                connect(socket, &QTcpSocket::readyRead, socket, [this, socket, data] {
                    data->append(socket->readAll());
                    const int end = data->indexOf("\r\n\r\n");
                    if (end < 0) return;
                    const QRegularExpression lengthExpression(
                        QStringLiteral("Content-Length:\\s*(\\d+)"),
                        QRegularExpression::CaseInsensitiveOption);
                    const auto match = lengthExpression.match(QString::fromLatin1(data->left(end)));
                    if (!match.hasMatch() || data->size() < end + 4 + match.captured(1).toInt()) return;
                    QXmlStreamReader xml(data->mid(end + 4));
                    QString method;
                    QString argument;
                    while (!xml.atEnd()) {
                        xml.readNext();
                        if (xml.isStartElement() && xml.name() == QLatin1String("methodName")) {
                            method = xml.readElementText();
                        } else if (xml.isStartElement() && xml.name() == QLatin1String("value")) {
                            argument = xml.readElementText(QXmlStreamReader::IncludeChildElements);
                        }
                    }
                    requests.append(method);
                    arguments.append(argument);
                    QString result;
                    if (method == QLatin1String("fldigi.name")) result = QStringLiteral("gtty");
                    if (method == QLatin1String("modem.get_mode")) result = mode;
                    if (method == QLatin1String("log.get_call")) result = call;
                    if (method == QLatin1String("log.get_exchange")) result = exchange;
                    if (method == QLatin1String("main.get_trx_state")) result = QStringLiteral("RX");
                    if (method == QLatin1String("gtty.get_contest_clicks")) result = clickResponse(argument);
                    if (method == QLatin1String("log.set_call")) call = argument;
                    const bool mutating = method.startsWith(QLatin1String("log.set_"))
                        || method == QLatin1String("gtty.transmit_text")
                        || method.startsWith(QLatin1String("gtty.live_"))
                        || method == QLatin1String("main.abort");
                    QByteArray response = QByteArrayLiteral("<methodResponse><params><param><value>")
                        + (mutating ? QByteArrayLiteral("<nil/>") : result.toHtmlEscaped().toUtf8())
                        + QByteArrayLiteral("</value></param></params></methodResponse>");
                    if ((faultMacro && method == QLatin1String("gtty.transmit_text"))
                        || (faultAbort && method == QLatin1String("main.abort"))
                        || (noClickInterface && method == QLatin1String("gtty.get_contest_clicks"))) {
                        response = QByteArrayLiteral("<methodResponse><fault><value><struct>"
                                                     "<member><name>faultString</name><value>failure</value></member>"
                                                     "</struct></value></fault></methodResponse>");
                    }
                    const QByteArray http = "HTTP/1.1 200 OK\r\nContent-Type: text/xml\r\nConnection: close\r\nContent-Length: "
                        + QByteArray::number(response.size()) + "\r\n\r\n" + response;
                    if ((holdMacro && method == QLatin1String("gtty.transmit_text"))
                        || (holdMode && method == QLatin1String("modem.get_mode"))) {
                        pending = socket;
                        pendingResponse = http;
                        return;
                    }
                    socket->write(http);
                    socket->disconnectFromHost();
                });
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
    }
};

static int countColorPixels(const QImage &image, const QColor &color, const QRect &area,
                            int tolerance = 0)
{
    const QRect bounds = image.rect().intersected(area);
    int count = 0;
    for (int y = bounds.top(); y <= bounds.bottom(); ++y) {
        for (int x = bounds.left(); x <= bounds.right(); ++x) {
            const QColor pixel = image.pixelColor(x, y);
            count += qAbs(pixel.red() - color.red()) <= tolerance
                && qAbs(pixel.green() - color.green()) <= tolerance
                && qAbs(pixel.blue() - color.blue()) <= tolerance
                && qAbs(pixel.alpha() - color.alpha()) <= tolerance;
        }
    }
    return count;
}

class ScoreboardTestReply final : public QNetworkReply {
public:
    ScoreboardTestReply(const QNetworkRequest &request, QObject *parent) : QNetworkReply(parent)
    {
        setRequest(request);
        setUrl(request.url());
        open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    }
    void complete(const QByteArray &body)
    {
        m_body = body;
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, 200);
        setFinished(true);
        emit finished();
    }
    void abort() override
    {
        setError(OperationCanceledError, QStringLiteral("Canceled"));
        setFinished(true);
        emit finished();
    }
    qint64 bytesAvailable() const override
    {
        return m_body.size() + QNetworkReply::bytesAvailable();
    }
protected:
    qint64 readData(char *data, qint64 maximum) override
    {
        if (m_body.isEmpty()) {
            return -1;
        }
        const qint64 length = qMin(maximum, static_cast<qint64>(m_body.size()));
        memcpy(data, m_body.constData(), static_cast<size_t>(length));
        m_body.remove(0, length);
        return length;
    }
private:
    QByteArray m_body;
};

class ScoreboardTestNetwork final : public QNetworkAccessManager {
public:
    QByteArray body;
    QNetworkRequest request;
    ScoreboardTestReply *reply = nullptr;
    int requests = 0;
protected:
    QNetworkReply *createRequest(Operation, const QNetworkRequest &networkRequest,
                                 QIODevice *outgoingData) override
    {
        ++requests;
        request = networkRequest;
        body = outgoingData == nullptr ? QByteArray() : outgoingData->readAll();
        reply = new ScoreboardTestReply(networkRequest, this);
        return reply;
    }
};

class MainWindowUiTest final : public QObject {
    Q_OBJECT

signals:
    void dxClusterStatusChanged(const logger::DxClusterStatus &status);

private slots:
    void initTestCase();
    void init();
    void cleanup();
    void contestDefinitionConstrainsBandAndModeSelectors();
    void operatorCallsignShortcutPreservesStationAndPersists_data();
    void operatorCallsignShortcutPreservesStationAndPersists();
    void connectionMenuReconnectsAndDisconnects();
    void networkDialogSelectsRoleAndUsesOpenLog();
    void networkConnectionRejectsNonNumericServerAddress();
    void hostImportRequiresServerMode();
    void networkStationsDockLayoutPersists();
    void networkStationPresenceFreshnessExpires();
    void networkStatusShowsQueueAndOfflineState();
    void exportsStoredFrequencyAndPointsInDiagnostics();
    void cabrilloExportOffersManualScpSubmission();
    void networkStatusListsConnectedStations();
    void networkTxWaitsForPermissionAndStopsQueueOnDisconnect();
    void dxClusterDialogSelectsDirectoryOrCustomServer();
    void dxClusterConnectionsPersistAndRestore();
    void radioConfigDialogPersistsHamlibAndCatTimingOptions();
    void otrspConfigDialogPersistsTcpFocusAndAuxiliaryMappings();
    void cwKeyerDialogPersistsSerialDeviceAndOutputLine();
    void functionKeyMessagesAreManuallyConfigurable();
    void gttyClicksAndRunsMacros();
    void gttyLiveInput();
    void gttyUncertainSurvivesRestart();
    void realGttyRpcInterop();
    void gttyClickMultipleExchangeFields();
    void gttyConditionalExchange_data();
    void gttyConditionalExchange();
    void esmSendsCallAndLogsOnExchangeEnter();
    void esmMessagesAreConfiguredPerContest();
    void autoCqRequiresRunAndStopsWhenEnteringCallsign();
    void frequencyEnteredInCallsignFieldTunesRadioInKilohertz();
    void frequencyChangeWithinBandSwitchesRunToSearchAndPounce();
    void runFrequencyThreshold_data();
    void runFrequencyThreshold();
    void runFrequencyReferenceResetsOnRunAndCatReconnect();
    void so2vCwTransmissionFollowsRxFocus();
    void cwSpeedShortcutsUpdateTopStatus();
    void liveCwInputSendsImmediatelyAndEscapeStopsThenHides();
    void liveCwInputFollowsActiveRadioAndVfo();
    void bandmapSortAndKeyboardNavigation();
    void bandmapSelectionDoesNotFollowRadioFrequency();
    void bandmapKeepsSelectionUntilUserOrSpotChange();
    void bandmapCanSwitchBetweenListAndAxis();
    void bandmapFiltersSpotsByMode();
    void bandmapNewMultiplierFilterAndMatrixUpdate();
    void neededSummaryCountsNewQsosAndMultipliers();
    void scoreSummarySeparatesMultiplierDefinitions_data();
    void scoreSummarySeparatesMultiplierDefinitions();
    void bandmapBlacklistAndDeduplicatesSpots();
    void languagePreferenceIsPersisted();
    void polishCatalogTranslatesWindowAfterRestart();
    void aboutDialogShowsVersionBuildAndAuthor();
    void userGuideActionRendersMarkdown();
    void colorPaletteOptionIsRemoved();
    void appearanceRegistryTracksIndependentPanelsAndLanguage();
    void appearanceRegistryMatchesRenderedDefaults();
    void appearanceSettingsRoundTripAndReset();
    void appearanceSettingsRejectsInvalidStoredValues_data();
    void appearanceSettingsRejectsInvalidStoredValues();
    void appearanceSettingsRejectsInvalidOverrides();
    void appearanceSettingsReportsStorageErrors();
    void appearancePreferencesLoadAndSurviveRebuilds();
    void appearanceCanBeAppliedAndResetWithoutReloadingData();
    void appearanceColorsReachCustomPainters();
    void appearanceStartupReportsInvalidSettings();
    void appearanceRolesAreApplicableAndTranslated();
    void appearanceContrastRatio_data();
    void appearanceContrastRatio();
    void appearanceContrastWarningsDoNotRejectSettings();
    void appearanceSemanticStatesAndSelection();
    void appearanceEditorPreviewAndCancel_data();
    void appearanceEditorPreviewAndCancel();
    void appearanceEditorApplyResetAndAccept();
    void appearanceEditorValidationAndWriteFailure();
    void appearanceEditorContextMenusPreserveActions();
    void appearanceEditorPickerAndLanguage();
    void appearanceGeometryAtFontLimits_data();
    void appearanceGeometryAtFontLimits();
    void appearancePainterGeometryAndHitTesting_data();
    void appearancePainterGeometryAndHitTesting();
    void appearanceOperatingModesKeepIndependentPanels_data();
    void appearanceOperatingModesKeepIndependentPanels();
    void appearanceSurvivesLogFileChanges();
    void bandmapSpotLifetimeIsConfigurable();
    void onlineScoreboardCanBeEnabledAndDisabled();
    void loggingStaysFastWithTwoThousandQsos();
    void bandmapRetainsActiveSpotsUnderHeavyTraffic();
    void clusterAnnouncementsShowOnlyLiveSpots();
    void ctrlWipeClearsCallAndReceivedExchange();
    void supportDataDownloadActionsExist();
    void automaticBackupSettingsArePersisted();
    void dockSnappingCanBeToggledAndPersists();
    void checkPartialUsesLoggedCallsWithoutReplacingInput();
    void logSearchAndFiltersPreserveChronologicalResults();
    void enterLogsQsoAndRefreshesTable();
    void invalidExchangeIsRejectedWithMessage();
    void duplicateIsRejected();
    void duplicateCanBeLoggedWhenEnabled();
    void duplicateCanBeCreatedByEditingWhenEnabled();
    void editDialogValidatesAndSaves();
    void editDialogKeepsTimeInUtc();
    void editStaysOpenWhenOutboxWriteFails();
    void deleteQsoUsesConfirmedTombstone();
    void undoLastQsoChangeActionRestoresAuditState();
    void rescoreContestUpdatesStoredPoints();
    void rescoreContestRequiresCtyAndUsesIt();
    void rescoreContestRollsBackOnFailure();
    void serialFollowsStoredMaximum();
    void serverSerialReservationRequiresConnectionAndReservation();
    void newLogDialogRequiresCallsignAndContest();
    void newLogConditionalExchangeValidation();
    void newLogConditionalExchangeUsesLoadedCty();
    void newLogActionCreatesLogWithStationCallsign();
    void openLogActionOpensIndependentFile();
    void cancellingFileDialogsPreservesOpenLog();
    void startsWithoutImplicitLog();
    void newLogReadsDefinitionsFromApplicationDirectory();
    void importsAdifToCurrentOrNewLog_data();
    void importsAdifToCurrentOrNewLog();

private:
    QLineEdit *callEdit() const;
    QWidget *panelA() const;
    QLineEdit *exchangeEdit(const QString &name) const;
    QLineEdit *sentEdit(const QString &name) const;
    QTableWidget *table() const;
    QString message() const;
    AppearanceDialog *appearanceEditor(const QString &panelId);
    void enterQso(const QString &call, const QString &report, const QString &serial);
    void runWhenModalAppears(const std::function<void(QDialog *)> &action);
    void connectMockGttyRadio();

    QTemporaryDir m_settingsDir;
    QTemporaryDir m_dataDir;
    int m_connection = 0;
    QString m_connectionName;
    std::unique_ptr<SqliteRepository> m_repository;
    std::unique_ptr<MainWindow> m_window;
};

void MainWindowUiTest::connectMockGttyRadio()
{
    QSettings().setValue(QStringLiteral("radio/A/backend"), static_cast<int>(RadioBackendType::Mock));
    m_window->findChild<QAction *>(QStringLiteral("reconnectRadioAAction"))->trigger();
    auto *status = m_window->findChild<QLabel *>(QStringLiteral("radioStatus"));
    QTRY_VERIFY(status->text().contains(QStringLiteral("Radio A: "))
                && status->text().contains(QStringLiteral(" MHz ")));
    m_window->findChild<QComboBox *>(QStringLiteral("modeSelectorA"))->setCurrentText(QStringLiteral("RTTY"));
}

void MainWindowUiTest::initTestCase()
{
    Q_INIT_RESOURCE(contests);
    QVERIFY(m_settingsDir.isValid());
    QVERIFY(m_dataDir.isValid());
#ifdef Q_OS_LINUX
    qputenv("XDG_DATA_HOME", m_dataDir.path().toUtf8());
#endif
    QCoreApplication::setOrganizationName(QStringLiteral("LnxLogUiTest"));
    QCoreApplication::setApplicationName(QStringLiteral("LnxLogUiTest"));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDir.path());
}

void MainWindowUiTest::newLogReadsDefinitionsFromApplicationDirectory()
{
    QFile source(QStringLiteral(":/contests/serial-sprint.yaml"));
    QVERIFY(source.open(QIODevice::ReadOnly));
    QString yaml = QString::fromUtf8(source.readAll());
    yaml.replace(QStringLiteral("name: Serial Sprint"),
                 QStringLiteral("name: Edited disk definition"));
    const QString path = QDir(contestDefinitionsDirectory()).filePath(
        QStringLiteral("serial-sprint.yaml"));
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(yaml.toUtf8()), yaml.toUtf8().size());
    }
    runWhenModalAppears([this, &yaml](QDialog *dialog) {
        dialog->reject();
        auto *newLog = qobject_cast<NewLogDialog *>(dialog);
        QVERIFY(newLog != nullptr);
        QVERIFY(newLog->selectContest(QStringLiteral("serial-sprint")));
        QVERIFY(newLog->selectedOption() != nullptr);
        QCOMPARE(newLog->selectedOption()->definition.name,
                 QStringLiteral("Edited disk definition (example)"));
        QCOMPARE(newLog->selectedOption()->yaml, yaml);
    });
    auto *action = m_window->findChild<QAction *>(QStringLiteral("newLogAction"));
    QVERIFY(action != nullptr);
    action->trigger();

    QFile restore(path);
    QVERIFY(restore.open(QIODevice::WriteOnly));
    QVERIFY(source.seek(0));
    const QByteArray original = source.readAll();
    QCOMPARE(restore.write(original), original.size());
    const auto selector = m_window->findChild<QComboBox *>(QStringLiteral("contestSelector"));
    const QString stored = m_repository->contestDefinitionYaml(selector->currentData().toLongLong());
    QVERIFY(!stored.contains(QStringLiteral("Edited disk definition")));
}

void MainWindowUiTest::init()
{
    QSettings settings;
    settings.clear();
    settings.setValue(QStringLiteral("station/callsign"), QStringLiteral("SP9TEST"));
    settings.sync();

    m_connectionName = QStringLiteral("ui-test-%1").arg(++m_connection);
    QSqlDatabase database =
        QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    database.setDatabaseName(m_dataDir.filePath(m_connectionName + QStringLiteral(".sqlite")));
    QVERIFY(database.open());
    m_repository = std::make_unique<SqliteRepository>(database);
    QString error;
    QVERIFY2(m_repository->initialize(&error), qPrintable(error));
    const QDir definitions(QStringLiteral(":/contests"));
    for (const QString &name : definitions.entryList({QStringLiteral("*.yaml")})) {
        QFile source(definitions.filePath(name));
        QVERIFY(source.open(QIODevice::ReadOnly));
        const QString yaml = QString::fromUtf8(source.readAll());
        ContestDefinition definition;
        QVERIFY2(ContestDefinitionLoader().loadText(yaml, name, definition, &error),
                 qPrintable(error));
        QVERIFY2(m_repository->saveContestDefinition(definition, yaml, &error), qPrintable(error));
    }

    m_window = std::make_unique<MainWindow>(*m_repository);
    m_window->show();
    auto *selector = m_window->findChild<QComboBox *>(QStringLiteral("contestSelector"));
    QVERIFY(selector != nullptr);
    const int sprint = selector->findText(QStringLiteral("Serial Sprint"), Qt::MatchContains);
    QVERIFY2(sprint >= 0, "Serial Sprint log not installed");
    selector->setCurrentIndex(sprint);
    QCoreApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(callEdit() != nullptr);
    QVERIFY(exchangeEdit(QStringLiteral("report")) == nullptr);
    auto *band = panelA()->findChildren<QComboBox *>().first();
    band->setCurrentText(QStringLiteral("40m"));
}

void MainWindowUiTest::operatorCallsignShortcutPreservesStationAndPersists_data()
{
    QTest::addColumn<QString>("languageAction");
    QTest::newRow("english") << QStringLiteral("languageEnglishAction");
    QTest::newRow("polish") << QStringLiteral("languagePolishAction");
}

void MainWindowUiTest::operatorCallsignShortcutPreservesStationAndPersists()
{
    QFETCH(QString, languageAction);
    auto *language = m_window->findChild<QAction *>(languageAction);
    QVERIFY(language != nullptr);
    language->trigger();
    auto *action = m_window->findChild<QAction *>(QStringLiteral("operatorCallsignAction"));
    QVERIFY(action != nullptr);
    QCOMPARE(action->shortcut(), QKeySequence(QStringLiteral("Alt+O")));
    const qint64 logId = m_window->findChild<QComboBox *>(
        QStringLiteral("contestSelector"))->currentData().toLongLong();
    bool dialogSeen = false;
    runWhenModalAppears([&](QDialog *dialog) {
        QCOMPARE(dialog->objectName(), QStringLiteral("operatorCallsignDialog"));
        dialogSeen = true;
        auto *edit = dialog->findChild<QLineEdit *>(QStringLiteral("activeOperatorCallsign"));
        QVERIFY(edit != nullptr);
        auto *buttons = dialog->findChild<QDialogButtonBox *>();
        edit->setText(QStringLiteral("invalid call!"));
        QVERIFY(!buttons->button(QDialogButtonBox::Ok)->isEnabled());
        edit->setText(QStringLiteral(" sp9abc/p "));
        QVERIFY(buttons->button(QDialogButtonBox::Ok)->isEnabled());
        buttons->button(QDialogButtonBox::Ok)->click();
    });
    m_window->activateWindow();
    callEdit()->setFocus();
    QTest::qWait(50);
    QTest::keyClick(callEdit(), Qt::Key_O, Qt::AltModifier);
    QVERIFY(dialogSeen);
    QCOMPARE(QSettings().value(QStringLiteral("station/operatorCallsign")).toString(),
             QStringLiteral("SP9ABC/P"));
    QCOMPARE(QSettings().value(QStringLiteral("station/callsign")).toString(),
             QStringLiteral("SP9TEST"));
    auto *status = m_window->findChild<QLabel *>(QStringLiteral("topStatus"));
    QVERIFY(status->text().contains(QStringLiteral("SP9TEST (SP9ABC/P)")));
    QCOMPARE(m_window->findChild<QComboBox *>(
                 QStringLiteral("contestSelector"))->currentData().toLongLong(), logId);

    m_window.reset();
    m_window = std::make_unique<MainWindow>(*m_repository);
    status = m_window->findChild<QLabel *>(QStringLiteral("topStatus"));
    QVERIFY(status->text().contains(QStringLiteral("SP9TEST (SP9ABC/P)")));
    action = m_window->findChild<QAction *>(QStringLiteral("operatorCallsignAction"));
    runWhenModalAppears([](QDialog *dialog) {
        auto *edit = dialog->findChild<QLineEdit *>(QStringLiteral("activeOperatorCallsign"));
        QCOMPARE(edit->text(), QStringLiteral("SP9ABC/P"));
        edit->setText(QStringLiteral("K1ABC"));
        dialog->reject();
    });
    action->trigger();
    QCOMPARE(QSettings().value(QStringLiteral("station/operatorCallsign")).toString(),
             QStringLiteral("SP9ABC/P"));
    runWhenModalAppears([](QDialog *dialog) {
        dialog->findChild<QLineEdit *>(QStringLiteral("activeOperatorCallsign"))->clear();
        dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
    });
    action->trigger();
    QVERIFY(QSettings().value(QStringLiteral("station/operatorCallsign")).toString().isEmpty());
    QVERIFY(!status->text().contains(QStringLiteral("SP9ABC/P")));
    QVERIFY(status->text().contains(QStringLiteral("SP9TEST")));
    m_window->findChild<QAction *>(QStringLiteral("languageEnglishAction"))->trigger();
}

void MainWindowUiTest::cleanup()
{
    m_window.reset();
    m_repository.reset();
    QSqlDatabase::database(m_connectionName, false).close();
    QSqlDatabase::removeDatabase(m_connectionName);
}

QLineEdit *MainWindowUiTest::callEdit() const
{
    return m_window->findChild<QLineEdit *>(QStringLiteral("callsignInputA"));
}

QWidget *MainWindowUiTest::panelA() const
{
    QWidget *widget = callEdit();
    while (widget != nullptr && widget->objectName() != QStringLiteral("entryPanel")) {
        widget = widget->parentWidget();
    }
    return widget;
}

QLineEdit *MainWindowUiTest::exchangeEdit(const QString &name) const
{
    return panelA()->findChild<QLineEdit *>(QStringLiteral("exchange_%1").arg(name));
}

QLineEdit *MainWindowUiTest::sentEdit(const QString &name) const
{
    return panelA()->findChild<QLineEdit *>(QStringLiteral("sentExchange_%1").arg(name));
}

QTableWidget *MainWindowUiTest::table() const
{
    return m_window->findChild<QTableWidget *>(QStringLiteral("recentQsos"));
}

QString MainWindowUiTest::message() const
{
    return m_window->findChild<QLabel *>(QStringLiteral("messageLine"))->text();
}

AppearanceDialog *MainWindowUiTest::appearanceEditor(const QString &panelId)
{
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    m_window->findChild<QAction *>(QStringLiteral("configureAppearanceAction"))->trigger();
    auto *dialog = m_window->findChild<AppearanceDialog *>(QStringLiteral("appearanceDialog"));
    if (dialog != nullptr) {
        dialog->selectPanel(panelId);
    }
    return dialog;
}

void MainWindowUiTest::contestDefinitionConstrainsBandAndModeSelectors()
{
    auto *bands = m_window->findChild<QComboBox *>(QStringLiteral("bandSelectorA"));
    auto *modes = m_window->findChild<QComboBox *>(QStringLiteral("modeSelectorA"));
    QVERIFY(bands != nullptr);
    QVERIFY(modes != nullptr);
    QCOMPARE(bands->isEditable(), false);
    QCOMPARE(modes->isEditable(), false);
    QCOMPARE(bands->count(), 3);
    QCOMPARE(bands->itemText(0), QStringLiteral("80m"));
    QCOMPARE(bands->itemText(1), QStringLiteral("40m"));
    QCOMPARE(bands->itemText(2), QStringLiteral("20m"));
    QCOMPARE(modes->count(), 1);
    QCOMPARE(modes->itemText(0), QStringLiteral("CW"));
}

void MainWindowUiTest::connectionMenuReconnectsAndDisconnects()
{
    const auto action = [this](const QString &name) {
        return m_window->findChild<QAction *>(name);
    };
    auto *reconnectRadioA = action(QStringLiteral("reconnectRadioAAction"));
    auto *disconnectRadioA = action(QStringLiteral("disconnectRadioAAction"));
    auto *disconnectCluster = action(QStringLiteral("disconnectDxClusterAction"));
    auto *reconnectCw = action(QStringLiteral("reconnectCwKeyerAction"));
    auto *disconnectCw = action(QStringLiteral("disconnectCwKeyerAction"));
    QVERIFY(reconnectRadioA != nullptr);
    QVERIFY(disconnectRadioA != nullptr);
    QVERIFY(action(QStringLiteral("reconnectRadioBAction")) != nullptr);
    QVERIFY(action(QStringLiteral("disconnectRadioBAction")) != nullptr);
    QVERIFY(disconnectCluster != nullptr);
    QVERIFY(reconnectCw != nullptr);
    QVERIFY(disconnectCw != nullptr);
    QVERIFY(m_window->findChild<QAction *>(
                QStringLiteral("configureNetworkConnectionAction")) != nullptr);
    QVERIFY(m_window->findChild<QAction *>(
                QStringLiteral("configureN1mmUdpAction")) != nullptr);
    QVERIFY(m_window->findChild<QAction *>(
                QStringLiteral("broadcastFullLogN1mmAction")) != nullptr);
    QVERIFY(m_window->findChild<QAction *>(
                QStringLiteral("manageQtcAction")) != nullptr);
    QVERIFY(m_window->findChild<QAction *>(
                QStringLiteral("receiveQtcAction")) != nullptr);
    QVERIFY(m_window->findChild<QAction *>(
                QStringLiteral("sendQtcAction")) != nullptr);
    auto *networkStationsDock =
        m_window->findChild<QDockWidget *>(QStringLiteral("networkStationsDock"));
    QVERIFY(networkStationsDock != nullptr);
    QVERIFY(!networkStationsDock->isVisible());
    auto *networkStationsTable =
        m_window->findChild<QTableWidget *>(QStringLiteral("networkStationsTable"));
    QVERIFY(networkStationsTable != nullptr);
    QCOMPARE(networkStationsTable->columnCount(), 4);
    QCOMPARE(networkStationsTable->horizontalHeaderItem(1)->text(),
             QStringLiteral("Band"));
    QCOMPARE(networkStationsTable->horizontalHeaderItem(2)->text(),
             QStringLiteral("Mode"));
    auto *disconnectNetwork = m_window->findChild<QAction *>(
        QStringLiteral("disconnectNetworkConnectionAction"));
    QVERIFY(disconnectNetwork != nullptr);
    QString repositoryError;
    const int localLogCountBefore = m_repository->contests(&repositoryError).size();
    QVERIFY2(repositoryError.isEmpty(), qPrintable(repositoryError));
    disconnectNetwork->trigger();
    QCOMPARE(m_repository->contests(&repositoryError).size(), localLogCountBefore);
    QVERIFY2(repositoryError.isEmpty(), qPrintable(repositoryError));

    disconnectCluster->trigger();
    auto *clusterStatus = m_window->findChild<QLabel *>(QStringLiteral("clusterStatus"));
    QTRY_VERIFY(clusterStatus->text().contains(QStringLiteral("DX cluster: Disconnected")));

    QSettings settings;
    settings.setValue(QStringLiteral("radio/A/backend"),
                      static_cast<int>(RadioBackendType::Mock));
    reconnectRadioA->trigger();
    auto *radioStatus = m_window->findChild<QLabel *>(QStringLiteral("radioStatus"));
    QTRY_VERIFY(radioStatus->text().contains(QStringLiteral("Radio A: "))
                && radioStatus->text().contains(QStringLiteral(" MHz ")));
    disconnectRadioA->trigger();
    QTRY_VERIFY(radioStatus->text().contains(QStringLiteral("Radio A: Radio disconnected.")));

    settings.setValue(QStringLiteral("cw/type"), static_cast<int>(CwKeyerType::Mock));
    reconnectCw->trigger();
    auto *cwStatus = m_window->findChild<QLabel *>(QStringLiteral("cwKeyerStatus"));
    QTRY_VERIFY(cwStatus->text().contains(QStringLiteral("CW: Ready")));
    disconnectCw->trigger();
    QTRY_VERIFY(cwStatus->text().contains(QStringLiteral("CW: Disconnected")));
}

void MainWindowUiTest::networkDialogSelectsRoleAndUsesOpenLog()
{
    auto *configure = m_window->findChild<QAction *>(
        QStringLiteral("configureNetworkConnectionAction"));
    QVERIFY(configure != nullptr);
    runWhenModalAppears([this](QDialog *dialog) {
        auto *role = dialog->findChild<QComboBox *>(QStringLiteral("networkRoleSelector"));
        QVERIFY(role != nullptr);
        QCOMPARE(role->count(), 2);
        QVERIFY(role->findData(QStringLiteral("server")) >= 0);
        role->setCurrentIndex(role->findData(QStringLiteral("client")));
        auto *name = dialog->findChild<QLineEdit *>(QStringLiteral("networkStationName"));
        QVERIFY(name != nullptr);
        name->setText(QStringLiteral("TEST-CLIENT"));
        runWhenModalAppears([this](QDialog *dialog) {
            auto *logSelector =
                dialog->findChild<QComboBox *>(QStringLiteral("syncLogSelector"));
            QVERIFY(logSelector != nullptr);
            QVERIFY(!logSelector->isEnabled());
            QCOMPARE(logSelector->findData(QStringLiteral("@remote")), -1);
            QCOMPARE(logSelector->findData(QStringLiteral("@create")), -1);
            QVERIFY(dialog->findChild<QLineEdit *>(
                        QStringLiteral("syncServerHost")) != nullptr);
            QVERIFY(dialog->findChild<QSpinBox *>(
                        QStringLiteral("syncServerPort")) != nullptr);
            auto *port = dialog->findChild<QSpinBox *>(
                QStringLiteral("syncServerPort"));
            QCOMPARE(port->minimum(), 1);
            QCOMPARE(port->maximum(), 65535);
            QVERIFY(dialog->findChild<QLineEdit *>(
                        QStringLiteral("syncCustomCaPath")) == nullptr);
            auto *autoStart = dialog->findChild<QCheckBox *>(
                QStringLiteral("autoStartSyncClientCheck"));
            QVERIFY(autoStart != nullptr);
            QVERIFY(!autoStart->isChecked());
            QVERIFY(dialog->findChild<QCheckBox *>(
                        QStringLiteral("saveSyncTokenCheck")) == nullptr);
            auto *buttons = dialog->findChild<QDialogButtonBox *>();
            QVERIFY(buttons != nullptr);
            buttons->button(QDialogButtonBox::Cancel)->click();
        });
        dialog->accept();
    });
    configure->trigger();
}

void MainWindowUiTest::networkConnectionRejectsNonNumericServerAddress()
{
    auto *configure = m_window->findChild<QAction *>(
        QStringLiteral("configureNetworkConnectionAction"));
    QVERIFY(configure != nullptr);
    runWhenModalAppears([this](QDialog *dialog) {
        auto *address =
            dialog->findChild<QLineEdit *>(QStringLiteral("syncServerHost"));
        QVERIFY(address != nullptr);
        address->setText(QStringLiteral("localhost"));
        QTimer::singleShot(100, this, [this] {
            auto *warning =
                qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            QVERIFY(warning != nullptr);
            QCOMPARE(warning->text(),
                     QStringLiteral("Enter a valid server IP address and choose a local or remote log."));
            warning->accept();
        });
        dialog->findChild<QDialogButtonBox *>()->button(
            QDialogButtonBox::Ok)->click();
    });
    QVERIFY(QMetaObject::invokeMethod(m_window.get(), "configureClientConnection",
                                      Qt::DirectConnection));

    const QSettings settings;
    QVERIFY(settings.value(QStringLiteral("network/client/host")).toString().isEmpty());
    QVERIFY(settings.value(QStringLiteral("network/client/port")).toString().isEmpty());
}

void MainWindowUiTest::hostImportRequiresServerMode()
{
    auto *hostAction = m_window->findChild<QAction *>(
        QStringLiteral("configureHostModeAction"));
    const auto *importAction = m_window->findChild<QAction *>(
        QStringLiteral("hostImportLogAction"));
    QVERIFY(hostAction != nullptr);
    QVERIFY(importAction != nullptr);
    QVERIFY(!importAction->isEnabled());
    QTcpServer portProbe;
    QVERIFY(portProbe.listen(QHostAddress::LocalHost, 0));
    const quint16 testPort = portProbe.serverPort();
    portProbe.close();
    runWhenModalAppears([testPort](QDialog *dialog) {
        QVERIFY(dialog->findChild<QLineEdit *>(
                    QStringLiteral("hostBindAddress")) != nullptr);
        QVERIFY(dialog->findChild<QSpinBox *>(
                    QStringLiteral("hostBindPort")) != nullptr);
        QVERIFY(dialog->findChild<QLineEdit *>(
                    QStringLiteral("hostTlsCertificate")) == nullptr);
        QVERIFY(dialog->findChild<QLineEdit *>(
                    QStringLiteral("hostTlsPrivateKey")) == nullptr);
        QVERIFY(dialog->findChild<QLineEdit *>(
                    QStringLiteral("hostStationCredentials")) == nullptr);
        auto *maximumConnections = dialog->findChild<QSpinBox *>(
            QStringLiteral("hostMaximumConnections"));
        QVERIFY(maximumConnections != nullptr);
        QCOMPARE(maximumConnections->minimum(), 1);
        QCOMPARE(maximumConnections->maximum(), 256);
        maximumConnections->setValue(12);
        auto *autoStart = dialog->findChild<QCheckBox *>(
            QStringLiteral("autoStartHostServerCheck"));
        QVERIFY(autoStart != nullptr);
        QVERIFY(!autoStart->isChecked());
        dialog->findChild<QLineEdit *>(QStringLiteral("hostBindAddress"))
            ->setText(QStringLiteral("127.0.0.1"));
        dialog->findChild<QSpinBox *>(QStringLiteral("hostBindPort"))
            ->setValue(testPort);
        dialog->findChild<QDialogButtonBox *>()->button(
            QDialogButtonBox::Ok)->click();
    });
    hostAction->trigger();
    QVERIFY(!importAction->isEnabled());
    QVERIFY(!importAction->isVisible());
    QSettings settings;
    QCOMPARE(settings.value(QStringLiteral("network/host/address")).toString(),
             QStringLiteral("127.0.0.1"));
    QCOMPARE(settings.value(QStringLiteral("network/host/port")).toInt(),
             static_cast<int>(testPort));
    QCOMPARE(settings.value(QStringLiteral("network/host/maxConnections")).toInt(), 12);
    QVERIFY(settings.value(QStringLiteral("network/host/autoStart")).toBool()
            == false);
    hostAction->trigger();
    QTRY_VERIFY(!importAction->isEnabled());
}

void MainWindowUiTest::networkStationsDockLayoutPersists()
{
    auto *dock =
        m_window->findChild<QDockWidget *>(QStringLiteral("networkStationsDock"));
    QVERIFY(dock != nullptr);
    dock->show();
    QCoreApplication::processEvents();
    QVERIFY(dock->isVisible());

    m_window->close();
    m_window.reset();
    m_window = std::make_unique<MainWindow>(*m_repository);
    m_window->show();
    QCoreApplication::processEvents();

    dock = m_window->findChild<QDockWidget *>(QStringLiteral("networkStationsDock"));
    QVERIFY(dock != nullptr);
    QVERIFY(dock->isVisible());
}

void MainWindowUiTest::dockSnappingCanBeToggledAndPersists()
{
    auto *action = m_window->findChild<QAction *>(QStringLiteral("dockSnappingAction"));
    QVERIFY(action != nullptr);
    QVERIFY(action->isCheckable());
    QVERIFY(action->isChecked());

    const QStringList dockNames{
        QStringLiteral("checkCallDock"), QStringLiteral("neededSummaryDock"),
        QStringLiteral("checkPartialDock"), QStringLiteral("dxBandmapDock"),
        QStringLiteral("dxClusterDock"), QStringLiteral("rateDock"),
        QStringLiteral("summaryDock"), QStringLiteral("contestInfoDock"),
        QStringLiteral("greylineDock"), QStringLiteral("networkStationsDock")};
    for (const QString &name : dockNames) {
        auto *dock = m_window->findChild<QDockWidget *>(name);
        QVERIFY2(dock != nullptr, qPrintable(name));
        QVERIFY(dock->features().testFlag(QDockWidget::DockWidgetMovable));
    }

    action->trigger();
    QVERIFY(!action->isChecked());
    QVERIFY(!QSettings().value(QStringLiteral("ui/dockSnappingEnabled")).toBool());
    for (const QString &name : dockNames) {
        auto *dock = m_window->findChild<QDockWidget *>(name);
        QVERIFY(!dock->features().testFlag(QDockWidget::DockWidgetMovable));
    }

    m_window->close();
    m_window.reset();
    m_window = std::make_unique<MainWindow>(*m_repository);
    m_window->show();
    action = m_window->findChild<QAction *>(QStringLiteral("dockSnappingAction"));
    QVERIFY(action != nullptr);
    QVERIFY(!action->isChecked());
    auto *dock = m_window->findChild<QDockWidget *>(QStringLiteral("checkCallDock"));
    QVERIFY(dock != nullptr);
    QVERIFY(!dock->features().testFlag(QDockWidget::DockWidgetMovable));

    action->trigger();
    QVERIFY(action->isChecked());
    QVERIFY(QSettings().value(QStringLiteral("ui/dockSnappingEnabled")).toBool());
    QVERIFY(dock->features().testFlag(QDockWidget::DockWidgetMovable));
}

void MainWindowUiTest::networkStationPresenceFreshnessExpires()
{
    const QDateTime now = QDateTime::fromString(
        QStringLiteral("2026-10-21T08:00:00.000Z"), Qt::ISODateWithMs);
    QVERIFY(now.isValid());
    QVERIFY(!isStationOperatingStateStale({}, now));
    QVERIFY(!isStationOperatingStateStale(
        now.addMSecs(-StationOperatingStateStaleAfterMs), now));
    QVERIFY(isStationOperatingStateStale(
        now.addMSecs(-StationOperatingStateStaleAfterMs - 1), now));
}

void MainWindowUiTest::networkStatusShowsQueueAndOfflineState()
{
    auto *selector =
        m_window->findChild<QComboBox *>(QStringLiteral("contestSelector"));
    QVERIFY(selector != nullptr);
    const qint64 contestId = selector->currentData().toLongLong();
    QString error;
    const QVector<Contest> contests = m_repository->contests(&error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    const auto contest = std::find_if(
        contests.cbegin(), contests.cend(),
        [contestId](const Contest &item) { return item.id == contestId; });
    QVERIFY(contest != contests.cend());
    QVERIFY2(m_repository->setSynchronizationEnabled(contest->logUuid, true, &error),
             qPrintable(error));
    const QString localStationUuid = m_repository->localStationUuid(&error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    const SerialReservationRequest offlineRequest{
        contest->logUuid, localStationUuid,
        QUuid::createUuid().toString(QUuid::WithoutBraces).toLower(),
        QStringLiteral("reserve_serial"), QStringLiteral("40m"),
        QStringLiteral("CW")
    };
    QVERIFY2(m_repository->enqueueSerialReservationRequest(
                 offlineRequest, &error), qPrintable(error));
    Qso conflictQso;
    conflictQso.contestId = contestId;
    conflictQso.callsign = QStringLiteral("K9CONFLICT");
    conflictQso.stationCallsign = QStringLiteral("SP9TEST");
    conflictQso.band = QStringLiteral("40m");
    conflictQso.timestampUtc = QDateTime::currentDateTimeUtc();
    conflictQso.frequencyHz = 7100000;
    conflictQso.mode = QStringLiteral("CW");
    conflictQso.sentExchange = QStringLiteral("");
    conflictQso.receivedExchange = QStringLiteral("");
    QVERIFY2(m_repository->saveQso(conflictQso, &error), qPrintable(error));
    const QVector<SyncOutboxOperation> pending =
        m_repository->syncOutbox(contest->logUuid, false, &error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(!pending.isEmpty());
    QJsonObject remote = QJsonDocument::fromJson(
        pending.last().payloadJson.toUtf8()).object()
            .value(QStringLiteral("qso")).toObject();
    remote.insert(QStringLiteral("callsign"), QStringLiteral("K9REMOTE"));
    remote.insert(QStringLiteral("qso_version"), 2);
    remote.insert(QStringLiteral("is_deleted"), false);
    QVERIFY2(m_repository->recordSyncConflict(
                 pending.last().operationUuid,
                 QString::fromUtf8(QJsonDocument(remote)
                                       .toJson(QJsonDocument::Compact)),
                 &error),
             qPrintable(error));

    QAction *statusAction =
        m_window->findChild<QAction *>(QStringLiteral("networkStatusAction"));
    QVERIFY(statusAction != nullptr);
    bool dialogSeen = false;
    runWhenModalAppears([&dialogSeen](QDialog *dialog) {
        if (dialog->objectName() != QStringLiteral("networkStatusDialog")) {
            return;
        }
        dialogSeen = true;
        auto *summary =
            dialog->findChild<QLabel *>(QStringLiteral("networkStatusSummary"));
        auto *queue =
            dialog->findChild<QTableWidget *>(QStringLiteral("networkOutboxTable"));
        auto *serialStatus = dialog->findChild<QTableWidget *>(
            QStringLiteral("serialReservationStatusTable"));
        QVERIFY(summary != nullptr);
        QVERIFY(queue != nullptr);
        QVERIFY(serialStatus != nullptr);
        auto *stations = dialog->findChild<QTableWidget *>(
            QStringLiteral("connectedStationsTable"));
        auto *stationsStatus = dialog->findChild<QLabel *>(
            QStringLiteral("connectedStationsStatus"));
        QVERIFY(stations != nullptr);
        QVERIFY(stationsStatus != nullptr);
        QCOMPARE(stations->rowCount(), 0);
        QVERIFY(stationsStatus->text().contains(QStringLiteral("not connected")));
        QVERIFY(summary->text().contains(QStringLiteral("Conflict")));
        QVERIFY(summary->text().contains(QStringLiteral("Log:")));
        QCOMPARE(queue->rowCount(), 1);
        QCOMPARE(serialStatus->rowCount(), 1);
        QCOMPARE(serialStatus->item(0, 5)->text(),
                 QStringLiteral("Queued offline"));
        auto *compare = dialog->findChild<QPushButton *>(
            QStringLiteral("compareSyncConflictButton"));
        QVERIFY(compare != nullptr);
        QVERIFY(!compare->isEnabled());
        auto *metrics = dialog->findChild<QPushButton *>(
            QStringLiteral("serverMetricsButton"));
        QVERIFY(metrics != nullptr);
        QVERIFY(!metrics->isEnabled());
        queue->selectRow(0);
        QVERIFY(compare->isEnabled());
        QTimer::singleShot(50, dialog, [] {
            auto *comparison =
                qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (comparison != nullptr
                && comparison->objectName()
                    == QStringLiteral("syncConflictComparisonDialog")) {
                auto *table = comparison->findChild<QTableWidget *>(
                    QStringLiteral("syncConflictComparison"));
                QVERIFY(table != nullptr);
                QVERIFY(table->rowCount() > 0);
                QVERIFY(comparison->findChild<QPushButton *>(
                    QStringLiteral("acceptServerConflictButton")) != nullptr);
                QVERIFY(comparison->findChild<QPushButton *>(
                    QStringLiteral("keepLocalConflictButton")) != nullptr);
                QVERIFY(comparison->findChild<QPushButton *>(
                    QStringLiteral("mergeSelectedConflictButton")) != nullptr);
                QVERIFY(comparison->findChild<QComboBox *>(
                    QStringLiteral("syncConflictChoice_callsign")) != nullptr);
                auto *callChoice = comparison->findChild<QComboBox *>(
                    QStringLiteral("syncConflictChoice_callsign"));
                callChoice->setCurrentIndex(1);
                QTimer::singleShot(50, comparison, [] {
                    auto *confirmation =
                        qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                    if (confirmation != nullptr) {
                        confirmation->button(QMessageBox::Yes)->click();
                    }
                });
                comparison->findChild<QPushButton *>(
                    QStringLiteral("mergeSelectedConflictButton"))->click();
            }
        });
        compare->click();
        dialog->accept();
    });
    statusAction->trigger();
    QVERIFY(dialogSeen);
    const auto mergedQso = m_repository->qsoById(conflictQso.id, &error);
    QVERIFY2(mergedQso.has_value(), qPrintable(error));
    QCOMPARE(mergedQso->callsign, QStringLiteral("K9REMOTE"));
    QCOMPARE(mergedQso->qsoVersion, 3);
    const QVector<SyncOutboxOperation> mergedOperations =
        m_repository->syncOutbox(contest->logUuid, false, &error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(mergedOperations.size(), 1);
    QCOMPARE(QJsonDocument::fromJson(
                 mergedOperations.first().payloadJson.toUtf8()).object()
                 .value(QStringLiteral("expected_version")).toInt(), 2);
}

void MainWindowUiTest::exportsStoredFrequencyAndPointsInDiagnostics()
{
    const auto *selector =
        m_window->findChild<QComboBox *>(QStringLiteral("contestSelector"));
    QVERIFY(selector != nullptr);
    const qint64 contestId = selector->currentData().toLongLong();
    const auto contests = m_repository->contests();
    const auto contest = std::find_if(contests.cbegin(), contests.cend(),
        [contestId](const Contest &item) { return item.id == contestId; });
    QVERIFY(contest != contests.cend());
    QString error;
    QVERIFY2(m_repository->setSynchronizationEnabled(contest->logUuid, true, &error),
             qPrintable(error));
    Qso qso;
    qso.contestId = contestId;
    qso.callsign = QStringLiteral("SP6MI/M");
    qso.stationCallsign = QStringLiteral("SN6U");
    qso.band = QStringLiteral("160m");
    qso.timestampUtc = QDateTime::currentDateTimeUtc();
    qso.mode = QStringLiteral("CW");
    qso.frequencyHz = 0;
    qso.points = 1;
    qso.sentExchange = QStringLiteral("599");
    qso.receivedExchange = QStringLiteral("599");
    QVERIFY2(m_repository->saveQso(qso, &error), qPrintable(error));
    const auto original = m_repository->syncOutbox(contest->logUuid).first();
    QVERIFY2(m_repository->setSyncOperationState(
        original.operationUuid, QStringLiteral("failed"),
        QStringLiteral("INVALID_MESSAGE: frequency or points are invalid."), &error),
        qPrintable(error));
    qso.frequencyHz = 1825000;
    qso.points = 2;
    QVERIFY2(m_repository->updateQso(qso, &error), qPrintable(error));

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("diagnostics.json"));
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, true);
    bool pickerSeen = false;
    runWhenModalAppears([&](QDialog *dialog) {
        QCOMPARE(dialog->objectName(), QStringLiteral("networkStatusDialog"));
        auto *exportButton = dialog->findChild<QPushButton *>(
            QStringLiteral("exportSyncDiagnosticsButton"));
        QVERIFY(exportButton != nullptr);
        runWhenModalAppears([&](QDialog *modal) {
            auto *picker = qobject_cast<QFileDialog *>(modal);
            QVERIFY(picker != nullptr);
            pickerSeen = true;
            picker->setDirectory(directory.path());
            QTimer::singleShot(150, picker, [picker, path] {
                auto *name = picker->findChild<QLineEdit *>(QStringLiteral("fileNameEdit"));
                QVERIFY(name != nullptr);
                name->setText(path);
                QMetaObject::invokeMethod(picker, "accept", Qt::DirectConnection);
            });
        });
        exportButton->click();
        dialog->accept();
    });
    auto *action = m_window->findChild<QAction *>(QStringLiteral("networkStatusAction"));
    QVERIFY(action != nullptr);
    action->trigger();
    QVERIFY(pickerSeen);
    QFile file(path);
    QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(file.errorString()));
    const QJsonArray operations = QJsonDocument::fromJson(file.readAll()).object()
        .value(QStringLiteral("operations")).toArray();
    QCOMPARE(operations.size(), 2);
    const QJsonObject first = operations.first().toObject();
    QCOMPARE(first.value(QStringLiteral("operation_uuid")).toString(), original.operationUuid);
    QCOMPARE(first.value(QStringLiteral("frequency_hz")).toInteger(-1), qint64(0));
    QCOMPARE(first.value(QStringLiteral("points")).toInt(-1), 1);
    QCOMPARE(operations.last().toObject().value(QStringLiteral("frequency_hz")).toInteger(),
             qint64(1825000));
    QCOMPARE(operations.last().toObject().value(QStringLiteral("points")).toInt(), 2);
}

void MainWindowUiTest::cabrilloExportOffersManualScpSubmission()
{
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, true);
    enterQso(QStringLiteral("W1AW"), QStringLiteral("599"), QStringLiteral("1"));

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString exportPath = directory.filePath(QStringLiteral("serial-sprint.log"));
    bool optionsSeen = false;
    bool disclosureSeen = false;
    bool fileDialogSeen = false;
    bool instructionsSeen = false;
    QTimer driver;
    driver.setInterval(20);
    connect(&driver, &QTimer::timeout, this, [&] {
        auto *modal = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (modal == nullptr) {
            return;
        }
        if (auto *box = qobject_cast<QMessageBox *>(modal)) {
            if (box->windowTitle() == QLatin1String("Export Cabrillo")) {
                optionsSeen = true;
                auto *option = box->checkBox();
                QVERIFY(option != nullptr);
                QCOMPARE(option->objectName(), QStringLiteral("prepareScpSubmission"));
                QVERIFY(!option->isChecked());
                option->setChecked(true);
                box->button(QMessageBox::Ok)->click();
            } else if (box->windowTitle()
                       == QLatin1String("Confirm manual SCP preparation")) {
                disclosureSeen = true;
                QVERIFY(box->text().contains(QStringLiteral("full QSO records")));
                QVERIFY(box->text().contains(QStringLiteral("callsigns only")));
                box->button(QMessageBox::Yes)->click();
            } else if (box->windowTitle() == QLatin1String("Manual SCP submission")) {
                instructionsSeen = true;
                QVERIFY(box->text().contains(QStringLiteral("logs@supercheckpartial.com")));
                QVERIFY(box->text().contains(QStringLiteral("Do not zip")));
                QVERIFY(box->text().contains(QStringLiteral("No data has been transmitted")));
                box->accept();
                driver.stop();
            } else {
                QFAIL(qPrintable(box->windowTitle()));
            }
        } else if (auto *picker = qobject_cast<QFileDialog *>(modal)) {
            fileDialogSeen = true;
            auto *fileName = picker->findChild<QLineEdit *>(QStringLiteral("fileNameEdit"));
            QVERIFY(fileName != nullptr);
            fileName->setText(exportPath);
            QMetaObject::invokeMethod(picker, "accept", Qt::DirectConnection);
        } else {
            QFAIL("Unexpected modal dialog during Cabrillo export");
        }
    });
    driver.start();

    auto *action = m_window->findChild<QAction *>(QStringLiteral("exportCabrilloAction"));
    QVERIFY(action != nullptr);
    action->trigger();

    QVERIFY(optionsSeen);
    QVERIFY(disclosureSeen);
    QVERIFY(fileDialogSeen);
    QVERIFY(instructionsSeen);
    QVERIFY(QFileInfo::exists(exportPath));
    QFile exportedLog(exportPath);
    QVERIFY(exportedLog.open(QIODevice::ReadOnly));
    QVERIFY(exportedLog.readAll().contains("QSO:"));
}

void MainWindowUiTest::networkStatusListsConnectedStations()
{
    auto *selector = m_window->findChild<QComboBox *>(QStringLiteral("contestSelector"));
    QVERIFY(selector != nullptr);
    QString error;
    const auto logs = m_repository->contests(&error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    const auto log = std::find_if(logs.cbegin(), logs.cend(), [selector](const Contest &item) {
        return item.id == selector->currentData().toLongLong();
    });
    QVERIFY(log != logs.cend());
    const QString yaml = m_repository->contestDefinitionYaml(log->id, &error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    ContestDefinition definition;
    QVERIFY2(ContestDefinitionLoader().loadText(
        yaml, QStringLiteral("UI network test"), definition, &error), qPrintable(error));
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    CentralRepository central;
    QVERIFY2(central.initialize(directory.path(), &error), qPrintable(error));
    QVERIFY2(central.createLog(definition, yaml, *log, &error) > 0, qPrintable(error));
    const QString peerUuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
    SyncServer server(central);
    QVERIFY2(server.hostOpenLog(log->logUuid, QStringLiteral("HOST"), &error),
             qPrintable(error));
    QVERIFY2(server.listenTrustedNetwork(
        QStringLiteral("127.0.0.1"), 0, 4, &error), qPrintable(error));
    SyncClientConfiguration configuration;
    configuration.host = QStringLiteral("127.0.0.1");
    configuration.port = server.serverPort();
    configuration.trustedNetworkMode = true;
    configuration.stationUuid = peerUuid;
    configuration.computerName = QStringLiteral("RADIO-B");
    configuration.stationCallsign = QStringLiteral("SP9PEER");
    configuration.operatorName = QStringLiteral("Anna SP9ABC");
    configuration.logUuid = log->logUuid;
    configuration.contestDefinitionSha256 = QString::fromLatin1(
        QCryptographicHash::hash(yaml.toUtf8(), QCryptographicHash::Sha256).toHex());
    SyncClient peer;
    peer.connectToServer(configuration);
    QTRY_COMPARE(peer.state(), SyncClient::State::Ready);
    peer.setOperatingState(QStringLiteral("20m"), QStringLiteral("SSB"));

    auto *configure = m_window->findChild<QAction *>(
        QStringLiteral("configureNetworkConnectionAction"));
    QVERIFY(configure != nullptr);
    runWhenModalAppears([&](QDialog *dialog) {
        dialog->findChild<QLineEdit *>(QStringLiteral("syncServerHost"))
            ->setText(QStringLiteral("127.0.0.1"));
        dialog->findChild<QSpinBox *>(QStringLiteral("syncServerPort"))
            ->setValue(server.serverPort());
        auto *logSelector = dialog->findChild<QComboBox *>(QStringLiteral("syncLogSelector"));
        logSelector->setCurrentIndex(logSelector->findData(log->logUuid));
        dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
    });
    QVERIFY(QMetaObject::invokeMethod(m_window.get(), "configureClientConnection",
                                      Qt::DirectConnection));
    QTRY_COMPARE(server.connectedStations(log->logUuid).size(), 3);
    QSettings connectionSettings;
    QCOMPARE(connectionSettings.value(QStringLiteral("network/client/host")).toString(),
             QStringLiteral("127.0.0.1"));
    QCOMPARE(connectionSettings.value(QStringLiteral("network/client/port")).toInt(),
             static_cast<int>(server.serverPort()));
    QCOMPARE(connectionSettings.value(QStringLiteral("network/client/logUuid")).toString(),
             log->logUuid);
    QVERIFY(!connectionSettings.value(
                 QStringLiteral("network/client/autoStart")).toBool());

    auto *stationsDock =
        m_window->findChild<QDockWidget *>(QStringLiteral("networkStationsDock"));
    QVERIFY(stationsDock != nullptr);
    stationsDock->show();
    auto *dockTable =
        m_window->findChild<QTableWidget *>(QStringLiteral("networkStationsTable"));
    QVERIFY(dockTable != nullptr);
    QTRY_VERIFY([dockTable] {
            for (int row = 0; row < dockTable->rowCount(); ++row) {
                if (dockTable->item(row, 0)->text() == QStringLiteral("RADIO-B")) {
                    return dockTable->item(row, 1)->text() == QStringLiteral("20m")
                        && dockTable->item(row, 2)->text() == QStringLiteral("SSB");
                }
            }
            return false;
        }());

    auto *statusAction = m_window->findChild<QAction *>(QStringLiteral("networkStatusAction"));
    QVERIFY(statusAction != nullptr);
    bool dialogSeen = false;
    runWhenModalAppears([&](QDialog *dialog) {
        QTimer::singleShot(15000, dialog, &QDialog::reject);
        QCOMPARE(dialog->objectName(), QStringLiteral("networkStatusDialog"));
        dialogSeen = true;
        auto *stations = dialog->findChild<QTableWidget *>(
            QStringLiteral("connectedStationsTable"));
        auto *label = dialog->findChild<QLabel *>(QStringLiteral("connectedStationsStatus"));
        auto *timer = dialog->findChild<QTimer *>(
            QStringLiteral("connectedStationsRefreshTimer"));
        QVERIFY(stations != nullptr);
        QVERIFY(label != nullptr);
        QVERIFY(timer != nullptr);
        QCOMPARE(timer->interval(), 5000);
        QTRY_COMPARE(stations->rowCount(), 3);
        QCOMPARE(label->text(), QStringLiteral("Connected stations for this log: 3"));
        QSet<QString> computers;
        for (int row = 0; row < stations->rowCount(); ++row) {
            computers.insert(stations->item(row, 0)->text());
            if (stations->item(row, 0)->text() == QHostInfo::localHostName()) {
                QCOMPARE(stations->item(row, 5)->text(),
                         QStringLiteral("Connected (this station)"));
                QCOMPARE(stations->item(row, 1)->text(), QStringLiteral("SP9TEST"));
                QCOMPARE(stations->item(row, 2)->text(), QStringLiteral("Not provided"));
            } else if (stations->item(row, 0)->text() == QStringLiteral("RADIO-B")) {
                QCOMPARE(stations->item(row, 1)->text(), QStringLiteral("SP9PEER"));
                QCOMPARE(stations->item(row, 2)->text(), QStringLiteral("Anna SP9ABC"));
                QCOMPARE(stations->item(row, 3)->text(), QStringLiteral("20m"));
                QCOMPARE(stations->item(row, 4)->text(), QStringLiteral("SSB"));
            }
            for (int column = 0; column < stations->columnCount(); ++column) {
                QVERIFY(QUuid(stations->item(row, column)->text()).isNull());
            }
        }
        QCOMPARE(computers, (QSet<QString>{QHostInfo::localHostName(),
                                          QStringLiteral("RADIO-B"), QStringLiteral("HOST")}));
        peer.setStationIdentity(QStringLiteral("SP9NEW"), QStringLiteral("Jan SP9XYZ"));
        dialog->findChild<QPushButton *>(QStringLiteral("refreshNetworkStatusButton"))->click();
        QTRY_VERIFY([&] {
            for (int row = 0; row < stations->rowCount(); ++row) {
                if (stations->item(row, 0)->text() == QStringLiteral("RADIO-B")) {
                    return stations->item(row, 2)->text() == QStringLiteral("Jan SP9XYZ");
                }
            }
            return false;
        }());
        timer->setInterval(20);
        peer.disconnectFromServer();
        QTRY_COMPARE(stations->rowCount(), 2);

        timer->stop();
        peer.connectToServer(configuration);
        QTRY_COMPARE(peer.state(), SyncClient::State::Ready);
        dialog->findChild<QPushButton *>(QStringLiteral("refreshNetworkStatusButton"))->click();
        QTRY_COMPARE(stations->rowCount(), 3);
        auto *disconnect = m_window->findChild<QAction *>(
            QStringLiteral("disconnectNetworkConnectionAction"));
        QVERIFY(disconnect != nullptr);
        disconnect->trigger();
        QTRY_COMPARE(stations->rowCount(), 0);
        QVERIFY(label->text().contains(QStringLiteral("not connected")));
        dialog->accept();
    });
    statusAction->trigger();
    QVERIFY(dialogSeen);
    connectionSettings.setValue(QStringLiteral("network/client/autoStart"), true);
    connectionSettings.sync();
    m_window.reset();
    m_window = std::make_unique<MainWindow>(*m_repository);
    m_window->show();
    QTRY_COMPARE(server.connectedStations(log->logUuid).size(), 3);
    auto *reopenedSelector = m_window->findChild<QComboBox *>(
        QStringLiteral("contestSelector"));
    QVERIFY(reopenedSelector->count() > 1);
    reopenedSelector->setCurrentIndex(
        (reopenedSelector->currentIndex() + 1) % reopenedSelector->count());
    QTRY_COMPARE(server.connectedStations(log->logUuid).size(), 2);
}

void MainWindowUiTest::networkTxWaitsForPermissionAndStopsQueueOnDisconnect()
{
    auto *selector = m_window->findChild<QComboBox *>(QStringLiteral("contestSelector"));
    QString error;
    const auto logs = m_repository->contests(&error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    const auto log = std::find_if(logs.cbegin(), logs.cend(), [selector](const Contest &item) {
        return item.id == selector->currentData().toLongLong();
    });
    QVERIFY(log != logs.cend());
    const QString yaml = m_repository->contestDefinitionYaml(log->id, &error);
    ContestDefinition definition;
    QVERIFY2(ContestDefinitionLoader().loadText(
        yaml, QStringLiteral("UI TX test"), definition, &error), qPrintable(error));
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    CentralRepository central;
    QVERIFY2(central.initialize(directory.path(), &error), qPrintable(error));
    QVERIFY2(central.createLog(definition, yaml, *log, &error) > 0, qPrintable(error));
    SyncServer server(central);
    QVERIFY2(server.hostOpenLog(log->logUuid, QStringLiteral("HOST"), &error),
             qPrintable(error));
    QVERIFY2(server.listenTrustedNetwork(QStringLiteral("127.0.0.1"), 0, 4, &error),
             qPrintable(error));

    runWhenModalAppears([&](QDialog *dialog) {
        dialog->findChild<QLineEdit *>(QStringLiteral("syncServerHost"))
            ->setText(QStringLiteral("127.0.0.1"));
        dialog->findChild<QSpinBox *>(QStringLiteral("syncServerPort"))
            ->setValue(server.serverPort());
        auto *logSelector = dialog->findChild<QComboBox *>(QStringLiteral("syncLogSelector"));
        logSelector->setCurrentIndex(logSelector->findData(log->logUuid));
        dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
    });
    QVERIFY(QMetaObject::invokeMethod(m_window.get(), "configureClientConnection",
                                      Qt::DirectConnection));
    QTRY_COMPARE(server.connectedStations(log->logUuid).size(), 2);
    QSettings settings;
    settings.setValue(QStringLiteral("cw/type"), static_cast<int>(CwKeyerType::Mock));
    settings.setValue(QStringLiteral("cw/radioIndex"), 0);
    m_window->findChild<QAction *>(QStringLiteral("reconnectCwKeyerAction"))->trigger();
    auto *cwStatus = m_window->findChild<QLabel *>(QStringLiteral("cwKeyerStatus"));
    QTRY_VERIFY(cwStatus->text().contains(QStringLiteral("CW: Ready")));
    auto *button = m_window->findChild<QPushButton *>(QStringLiteral("functionKey1"));
    QVERIFY(button);
    QTest::qWait(10100);
    QString blocker;
    QVERIFY(server.acquireHostTx(QStringLiteral("40m"), &blocker));
    button->click();
    QVERIFY(message().contains(QStringLiteral("HOST")));
    QVERIFY(!cwStatus->text().contains(QStringLiteral("Sending CW.")));

    server.releaseHostTx(QStringLiteral("40m"));
    button->click();
    QTRY_VERIFY(cwStatus->text().contains(QStringLiteral("Sending CW.")));
    button->click();
    QTRY_VERIFY(cwStatus->text().contains(QStringLiteral("queue 1")));
    server.close();
    QTRY_VERIFY(cwStatus->text().contains(QStringLiteral("queue 0")));
    QVERIFY(cwStatus->text().contains(QStringLiteral("TX VFO")));
    button->click();
    QVERIFY(message().contains(QStringLiteral("TX unavailable")));
}

void MainWindowUiTest::dxClusterDialogSelectsDirectoryOrCustomServer()
{
    QSettings settings;
    settings.setValue(QStringLiteral("dxCluster/host"), QStringLiteral("my.cluster.test"));
    settings.setValue(QStringLiteral("dxCluster/port"), 7777);
    QAction *configureCluster = nullptr;
    for (QAction *action : m_window->findChildren<QAction *>()) {
        if (action->text() == QStringLiteral("&DX cluster...")) {
            configureCluster = action;
            break;
        }
    }
    QVERIFY(configureCluster != nullptr);

    bool dialogSeen = false;
    runWhenModalAppears([&dialogSeen](QDialog *dialog) {
        dialogSeen = true;
        auto *server = dialog->findChild<QComboBox *>(QStringLiteral("dxClusterServer"));
        auto *host = dialog->findChild<QLineEdit *>(QStringLiteral("dxClusterHost"));
        auto *port = dialog->findChild<QSpinBox *>(QStringLiteral("dxClusterPort"));
        QVERIFY(server != nullptr);
        QVERIFY(host != nullptr);
        QVERIFY(port != nullptr);
        QCOMPARE(server->count(), 28);
        QCOMPARE(server->currentIndex(), 0);
        QCOMPARE(host->text(), QStringLiteral("my.cluster.test"));
        QCOMPARE(port->value(), 7777);

        const int cluster = server->findText(QStringLiteral("SR4DXCW"),
                                             Qt::MatchStartsWith);
        QVERIFY(cluster > 0);
        server->setCurrentIndex(cluster);
        QCOMPARE(host->text(), QStringLiteral("dx.jestok.com"));
        QCOMPARE(port->value(), 7300);
        QVERIFY(!host->isEnabled());
        QVERIFY(!port->isEnabled());

        server->setCurrentIndex(0);
        QVERIFY(host->isEnabled());
        QVERIFY(port->isEnabled());
        host->setText(QStringLiteral("custom.cluster.test"));
        port->setValue(7373);
        QCOMPARE(host->text(), QStringLiteral("custom.cluster.test"));
        QCOMPARE(port->value(), 7373);
        dialog->reject();
    });
    configureCluster->trigger();
    QVERIFY(dialogSeen);
}

void MainWindowUiTest::dxClusterConnectionsPersistAndRestore()
{
    QAction *configureCluster = nullptr;
    for (QAction *action : m_window->findChildren<QAction *>()) {
        if (action->objectName() == QLatin1String("configureDxClusterAction")) {
            configureCluster = action;
            break;
        }
    }
    if (configureCluster == nullptr) {
        for (QAction *action : m_window->findChildren<QAction *>()) {
            if (action->text() == QStringLiteral("&DX cluster...")) {
                configureCluster = action;
                break;
            }
        }
    }
    QVERIFY(configureCluster != nullptr);

    const auto addConnection = [this, configureCluster](const QString &host, int port) {
        runWhenModalAppears([&host, port](QDialog *dialog) {
            auto *hostEdit = dialog->findChild<QLineEdit *>(
                QStringLiteral("dxClusterHost"));
            auto *portEdit = dialog->findChild<QSpinBox *>(
                QStringLiteral("dxClusterPort"));
            QVERIFY(hostEdit != nullptr);
            QVERIFY(portEdit != nullptr);
            hostEdit->setText(host);
            portEdit->setValue(port);
            dialog->accept();
        });
        configureCluster->trigger();
    };
    addConnection(QStringLiteral("127.0.0.1"), 1);
    addConnection(QStringLiteral("127.0.0.1"), 2);
    const QVariantList stored =
        QSettings().value(QStringLiteral("dxCluster/connections")).toList();
    QCOMPARE(stored.size(), 2);

    m_window.reset();
    m_window = std::make_unique<MainWindow>(*m_repository);
    m_window->show();
    QCoreApplication::processEvents();
    auto *selector = m_window->findChild<QComboBox *>(
        QStringLiteral("dxClusterConnectionSelector"));
    QVERIFY(selector != nullptr);
    QCOMPARE(selector->count(), 3);
    QCOMPARE(selector->itemText(1), QStringLiteral("127.0.0.1:1"));
    QCOMPARE(selector->itemText(2), QStringLiteral("127.0.0.1:2"));
}

void MainWindowUiTest::radioConfigDialogPersistsHamlibAndCatTimingOptions()
{
    QAction *configureRadioB = nullptr;
    for (QAction *action : m_window->findChildren<QAction *>()) {
        if (action->text() == QStringLiteral("Radio B CAT settings...")) {
            configureRadioB = action;
            break;
        }
    }
    QVERIFY(configureRadioB != nullptr);

    bool dialogSeen = false;
    int selectedModelId = 1;
    const QVector<RadioModel> models = availableRadioModels();
#ifdef LOGGER_WITH_HAMLIB
    QVERIFY2(!models.isEmpty(), "Hamlib returned no radio models");
#endif
    if (!models.isEmpty()) {
        selectedModelId = models.constFirst().id;
    }
    runWhenModalAppears([&dialogSeen, &selectedModelId](QDialog *dialog) {
        dialogSeen = true;
        auto *backend = dialog->findChild<QComboBox *>(QStringLiteral("radioBackend"));
        auto *model = dialog->findChild<QComboBox *>(QStringLiteral("radioHamlibModel"));
        auto *transport = dialog->findChild<QComboBox *>(QStringLiteral("radioTransport"));
        auto *host = dialog->findChild<QLineEdit *>(QStringLiteral("radioTcpHost"));
        auto *port = dialog->findChild<QSpinBox *>(QStringLiteral("radioTcpPort"));
        auto *pollInterval =
            dialog->findChild<QComboBox *>(QStringLiteral("radioPollInterval"));
        auto *timeout = dialog->findChild<QSpinBox *>(QStringLiteral("radioTimeout"));
        auto *rtsState = dialog->findChild<QComboBox *>(QStringLiteral("radioRtsState"));
        auto *dtrState = dialog->findChild<QComboBox *>(QStringLiteral("radioDtrState"));
        auto *dataBits = dialog->findChild<QComboBox *>(QStringLiteral("radioDataBits"));
        auto *stopBits = dialog->findChild<QComboBox *>(QStringLiteral("radioStopBits"));
        auto *parity = dialog->findChild<QComboBox *>(QStringLiteral("radioParity"));
        auto *handshake = dialog->findChild<QComboBox *>(QStringLiteral("radioHandshake"));
        QVERIFY(backend != nullptr);
        QVERIFY(model != nullptr);
        QVERIFY(transport != nullptr);
        QVERIFY(host != nullptr);
        QVERIFY(port != nullptr);
        QVERIFY(pollInterval != nullptr);
        QVERIFY(timeout != nullptr);
        QVERIFY(rtsState != nullptr);
        QVERIFY(dtrState != nullptr);
        QVERIFY(dataBits != nullptr);
        QVERIFY(stopBits != nullptr);
        QVERIFY(parity != nullptr);
        QVERIFY(handshake != nullptr);

        backend->setCurrentIndex(backend->findData(static_cast<int>(RadioBackendType::Hamlib)));
        model->setCurrentIndex(model->findData(selectedModelId));
        QCOMPARE(model->currentData().toInt(), selectedModelId);
        QVERIFY(dialog->findChild<QGroupBox *>(QStringLiteral("radioSerialGroup"))->isVisible());
        rtsState->setCurrentIndex(
            rtsState->findData(static_cast<int>(SerialControlState::On)));
        dtrState->setCurrentIndex(
            dtrState->findData(static_cast<int>(SerialControlState::Off)));
        dataBits->setCurrentIndex(dataBits->findData(7));
        stopBits->setCurrentIndex(stopBits->findData(2));
        parity->setCurrentIndex(parity->findData(static_cast<int>(SerialParity::Even)));
        handshake->setCurrentIndex(
            handshake->findData(static_cast<int>(SerialHandshake::Hardware)));
        transport->setCurrentIndex(
            transport->findData(static_cast<int>(RadioTransport::Tcp)));
        QVERIFY(!dialog->findChild<QGroupBox *>(QStringLiteral("radioSerialGroup"))->isVisible());
        QVERIFY(dialog->findChild<QGroupBox *>(QStringLiteral("radioTcpGroup"))->isVisible());
        host->setText(QStringLiteral("localhost"));
        port->setValue(4533);
        pollInterval->setCurrentIndex(pollInterval->findData(500));
        timeout->setValue(4200);
        dialog->findChild<QPushButton *>(QStringLiteral("radioSaveButton"))->click();
    });
    configureRadioB->trigger();
    QVERIFY(dialogSeen);

    QSettings settings;
    QCOMPARE(settings.value(QStringLiteral("radio/B/backend")).toInt(),
             static_cast<int>(RadioBackendType::Hamlib));
    QCOMPARE(settings.value(QStringLiteral("radio/B/modelId")).toInt(), selectedModelId);
    QCOMPARE(settings.value(QStringLiteral("radio/B/transport")).toInt(),
             static_cast<int>(RadioTransport::Tcp));
    QCOMPARE(settings.value(QStringLiteral("radio/B/host")).toString(),
             QStringLiteral("localhost"));
    QCOMPARE(settings.value(QStringLiteral("radio/B/port")).toInt(), 4533);
    QCOMPARE(settings.value(QStringLiteral("radio/B/pollIntervalMs")).toInt(), 500);
    QCOMPARE(settings.value(QStringLiteral("radio/B/timeoutMs")).toInt(), 4200);
    QCOMPARE(settings.value(QStringLiteral("radio/B/rtsState")).toInt(),
             static_cast<int>(SerialControlState::On));
    QCOMPARE(settings.value(QStringLiteral("radio/B/dtrState")).toInt(),
             static_cast<int>(SerialControlState::Off));
    QCOMPARE(settings.value(QStringLiteral("radio/B/dataBits")).toInt(), 7);
    QCOMPARE(settings.value(QStringLiteral("radio/B/stopBits")).toInt(), 2);
    QCOMPARE(settings.value(QStringLiteral("radio/B/parity")).toInt(),
             static_cast<int>(SerialParity::Even));
    QCOMPARE(settings.value(QStringLiteral("radio/B/handshake")).toInt(),
             static_cast<int>(SerialHandshake::Hardware));
    QVERIFY(!settings.contains(QStringLiteral("radio/A/modelId")));
}

void MainWindowUiTest::otrspConfigDialogPersistsTcpFocusAndAuxiliaryMappings()
{
    auto *configure = m_window->findChild<QAction *>(
        QStringLiteral("configureOtrspAction"));
    QVERIFY(configure != nullptr);

    bool dialogSeen = false;
    runWhenModalAppears([&dialogSeen](QDialog *dialog) {
        dialogSeen = true;
        auto *enabled = dialog->findChild<QCheckBox *>(
            QStringLiteral("otrspEnabled"));
        auto *transport = dialog->findChild<QComboBox *>(
            QStringLiteral("otrspTransport"));
        auto *host = dialog->findChild<QLineEdit *>(QStringLiteral("otrspHost"));
        auto *port = dialog->findChild<QSpinBox *>(QStringLiteral("otrspPort"));
        auto *timeout = dialog->findChild<QSpinBox *>(
            QStringLiteral("otrspTimeout"));
        auto *receive = dialog->findChild<QComboBox *>(
            QStringLiteral("otrspReceiveMode"));
        auto *verify = dialog->findChild<QCheckBox *>(
            QStringLiteral("otrspVerifyTransmitFocus"));
        auto *autoConnect = dialog->findChild<QCheckBox *>(
            QStringLiteral("otrspAutoConnect"));
        auto *auxPortA = dialog->findChild<QSpinBox *>(
            QStringLiteral("otrspAuxiliaryPortA"));
        auto *auxPortB = dialog->findChild<QSpinBox *>(
            QStringLiteral("otrspAuxiliaryPortB"));
        auto *auxMapA = dialog->findChild<QLineEdit *>(
            QStringLiteral("otrspAuxiliaryMapA"));
        auto *auxMapB = dialog->findChild<QLineEdit *>(
            QStringLiteral("otrspAuxiliaryMapB"));
        auto *save = dialog->findChild<QPushButton *>(
            QStringLiteral("otrspSaveButton"));
        QVERIFY(enabled != nullptr);
        QVERIFY(transport != nullptr);
        QVERIFY(host != nullptr);
        QVERIFY(port != nullptr);
        QVERIFY(timeout != nullptr);
        QVERIFY(receive != nullptr);
        QVERIFY(verify != nullptr);
        QVERIFY(autoConnect != nullptr);
        QVERIFY(auxPortA != nullptr);
        QVERIFY(auxPortB != nullptr);
        QVERIFY(auxMapA != nullptr);
        QVERIFY(auxMapB != nullptr);
        QVERIFY(save != nullptr);

        enabled->setChecked(true);
        transport->setCurrentIndex(
            transport->findData(static_cast<int>(OtrspTransport::Tcp)));
        host->setText(QStringLiteral("127.0.0.1"));
        port->setValue(9400);
        timeout->setValue(1500);
        receive->setCurrentIndex(
            receive->findData(static_cast<int>(OtrspReceiveMode::Stereo)));
        verify->setChecked(true);
        autoConnect->setChecked(true);
        auxPortA->setValue(3);
        auxPortB->setValue(4);
        auxMapA->setText(QStringLiteral("20m=256"));
        auxMapB->setText(QStringLiteral("2m=8"));
        save->click();
        QVERIFY(dialog->isVisible());
        QVERIFY(dialog->findChild<QLabel *>(
            QStringLiteral("otrspTestResult"))->text().contains(
                QStringLiteral("OTRSP")));

        auxMapA->setText(QStringLiteral("20m=3, 40m=7"));
        save->click();
    });
    configure->trigger();
    QVERIFY(dialogSeen);

    QSettings settings;
    QVERIFY(settings.value(QStringLiteral("otrsp/enabled")).toBool());
    QCOMPARE(settings.value(QStringLiteral("otrsp/transport")).toInt(),
             static_cast<int>(OtrspTransport::Tcp));
    QCOMPARE(settings.value(QStringLiteral("otrsp/host")).toString(),
             QStringLiteral("127.0.0.1"));
    QCOMPARE(settings.value(QStringLiteral("otrsp/port")).toInt(), 9400);
    QCOMPARE(settings.value(QStringLiteral("otrsp/timeoutMs")).toInt(), 1500);
    QCOMPARE(settings.value(QStringLiteral("otrsp/receiveMode")).toInt(),
             static_cast<int>(OtrspReceiveMode::Stereo));
    QVERIFY(settings.value(QStringLiteral("otrsp/verifyTransmitFocus")).toBool());
    QVERIFY(settings.value(QStringLiteral("otrsp/autoConnect")).toBool());
    QCOMPARE(settings.value(QStringLiteral("otrsp/auxiliaryPortA")).toInt(), 3);
    QCOMPARE(settings.value(QStringLiteral("otrsp/auxiliaryPortB")).toInt(), 4);
    const QVariantMap valuesA =
        settings.value(QStringLiteral("otrsp/auxiliaryBandValuesA")).toMap();
    QCOMPARE(valuesA.value(QStringLiteral("20m")).toInt(), 3);
    QCOMPARE(valuesA.value(QStringLiteral("40m")).toInt(), 7);
    const QVariantMap valuesB =
        settings.value(QStringLiteral("otrsp/auxiliaryBandValuesB")).toMap();
    QCOMPARE(valuesB.value(QStringLiteral("2m")).toInt(), 8);
}

void MainWindowUiTest::cwKeyerDialogPersistsSerialDeviceAndOutputLine()
{
    QAction *configureCw = nullptr;
    for (QAction *action : m_window->findChildren<QAction *>()) {
        if (action->text() == QStringLiteral("CW keyer...")) {
            configureCw = action;
            break;
        }
    }
    QVERIFY(configureCw != nullptr);

    bool dialogSeen = false;
    runWhenModalAppears([&dialogSeen](QDialog *dialog) {
        dialogSeen = true;
        auto *device = dialog->findChild<QLineEdit *>(QStringLiteral("cwSerialDevice"));
        auto *line = dialog->findChild<QComboBox *>(QStringLiteral("cwSerialLine"));
        QVERIFY(device != nullptr);
        QVERIFY(line != nullptr);
        QVERIFY(dialog->findChild<QComboBox *>(QStringLiteral("cwKeyerProvider"))
                == nullptr);
        device->setText(QStringLiteral("/dev/ttyUSB0"));
        line->setCurrentIndex(line->findData(static_cast<int>(CwKeyerSerialLine::Rts)));
        dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
    });
    configureCw->trigger();
    QVERIFY(dialogSeen);

    QSettings settings;
    QCOMPARE(settings.value(QStringLiteral("cw/serial/devicePath")).toString(),
             QStringLiteral("/dev/ttyUSB0"));
    QCOMPARE(settings.value(QStringLiteral("cw/serial/line")).toInt(),
             static_cast<int>(CwKeyerSerialLine::Rts));
    QCOMPARE(settings.value(QStringLiteral("cw/type")).toInt(),
             static_cast<int>(CwKeyerType::Serial));
}

void MainWindowUiTest::gttyClicksAndRunsMacros()
{
    FakeGtty server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    auto *selector = m_window->findChild<QComboBox *>(QStringLiteral("contestSelector"));
    const int contest = selector->findText(QStringLiteral("Worked All Europe DX Contest (RTTY)"));
    QVERIFY(contest >= 0);
    selector->setCurrentIndex(contest);
    QCoreApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(exchangeEdit(QStringLiteral("serial")));
    QCOMPARE(m_window->findChild<QComboBox *>(QStringLiteral("modeSelectorA"))->currentText(),
             QStringLiteral("RTTY"));
    runWhenModalAppears([&](QDialog *dialog) {
        dialog->findChild<QCheckBox *>(QStringLiteral("gttyEnabled"))->setChecked(true);
        dialog->findChild<QSpinBox *>(QStringLiteral("gttyPort"))->setValue(server.serverPort());
        auto *mode = dialog->findChild<QComboBox *>(QStringLiteral("gttyCatMode"));
        mode->setCurrentIndex(mode->findData(QStringLiteral("PKTUSB")));
        dialog->accept();
    });
    m_window->findChild<QAction *>(QStringLiteral("configureGttyAction"))->trigger();
    auto *status = m_window->findChild<QLabel *>(QStringLiteral("gttyStatus"));
    QTRY_COMPARE(status->text(), QStringLiteral("GTTY: RX"));
    connectMockGttyRadio();
    server.call = QStringLiteral("SP6ABC");
    server.exchange = QStringLiteral("123");
    QTest::qWait(1200);
    QVERIFY(callEdit()->text().isEmpty());
    QVERIFY(exchangeEdit(QStringLiteral("serial"))->text().isEmpty());
    server.click(QStringLiteral("call"), QStringLiteral("SP6ABC"));
    server.click(QStringLiteral("exchange"), QStringLiteral("123"));
    QTRY_COMPARE(callEdit()->text(), QStringLiteral("SP6ABC"));
    QCOMPARE(exchangeEdit(QStringLiteral("serial"))->text(), QStringLiteral("123"));

    callEdit()->setText(QStringLiteral("SP9MAN"));
    server.click(QStringLiteral("call"), QStringLiteral("SP6ABC"));
    QTRY_COMPARE(callEdit()->text(), QStringLiteral("SP6ABC"));
    server.click(QStringLiteral("call"), QStringLiteral("SP9MAN"));
    server.click(QStringLiteral("exchange"), QStringLiteral("456"));
    QTRY_COMPARE(callEdit()->text(), QStringLiteral("SP9MAN"));
    QCOMPARE(exchangeEdit(QStringLiteral("serial"))->text(), QStringLiteral("456"));
    server.click(QStringLiteral("call"), QStringLiteral("SP1OLD"));
    server.session = QStringLiteral("b2");
    server.clicks.clear();
    server.click(QStringLiteral("call"), QStringLiteral("SP2OLD"));
    QTRY_VERIFY(message().contains(QStringLiteral("events were lost")));
    QCOMPARE(callEdit()->text(), QStringLiteral("SP9MAN"));
    server.click(QStringLiteral("call"), QStringLiteral("SP3NEW"));
    QTRY_COMPARE(callEdit()->text(), QStringLiteral("SP3NEW"));
    server.overflow = true;
    server.click(QStringLiteral("call"), QStringLiteral("SP4OLD"));
    QTRY_VERIFY(!server.overflow);
    QTRY_VERIFY(message().contains(QStringLiteral("events were lost")));
    QCOMPARE(callEdit()->text(), QStringLiteral("SP3NEW"));
    server.click(QStringLiteral("call"), QStringLiteral("SP5OLD"));
    server.nextClickResponse = QStringLiteral("v1|b2|999|ok\n999|call|SP5OLD");
    QTRY_COMPARE(status->text(), QStringLiteral("GTTY: invalid click events"));
    QCOMPARE(callEdit()->text(), QStringLiteral("SP3NEW"));
    QTRY_COMPARE(status->text(), QStringLiteral("GTTY: RX"));
    QCOMPARE(callEdit()->text(), QStringLiteral("SP3NEW"));
    callEdit()->setText(QStringLiteral("SP9MAN"));
    QSettings().setValue(QStringLiteral("cw/functionKeys/F2/text"),
        QStringLiteral("{CALL} DE {MYCALL} {SENT} {SERIAL} {NR} {serial}"));
    server.requests.clear();
    server.arguments.clear();
    m_window->findChild<QPushButton *>(QStringLiteral("functionKey2"))->click();
    QTRY_VERIFY(server.requests.contains(QStringLiteral("gtty.transmit_text")));
    const int macroIndex = server.requests.indexOf(QStringLiteral("gtty.transmit_text"));
    QVERIFY(macroIndex >= 1);
    QCOMPARE(server.requests.at(macroIndex - 1), QStringLiteral("modem.get_mode"));
    QCOMPARE(server.arguments.at(macroIndex), QStringLiteral("SP9MAN DE SP9TEST 001 001 001 001"));
    QTRY_VERIFY(m_window->statusBar()->currentMessage().contains(QStringLiteral("accepted")));
    QTRY_VERIFY(!QSettings().value(QStringLiteral("gtty/txUncertain")).toBool());
    QCOMPARE(m_window->findChild<QComboBox *>(QStringLiteral("modeSelectorA"))->currentText(),
             QStringLiteral("RTTY"));

    server.holdMode = true;
    m_window->findChild<QPushButton *>(QStringLiteral("functionKey2"))->click();
    QTRY_VERIFY(!server.pending.isNull());
    callEdit()->setText(QStringLiteral("SP7NEW"));
    server.holdMode = false;
    server.releaseMacro();
    QTRY_VERIFY(message().contains(QStringLiteral("context changed")));
    QCOMPARE(server.requests.count(QStringLiteral("gtty.transmit_text")), 1);
    callEdit()->setText(QStringLiteral("SP9MAN"));

    QSettings().setValue(QStringLiteral("otrsp/enabled"), true);
    const int before = server.requests.count(QStringLiteral("gtty.transmit_text"));
    m_window->findChild<QPushButton *>(QStringLiteral("functionKey1"))->click();
    QVERIFY(message().contains(QStringLiteral("without OTRSP")));
    QTest::qWait(100);
    QCOMPARE(server.requests.count(QStringLiteral("gtty.transmit_text")), before);
    QSettings().setValue(QStringLiteral("otrsp/enabled"), false);
    server.mode = QStringLiteral("PSK31");
    m_window->findChild<QPushButton *>(QStringLiteral("functionKey1"))->click();
    QTRY_VERIFY(message().contains(QStringLiteral("not in RTTY mode")));
    QCOMPARE(server.requests.count(QStringLiteral("gtty.transmit_text")), before);
    server.mode = QStringLiteral("RTTY");
    server.holdMacro = true;
    m_window->findChild<QPushButton *>(QStringLiteral("functionKey1"))->click();
    QTRY_VERIFY(!server.pending.isNull());
    const int pendingCount = server.requests.count(QStringLiteral("gtty.transmit_text"));
    const int abortCount = server.requests.count(QStringLiteral("main.abort"));
    m_window->findChild<QAction *>(QStringLiteral("abortGttyAction"))->trigger();
    m_window->findChild<QPushButton *>(QStringLiteral("functionKey2"))->click();
    QCOMPARE(server.requests.count(QStringLiteral("gtty.transmit_text")), pendingCount);
    QCOMPARE(server.requests.count(QStringLiteral("main.abort")), abortCount);
    server.holdMacro = false;
    server.releaseMacro();
    QTRY_COMPARE(server.requests.count(QStringLiteral("main.abort")), abortCount + 1);
    QTRY_VERIFY(m_window->statusBar()->currentMessage().contains(QStringLiteral("abort requested")));
    QTRY_VERIFY(!QSettings().value(QStringLiteral("gtty/txUncertain")).toBool());
    server.faultMacro = true;
    m_window->findChild<QPushButton *>(QStringLiteral("functionKey1"))->click();
    QTRY_VERIFY(message().contains(QStringLiteral("XML-RPC fault")));
    QVERIFY(QSettings().value(QStringLiteral("gtty/txUncertain")).toBool());
    const int afterFault = server.requests.count(QStringLiteral("gtty.transmit_text"));
    server.faultMacro = false;
    QTRY_VERIFY(m_window->statusBar()->currentMessage().contains(QStringLiteral("abort requested")));
    QTRY_VERIFY(!m_window->findChild<GttyClient *>()->busy());
    m_window->findChild<QPushButton *>(QStringLiteral("functionKey1"))->click();
    QVERIFY2(message().contains(QStringLiteral("uncertain")), qPrintable(message()));
    QCOMPARE(server.requests.count(QStringLiteral("gtty.transmit_text")), afterFault);
    m_window->findChild<QAction *>(QStringLiteral("abortGttyAction"))->trigger();
    QTRY_VERIFY(server.requests.contains(QStringLiteral("main.abort")));
    QTRY_VERIFY(m_window->statusBar()->currentMessage().contains(QStringLiteral("abort requested")));
    QTRY_VERIFY(!m_window->findChild<GttyClient *>()->busy());
    runWhenModalAppears([](QDialog *dialog) {
        auto *warning = qobject_cast<QMessageBox *>(dialog);
        QVERIFY(warning);
        warning->button(QMessageBox::Yes)->click();
    });
    m_window->findChild<QAction *>(QStringLiteral("clearGttyUncertaintyAction"))->trigger();
    QVERIFY(!QSettings().value(QStringLiteral("gtty/txUncertain")).toBool());
    m_window->findChild<QPushButton *>(QStringLiteral("functionKey1"))->click();
    QVERIFY(message().contains(QStringLiteral("Restart GTTY")));
    QCOMPARE(server.requests.count(QStringLiteral("gtty.transmit_text")), afterFault);
    server.session = QStringLiteral("c3");
    server.clicks.clear();
    QTRY_VERIFY(message().contains(QStringLiteral("events were lost")));
    m_window->findChild<QPushButton *>(QStringLiteral("functionKey2"))->click();
    QTRY_COMPARE(server.requests.count(QStringLiteral("gtty.transmit_text")), afterFault + 1);
    QTRY_VERIFY(!QSettings().value(QStringLiteral("gtty/txUncertain")).toBool());
    server.noClickInterface = true;
    QTRY_COMPARE(status->text(), QStringLiteral("GTTY: click interface unavailable"));
    server.click(QStringLiteral("call"), QStringLiteral("SP8OLD"));
    server.noClickInterface = false;
    QTRY_COMPARE(status->text(), QStringLiteral("GTTY: RX"));
    QCOMPARE(callEdit()->text(), QStringLiteral("SP9MAN"));
}

void MainWindowUiTest::gttyLiveInput()
{
    FakeGtty server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    auto *selector = m_window->findChild<QComboBox *>(QStringLiteral("contestSelector"));
    selector->setCurrentIndex(selector->findText(QStringLiteral("Worked All Europe DX Contest (RTTY)")));
    runWhenModalAppears([&](QDialog *dialog) {
        dialog->findChild<QCheckBox *>(QStringLiteral("gttyEnabled"))->setChecked(true);
        dialog->findChild<QSpinBox *>(QStringLiteral("gttyPort"))->setValue(server.serverPort());
        auto *mode = dialog->findChild<QComboBox *>(QStringLiteral("gttyCatMode"));
        mode->setCurrentIndex(mode->findData(QStringLiteral("PKTUSB")));
        dialog->accept();
    });
    m_window->findChild<QAction *>(QStringLiteral("configureGttyAction"))->trigger();
    QTRY_COMPARE(m_window->findChild<QLabel *>(QStringLiteral("gttyStatus"))->text(), QStringLiteral("GTTY: RX"));
    m_window->findChild<QAction *>(QStringLiteral("cwInputAction"))->trigger();
    auto *input = m_window->findChild<QLineEdit *>(QStringLiteral("cwMessageInput"));
    QVERIFY(input);
    QTest::keyClicks(input, "X");
    QVERIFY(input->text().isEmpty());
    QVERIFY(!server.requests.contains(QStringLiteral("gtty.live_start")));
    connectMockGttyRadio();
    QTest::keyClicks(input, "CQ");
    QTRY_VERIFY(server.requests.contains(QStringLiteral("gtty.live_start")));
    callEdit()->setText(QStringLiteral("14200"));
    QTest::keyClick(callEdit(), Qt::Key_Return);
    QVERIFY(message().contains(QStringLiteral("CAT tuning is blocked")));
    QCOMPARE(callEdit()->text(), QStringLiteral("14200"));
    callEdit()->clear();
    input->setFocus();
    QTest::keyClicks(input, " TEST");
    QTRY_VERIFY(server.requests.contains(QStringLiteral("gtty.live_append")));
    QTest::keyClick(input, Qt::Key_Return);
    QTRY_VERIFY(server.requests.contains(QStringLiteral("gtty.live_end")));
    QString sent;
    for (int i = 0; i < server.requests.size(); ++i) {
        if (server.requests.at(i) == QLatin1String("gtty.live_start")
            || server.requests.at(i) == QLatin1String("gtty.live_append"))
            sent += server.arguments.at(i);
    }
    QCOMPARE(sent, QStringLiteral("CQ TEST"));
    QVERIFY(!server.requests.contains(QStringLiteral("gtty.transmit_text")));
    QTRY_VERIFY(input->text().isEmpty());
    QTRY_VERIFY(!QSettings().value(QStringLiteral("gtty/txUncertain")).toBool());
    server.faultAbort = true;
    m_window->findChild<QAction *>(QStringLiteral("abortGttyAction"))->trigger();
    QTRY_VERIFY(message().contains(QStringLiteral("abort failed")));
    QVERIFY(QSettings().value(QStringLiteral("gtty/txUncertain")).toBool());
    m_window->findChild<QPushButton *>(QStringLiteral("functionKey2"))->click();
    QVERIFY(message().contains(QStringLiteral("uncertain")));
    QVERIFY(!server.requests.contains(QStringLiteral("gtty.transmit_text")));
}

void MainWindowUiTest::gttyUncertainSurvivesRestart()
{
    FakeGtty server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QSettings settings;
    settings.setValue(QStringLiteral("gtty/enabled"), true);
    settings.setValue(QStringLiteral("gtty/host"), QStringLiteral("127.0.0.1"));
    settings.setValue(QStringLiteral("gtty/port"), server.serverPort());
    settings.setValue(QStringLiteral("gtty/catMode"), QStringLiteral("RTTY"));
    settings.setValue(QStringLiteral("gtty/txUncertain"), true);
    settings.setValue(QStringLiteral("gtty/lastTxSession"), server.session);
    settings.sync();
    m_window.reset();
    m_window = std::make_unique<MainWindow>(*m_repository);
    m_window->show();
    auto *selector = m_window->findChild<QComboBox *>(QStringLiteral("contestSelector"));
    selector->setCurrentIndex(selector->findText(QStringLiteral("Worked All Europe DX Contest (RTTY)")));
    QTRY_COMPARE(m_window->findChild<QLabel *>(QStringLiteral("gttyStatus"))->text(), QStringLiteral("GTTY: RX"));
    m_window->findChild<QPushButton *>(QStringLiteral("functionKey1"))->click();
    QVERIFY(message().contains(QStringLiteral("uncertain")));
    QVERIFY(!server.requests.contains(QStringLiteral("gtty.transmit_text")));
    runWhenModalAppears([](QDialog *dialog) {
        auto *warning = qobject_cast<QMessageBox *>(dialog);
        QVERIFY(warning);
        warning->button(QMessageBox::Yes)->click();
    });
    m_window->findChild<QAction *>(QStringLiteral("clearGttyUncertaintyAction"))->trigger();
    m_window->findChild<QPushButton *>(QStringLiteral("functionKey1"))->click();
    QVERIFY(message().contains(QStringLiteral("Restart GTTY")));
    QVERIFY(!server.requests.contains(QStringLiteral("gtty.transmit_text")));
}

void MainWindowUiTest::realGttyRpcInterop()
{
    const QString executable = qEnvironmentVariable("GTTY_FLDIGI_TEST_SERVER");
    if (executable.isEmpty()) QSKIP("Set GTTY_FLDIGI_TEST_SERVER to the GTTY test_fldigi_rpc executable.");
    QTcpServer reserve;
    QVERIFY(reserve.listen(QHostAddress::LocalHost));
    const quint16 port = reserve.serverPort();
    reserve.close();
    QProcess server;
    server.start(executable, {QStringLiteral("--interop-server"), QString::number(port)});
    QVERIFY2(server.waitForStarted(), qPrintable(server.errorString()));
    QVERIFY2(server.waitForReadyRead(5000), qPrintable(server.errorString()));
    QVERIFY(server.readAllStandardOutput().contains("READY"));

    auto *selector = m_window->findChild<QComboBox *>(QStringLiteral("contestSelector"));
    selector->setCurrentIndex(selector->findText(QStringLiteral("Worked All Europe DX Contest (RTTY)")));
    runWhenModalAppears([&](QDialog *dialog) {
        dialog->findChild<QCheckBox *>(QStringLiteral("gttyEnabled"))->setChecked(true);
        dialog->findChild<QSpinBox *>(QStringLiteral("gttyPort"))->setValue(port);
        auto *mode = dialog->findChild<QComboBox *>(QStringLiteral("gttyCatMode"));
        mode->setCurrentIndex(mode->findData(QStringLiteral("RTTY")));
        dialog->accept();
    });
    m_window->findChild<QAction *>(QStringLiteral("configureGttyAction"))->trigger();
    QTRY_COMPARE(m_window->findChild<QLabel *>(QStringLiteral("gttyStatus"))->text(), QStringLiteral("GTTY: RX"));
    connectMockGttyRadio();
    m_window->findChild<QAction *>(QStringLiteral("cwInputAction"))->trigger();
    auto *input = m_window->findChild<QLineEdit *>(QStringLiteral("cwMessageInput"));
    QTest::keyClicks(input, "CQ");
    QTRY_VERIFY(QSettings().value(QStringLiteral("gtty/txUncertain")).toBool());
    QTest::keyClicks(input, " TEST");
    QTest::keyClick(input, Qt::Key_Return);
    QTRY_VERIFY(m_window->statusBar()->currentMessage().contains(QStringLiteral("finishing the live message")));
    QTRY_VERIFY(!QSettings().value(QStringLiteral("gtty/txUncertain")).toBool());
    QSettings().setValue(QStringLiteral("cw/functionKeys/F2/text"), QStringLiteral("DE {MYCALL} TEST"));
    m_window->findChild<QPushButton *>(QStringLiteral("functionKey2"))->click();
    QTRY_VERIFY(m_window->statusBar()->currentMessage().contains(QStringLiteral("GTTY accepted F2")));
    QTRY_VERIFY(!QSettings().value(QStringLiteral("gtty/txUncertain")).toBool());
    GttyClient client;
    client.setEndpoint(QUrl(QStringLiteral("http://127.0.0.1:%1").arg(port)));
    bool completed = false;
    QString received;
    QString error;
    QVERIFY(client.call(QStringLiteral("test.received_text"), {}, [&](const QVariant &value, const QString &failure) {
        received = value.toString();
        error = failure;
        completed = true;
    }));
    QTRY_VERIFY(completed);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(received, QStringLiteral("CQ TESTDE SP9TEST TEST"));
    server.terminate();
    QVERIFY(server.waitForFinished(5000));
    QCOMPARE(server.exitCode(), 0);
}

void MainWindowUiTest::gttyClickMultipleExchangeFields()
{
    QFile source(QStringLiteral(":/contests/wae-rtty.yaml"));
    QVERIFY(source.open(QIODevice::ReadOnly));
    QString yaml = QString::fromUtf8(source.readAll());
    yaml.replace(QStringLiteral("id: wae-rtty"), QStringLiteral("id: gtty-multiple"));
    yaml.replace(QStringLiteral("name: Worked All Europe DX Contest (RTTY)"),
                 QStringLiteral("name: GTTY multiple fields"));
    yaml.replace(QStringLiteral("    - {name: serial, label: Serial, type: integer, min: 1, max: 999999}"),
                 QStringLiteral("    - {name: report, label: RST, type: rst}\n"
                                "    - {name: zfirst, label: First, type: text, width: 4}\n"
                                "    - {name: asecond, label: Second, type: text, width: 4}"));
    ContestDefinition definition;
    QString error;
    QVERIFY2(ContestDefinitionLoader().loadText(yaml, QStringLiteral("gtty-multiple.yaml"),
                                                definition, &error), qPrintable(error));
    QVERIFY2(m_repository->saveContestDefinition(definition, yaml, &error), qPrintable(error));
    m_window.reset();
    m_window = std::make_unique<MainWindow>(*m_repository);
    m_window->show();
    auto *selector = m_window->findChild<QComboBox *>(QStringLiteral("contestSelector"));
    selector->setCurrentIndex(selector->findText(QStringLiteral("GTTY multiple fields")));
    QCoreApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(exchangeEdit(QStringLiteral("zfirst")));
    QVERIFY(exchangeEdit(QStringLiteral("asecond")));
    FakeGtty server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    runWhenModalAppears([&](QDialog *dialog) {
        dialog->findChild<QCheckBox *>(QStringLiteral("gttyEnabled"))->setChecked(true);
        dialog->findChild<QSpinBox *>(QStringLiteral("gttyPort"))->setValue(server.serverPort());
        auto *mode = dialog->findChild<QComboBox *>(QStringLiteral("gttyCatMode"));
        mode->setCurrentIndex(mode->findData(QStringLiteral("RTTY")));
        dialog->accept();
    });
    m_window->findChild<QAction *>(QStringLiteral("configureGttyAction"))->trigger();
    auto *status = m_window->findChild<QLabel *>(QStringLiteral("gttyStatus"));
    QTRY_COMPARE(status->text(), QStringLiteral("GTTY: RX"));
    server.click(QStringLiteral("exchange"), QStringLiteral("ABC"));
    server.click(QStringLiteral("exchange"), QStringLiteral("123"));
    QTRY_COMPARE(exchangeEdit(QStringLiteral("zfirst"))->text(), QStringLiteral("ABC"));
    QCOMPARE(exchangeEdit(QStringLiteral("asecond"))->text(), QStringLiteral("123"));
    server.click(QStringLiteral("exchange"), QStringLiteral("DEF"));
    QTRY_COMPARE(exchangeEdit(QStringLiteral("asecond"))->text(), QStringLiteral("DEF"));
    server.click(QStringLiteral("exchange"), QStringLiteral("TOOLONG"));
    QTRY_VERIFY(message().contains(QStringLiteral("too long")));
    QCOMPARE(exchangeEdit(QStringLiteral("asecond"))->text(), QStringLiteral("DEF"));
}

void MainWindowUiTest::gttyConditionalExchange_data()
{
    QTest::addColumn<QString>("station");
    QTest::addColumn<bool>("withCty");
    QTest::addColumn<QString>("expected");
    QTest::newRow("dx") << QStringLiteral("SP9TEST") << true << QStringLiteral("599 001 001 001");
    QTest::newRow("state") << QStringLiteral("W1TEST") << true << QStringLiteral("599 CA CA");
    QTest::newRow("missing-cty") << QStringLiteral("SP9TEST") << false << QString();
}

void MainWindowUiTest::gttyConditionalExchange()
{
    QFETCH(QString, station);
    QFETCH(bool, withCty);
    QFETCH(QString, expected);
    QFile source(QStringLiteral(LNXLOG_TEST_SOURCE_DIR "/contests/examples/arrl-rtty-roundup.yaml"));
    QVERIFY(source.open(QIODevice::ReadOnly));
    const QString yaml = QString::fromUtf8(source.readAll());
    ContestDefinition definition;
    QString error;
    QVERIFY2(ContestDefinitionLoader().loadText(yaml, source.fileName(), definition, &error), qPrintable(error));
    QVERIFY2(m_repository->saveContestDefinition(definition, yaml, &error), qPrintable(error));
    QSettings().setValue(QStringLiteral("station/callsign"), station);
    QSettings().setValue(QStringLiteral("cw/functionKeys/F2/text"),
                         QStringLiteral("{SENT} {SERIAL} {NR} {STATE}"));
    if (withCty) {
        const QString path = m_dataDir.filePath(QStringLiteral("gtty-cty.dat"));
        QFile cty(path);
        QVERIFY(cty.open(QIODevice::WriteOnly));
        cty.write("Poland: 15: 28: EU: 52: -18: -1: SP:\n SP;\n"
                  "United States: 5: 8: NA: 40: 75: 5: K:\n K,W;\n");
        cty.close();
        QSettings().setValue(QStringLiteral("supportData/ctyDat"), path);
    }
    m_window.reset();
    m_window = std::make_unique<MainWindow>(*m_repository);
    m_window->show();
    auto *selector = m_window->findChild<QComboBox *>(QStringLiteral("contestSelector"));
    const int contest = selector->findText(QStringLiteral("ARRL RTTY Roundup"));
    QVERIFY(contest >= 0);
    selector->setCurrentIndex(contest);
    QCoreApplication::processEvents();
    QVERIFY(sentEdit(QStringLiteral("state")));
    sentEdit(QStringLiteral("state"))->setText(QStringLiteral("CA"));
    FakeGtty server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    runWhenModalAppears([&](QDialog *dialog) {
        dialog->findChild<QCheckBox *>(QStringLiteral("gttyEnabled"))->setChecked(true);
        dialog->findChild<QSpinBox *>(QStringLiteral("gttyPort"))->setValue(server.serverPort());
        auto *mode = dialog->findChild<QComboBox *>(QStringLiteral("gttyCatMode"));
        mode->setCurrentIndex(mode->findData(QStringLiteral("RTTY")));
        dialog->accept();
    });
    m_window->findChild<QAction *>(QStringLiteral("configureGttyAction"))->trigger();
    QTRY_COMPARE(m_window->findChild<QLabel *>(QStringLiteral("gttyStatus"))->text(),
                 QStringLiteral("GTTY: RX"));
    connectMockGttyRadio();
    m_window->findChild<QPushButton *>(QStringLiteral("functionKey2"))->click();
    if (!withCty) {
        QVERIFY(message().contains(QStringLiteral("CTY")));
        QVERIFY(!server.requests.contains(QStringLiteral("gtty.transmit_text")));
        return;
    }
    QTRY_VERIFY(server.requests.contains(QStringLiteral("gtty.transmit_text")));
    QCOMPARE(server.arguments.at(server.requests.indexOf(QStringLiteral("gtty.transmit_text"))), expected);
}

void MainWindowUiTest::functionKeyMessagesAreManuallyConfigurable()
{
    auto *configure = m_window->findChild<QAction *>(
        QStringLiteral("configureFunctionKeysAction"));
    QVERIFY(configure != nullptr);

    bool dialogSeen = false;
    runWhenModalAppears([&dialogSeen](QDialog *dialog) {
        dialogSeen = true;
        auto *label = dialog->findChild<QLineEdit *>(
            QStringLiteral("functionKeyLabel2"));
        auto *text = dialog->findChild<QPlainTextEdit *>(
            QStringLiteral("functionKeyMessage2"));
        QVERIFY(label != nullptr);
        QVERIFY(text != nullptr);
        label->setText(QStringLiteral("Exchange"));
        text->setPlainText(QStringLiteral("{CALL} {MYCALL}\n{SERIAL}"));
        dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
    });
    configure->trigger();
    QVERIFY(dialogSeen);

    QSettings settings;
    QCOMPARE(settings.value(QStringLiteral("cw/functionKeys/F2/label")).toString(),
             QStringLiteral("Exchange"));
    QCOMPARE(settings.value(QStringLiteral("cw/functionKeys/F2/text")).toString(),
             QStringLiteral("{CALL} {MYCALL}\n{SERIAL}"));
    auto *button = m_window->findChild<QPushButton *>(QStringLiteral("functionKey2"));
    QVERIFY(button != nullptr);
    QCOMPARE(button->text(), QStringLiteral("F2  Exchange"));
    QVERIFY(button->toolTip().contains(QStringLiteral("{CALL} {MYCALL}")));
}

void MainWindowUiTest::esmSendsCallAndLogsOnExchangeEnter()
{
    QSettings settings;
    settings.setValue(QStringLiteral("cw/type"), static_cast<int>(CwKeyerType::Mock));
    settings.setValue(QStringLiteral("cw/radioIndex"), 0);
    m_window->findChild<QAction *>(QStringLiteral("reconnectCwKeyerAction"))->trigger();
    auto *cwStatus = m_window->findChild<QLabel *>(QStringLiteral("cwKeyerStatus"));
    QTRY_VERIFY(cwStatus->text().contains(QStringLiteral("CW: Ready")));

    auto *esm = m_window->findChild<QAction *>(QStringLiteral("esmAction"));
    QVERIFY(esm != nullptr);
    esm->setChecked(true);

    QLineEdit *callsign = callEdit();
    callsign->setText(QStringLiteral("W1AW"));
    QTest::keyClick(callsign, Qt::Key_Return);
    auto *serial = exchangeEdit(QStringLiteral("serial"));
    QVERIFY(serial != nullptr);
    QTRY_VERIFY(serial->hasFocus());
    QTRY_VERIFY(cwStatus->text().contains(QStringLiteral("Sending CW.")));

    serial->setText(QStringLiteral("27"));
    QTest::keyClick(serial, Qt::Key_Return);
    QTRY_COMPARE(table()->rowCount(), 1);
    QVERIFY(callsign->text().isEmpty());
    QTRY_VERIFY(cwStatus->text().contains(QStringLiteral("queue 1")));
}

void MainWindowUiTest::esmMessagesAreConfiguredPerContest()
{
    const qint64 contestId = m_window->findChild<QComboBox *>(
        QStringLiteral("contestSelector"))->currentData().toLongLong();
    auto *configure = m_window->findChild<QAction *>(
        QStringLiteral("configureEsmMessagesAction"));
    QVERIFY(configure != nullptr);

    QTimer::singleShot(0, [] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        QVERIFY(dialog != nullptr);
        dialog->findChild<QPlainTextEdit *>(QStringLiteral("esmCallMessages"))
            ->setPlainText(QStringLiteral("CALL {CALL}\nNR {NR}"));
        dialog->findChild<QPlainTextEdit *>(QStringLiteral("esmLoggedMessages"))
            ->setPlainText(QStringLiteral("TU {MYCALL}"));
        dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
    });
    configure->trigger();

    const QString prefix = QStringLiteral("cw/esm/%1/").arg(contestId);
    QSettings settings;
    QCOMPARE(settings.value(prefix + QStringLiteral("call")).toString(),
             QStringLiteral("CALL {CALL}\nNR {NR}"));
    QCOMPARE(settings.value(prefix + QStringLiteral("logged")).toString(),
             QStringLiteral("TU {MYCALL}"));

    settings.setValue(QStringLiteral("cw/type"), static_cast<int>(CwKeyerType::Mock));
    settings.setValue(QStringLiteral("cw/radioIndex"), 0);
    m_window->findChild<QAction *>(QStringLiteral("reconnectCwKeyerAction"))->trigger();
    auto *cwStatus = m_window->findChild<QLabel *>(QStringLiteral("cwKeyerStatus"));
    QTRY_VERIFY(cwStatus->text().contains(QStringLiteral("CW: Ready")));
    m_window->findChild<QAction *>(QStringLiteral("esmAction"))->setChecked(true);
    callEdit()->setText(QStringLiteral("W1AW"));
    QTest::keyClick(callEdit(), Qt::Key_Return);
    QTRY_VERIFY(cwStatus->text().contains(QStringLiteral("queue 1")));
}

void MainWindowUiTest::autoCqRequiresRunAndStopsWhenEnteringCallsign()
{
    QSettings settings;
    settings.setValue(QStringLiteral("cw/type"), static_cast<int>(CwKeyerType::Mock));
    settings.setValue(QStringLiteral("cw/radioIndex"), 0);
    m_window->findChild<QAction *>(QStringLiteral("reconnectCwKeyerAction"))->trigger();
    auto *cwStatus = m_window->findChild<QLabel *>(QStringLiteral("cwKeyerStatus"));
    QTRY_VERIFY(cwStatus->text().contains(QStringLiteral("CW: Ready")));

    auto *mode = m_window->findChild<QComboBox *>(QStringLiteral("runModeSelector"));
    auto *autoCq = m_window->findChild<QAction *>(QStringLiteral("autoCqAction"));
    QVERIFY(mode != nullptr);
    QVERIFY(autoCq != nullptr);
    mode->setCurrentIndex(mode->findData(1));
    autoCq->setChecked(true);
    QVERIFY(!autoCq->isChecked());
    mode->setCurrentIndex(mode->findData(0));
    autoCq->setChecked(true);
    QVERIFY(autoCq->isChecked());
    QTRY_VERIFY(cwStatus->text().contains(QStringLiteral("Sending CW.")));

    callEdit()->setText(QStringLiteral("K1ABC"));
    QVERIFY(!autoCq->isChecked());
}

void MainWindowUiTest::frequencyEnteredInCallsignFieldTunesRadioInKilohertz()
{
    QSettings settings;
    settings.setValue(QStringLiteral("radio/A/backend"),
                      static_cast<int>(RadioBackendType::Mock));
    m_window->findChild<QAction *>(QStringLiteral("reconnectRadioAAction"))->trigger();

    auto *radioStatus = m_window->findChild<QLabel *>(QStringLiteral("radioStatus"));
    auto *header = m_window->findChild<QLabel *>(QStringLiteral("entryHeader"));
    auto *band = m_window->findChild<QComboBox *>(QStringLiteral("bandSelectorA"));
    QVERIFY(radioStatus != nullptr);
    QVERIFY(header != nullptr);
    QVERIFY(band != nullptr);
    QTRY_VERIFY(radioStatus->text().contains(QStringLiteral("Radio A: "))
                && radioStatus->text().contains(QStringLiteral(" MHz ")));

    callEdit()->setText(QStringLiteral("14200"));
    QTest::keyClick(callEdit(), Qt::Key_Return);
    QTRY_VERIFY(header->text().contains(QStringLiteral("14200.00 kHz")));
    QCOMPARE(band->currentText(), QStringLiteral("20m"));
    QVERIFY(callEdit()->text().isEmpty());
    QCOMPARE(table()->rowCount(), 0);

    callEdit()->setText(QStringLiteral("3720"));
    QTest::keyClick(callEdit(), Qt::Key_Return);
    QTRY_VERIFY(header->text().contains(QStringLiteral("3720.00 kHz")));
    QCOMPARE(band->currentText(), QStringLiteral("80m"));
    QVERIFY(callEdit()->text().isEmpty());
    QCOMPARE(table()->rowCount(), 0);
}

void MainWindowUiTest::frequencyChangeWithinBandSwitchesRunToSearchAndPounce()
{
    auto *mode = m_window->findChild<QComboBox *>(QStringLiteral("runModeSelector"));
    QVERIFY(mode != nullptr);

    RadioSnapshot snapshot;
    snapshot.state = ConnectionState::Connected;
    snapshot.frequencyHz = 7'030'000;
    snapshot.vfos = {{QStringLiteral("VFOA"), 0, 7'030'000, QStringLiteral("CW"),
                      ConnectionState::Connected}};
    QVERIFY(QMetaObject::invokeMethod(
        m_window.get(), "updateRadioSnapshotForRadio", Qt::DirectConnection,
        Q_ARG(int, 0), Q_ARG(logger::RadioSnapshot, snapshot)));

    mode->setCurrentIndex(mode->findData(0));
    snapshot.frequencyHz = 7'040'000;
    snapshot.vfos[0].frequencyHz = 7'040'000;
    QVERIFY(QMetaObject::invokeMethod(
        m_window.get(), "updateRadioSnapshotForRadio", Qt::DirectConnection,
        Q_ARG(int, 0), Q_ARG(logger::RadioSnapshot, snapshot)));

    QCOMPARE(mode->currentData().toInt(), 1);
    QCOMPARE(QSettings().value(QStringLiteral("operating/runMode")).toInt(), 1);
}

void MainWindowUiTest::runFrequencyThreshold_data()
{
    QTest::addColumn<int>("radio");
    QTest::addColumn<bool>("withVfos");
    QTest::addColumn<int>("direction");
    for (int radio = 0; radio < 2; ++radio) {
        for (bool withVfos : {false, true}) {
            for (int direction : {-1, 1}) {
                const QByteArray name = QStringLiteral("radio%1-vfos%2-direction%3")
                    .arg(radio).arg(withVfos).arg(direction).toLatin1();
                QTest::newRow(name.constData()) << radio << withVfos << direction;
            }
        }
    }
}

void MainWindowUiTest::runFrequencyThreshold()
{
    QFETCH(int, radio);
    QFETCH(bool, withVfos);
    QFETCH(int, direction);
    auto *mode = m_window->findChild<QComboBox *>(QStringLiteral("runModeSelector"));
    RadioSnapshot snapshot;
    snapshot.state = ConnectionState::Connected;
    snapshot.frequencyHz = 7'030'000;
    snapshot.mode = QStringLiteral("CW");
    snapshot.focusVfo = 1;
    if (withVfos) {
        snapshot.vfos = {
            {QStringLiteral("A"), 0, 7'020'000, QStringLiteral("CW"), ConnectionState::Connected},
            {QStringLiteral("B"), 1, snapshot.frequencyHz, QStringLiteral("CW"), ConnectionState::Connected}
        };
    }
    const auto publish = [&] {
        return QMetaObject::invokeMethod(
            m_window.get(), "updateRadioSnapshotForRadio", Qt::DirectConnection,
            Q_ARG(int, radio), Q_ARG(logger::RadioSnapshot, snapshot));
    };
    QVERIFY(publish());
    m_window->findChild<QAction *>(QStringLiteral("runModeAction"))->trigger();
    // Small CAT poll-to-poll steps must accumulate relative to the RUN frequency.
    for (int offset : {100, 1000, 2000, 3000, 3001}) {
        snapshot.frequencyHz = 7'030'000 + direction * offset;
        if (withVfos) {
            snapshot.vfos[1].frequencyHz = snapshot.frequencyHz;
        }
        QVERIFY(publish());
        QCOMPARE(mode->currentData().toInt(), offset > 3000 ? 1 : 0);
    }
    QVERIFY(m_window->findChild<QAction *>(QStringLiteral("searchAndPounceAction"))->isChecked());
    QCOMPARE(QSettings().value(QStringLiteral("operating/runMode")).toInt(), 1);
}

void MainWindowUiTest::runFrequencyReferenceResetsOnRunAndCatReconnect()
{
    auto *mode = m_window->findChild<QComboBox *>(QStringLiteral("runModeSelector"));
    auto *run = m_window->findChild<QAction *>(QStringLiteral("runModeAction"));
    RadioSnapshot snapshot;
    snapshot.state = ConnectionState::Connected;
    snapshot.mode = QStringLiteral("CW");
    snapshot.frequencyHz = 7'030'000;
    const auto publish = [&] {
        return QMetaObject::invokeMethod(
            m_window.get(), "updateRadioSnapshotForRadio", Qt::DirectConnection,
            Q_ARG(int, 0), Q_ARG(logger::RadioSnapshot, snapshot));
    };
    QVERIFY(publish());
    run->trigger();
    snapshot.frequencyHz += 3001;
    QVERIFY(publish());
    QCOMPARE(mode->currentData().toInt(), 1);
    run->trigger();
    snapshot.frequencyHz += 100;
    QVERIFY(publish());
    QCOMPARE(mode->currentData().toInt(), 0);
    snapshot.state = ConnectionState::Disconnected;
    snapshot.frequencyHz = 7'100'000;
    QVERIFY(publish());
    QCOMPARE(mode->currentData().toInt(), 0);
    snapshot.state = ConnectionState::Connected;
    QVERIFY(publish());
    QCOMPARE(mode->currentData().toInt(), 0);
    snapshot.frequencyHz += 3000;
    QVERIFY(publish());
    QCOMPARE(mode->currentData().toInt(), 0);
    snapshot.frequencyHz += 1;
    QVERIFY(publish());
    QCOMPARE(mode->currentData().toInt(), 1);
}

void MainWindowUiTest::so2vCwTransmissionFollowsRxFocus()
{
    QSettings settings;
    settings.setValue(QStringLiteral("radio/A/backend"),
                      static_cast<int>(RadioBackendType::Mock));
    settings.setValue(QStringLiteral("radio/B/backend"),
                      static_cast<int>(RadioBackendType::Mock));
    settings.setValue(QStringLiteral("cw/type"), static_cast<int>(CwKeyerType::Mock));
    settings.setValue(QStringLiteral("cw/radioIndex"), 0);
    m_window->findChild<QAction *>(QStringLiteral("reconnectRadioAAction"))->trigger();
    m_window->findChild<QAction *>(QStringLiteral("reconnectRadioBAction"))->trigger();
    auto *radioStatus = m_window->findChild<QLabel *>(QStringLiteral("radioStatus"));
    QTRY_VERIFY(radioStatus->text().contains(QStringLiteral("Radio A: "))
                && radioStatus->text().contains(QStringLiteral(" MHz ")));
    QTRY_VERIFY(radioStatus->text().contains(QStringLiteral("Radio B: "))
                && radioStatus->text().contains(QStringLiteral(" MHz ")));

    auto *so2v = m_window->findChild<QCheckBox *>(QStringLiteral("so2vToggle"));
    auto *callsignB = m_window->findChild<QLineEdit *>(QStringLiteral("callsignInputB"));
    auto *focusVfoB = m_window->findChild<QPushButton *>(QStringLiteral("focusVfoB"));
    auto *activeRadio = m_window->findChild<QComboBox *>(QStringLiteral("activeRadioSelector"));
    auto *radioABandmap = m_window->findChild<QTableWidget *>(QStringLiteral("dxBandmapRadioA"));
    auto *radioABandmapDock = m_window->findChild<QDockWidget *>(
        QStringLiteral("radioABandmapDock"));
    auto *radioBBandmapDock = m_window->findChild<QDockWidget *>(
        QStringLiteral("dxBandmapDock"));
    QVERIFY(so2v != nullptr);
    QVERIFY(callsignB != nullptr);
    QVERIFY(focusVfoB != nullptr);
    QVERIFY(activeRadio != nullptr);
    QVERIFY(radioABandmap != nullptr);
    QVERIFY(radioABandmapDock != nullptr);
    QVERIFY(radioBBandmapDock != nullptr);
    QCOMPARE(m_window->dockWidgetArea(radioABandmapDock), Qt::LeftDockWidgetArea);
    QCOMPARE(m_window->dockWidgetArea(radioBBandmapDock), Qt::RightDockWidgetArea);
    QVERIFY(!radioABandmapDock->isVisible());
    so2v->setChecked(true);
    QTRY_VERIFY(radioABandmapDock->isVisible());
    QVERIFY(radioBBandmapDock->windowTitle().contains(QStringLiteral("Radio B")));

    RadioSnapshot savedContextSnapshot;
    savedContextSnapshot.state = ConnectionState::Connected;
    savedContextSnapshot.frequencyHz = 14'025'000;
    savedContextSnapshot.mode = QStringLiteral("CW");
    savedContextSnapshot.focusVfo = 0;
    savedContextSnapshot.dualVfoSupported = true;
    savedContextSnapshot.vfos = {
        {QStringLiteral("A"), 0, 14'025'000, QStringLiteral("CW"),
         ConnectionState::Connected},
        {QStringLiteral("B"), 1, 7'123'000, QStringLiteral("CW"),
         ConnectionState::Connected}
    };
    QVERIFY(QMetaObject::invokeMethod(
        m_window.get(), "updateRadioSnapshotForRadio", Qt::DirectConnection,
        Q_ARG(int, 0), Q_ARG(logger::RadioSnapshot, savedContextSnapshot)));

    const auto headers = m_window->findChildren<QLabel *>(QStringLiteral("entryHeader"));
    QCOMPARE(headers.size(), 2);
    QTest::mouseClick(focusVfoB, Qt::LeftButton);
    QTRY_VERIFY(headers.at(1)->text().contains(QStringLiteral("◀ TX")));
    QCOMPARE(activeRadio->currentData().toInt(), 0);
    const auto &panels = m_window->appearancePanels();
    const auto entryB = std::find_if(panels.cbegin(), panels.cend(), [](const AppearancePanel &panel) {
        return panel.id == QLatin1String("entryB");
    });
    QVERIFY(entryB != panels.cend());
    QVERIFY(entryB->widget->isAncestorOf(headers.at(1)));
    QVERIFY(entryB->widget->property("active").toBool());
    QTRY_VERIFY(radioStatus->text().contains(QStringLiteral("B 7.123")));
    QVERIFY(radioStatus->text().contains(QStringLiteral("active: A")));
    QTest::mouseClick(callsignB, Qt::LeftButton);

    m_window->findChild<QAction *>(QStringLiteral("reconnectCwKeyerAction"))->trigger();
    auto *cwStatus = m_window->findChild<QLabel *>(QStringLiteral("cwKeyerStatus"));
    QTRY_VERIFY(cwStatus->text().contains(QStringLiteral("CW: Ready")));
    QTRY_VERIFY(headers.at(1)->text().contains(QStringLiteral("◀ TX")));

    QTest::mouseClick(callEdit(), Qt::LeftButton);
    QTest::keyClick(m_window.get(), Qt::Key_F1);
    QTRY_VERIFY(cwStatus->text().contains(QStringLiteral("TX VFO B")));
}

void MainWindowUiTest::cwSpeedShortcutsUpdateTopStatus()
{
    auto *top = m_window->findChild<QLabel *>(QStringLiteral("topStatus"));
    QVERIFY(top != nullptr);
    QVERIFY(top->text().contains(QStringLiteral("25 WPM")));
    callEdit()->setFocus();
    QTest::keyClick(callEdit(), Qt::Key_PageUp);
    QCOMPARE(QSettings().value(QStringLiteral("cw/wpm")).toInt(), 26);
    QVERIFY(top->text().contains(QStringLiteral("26 WPM")));
    QTest::keyClick(callEdit(), Qt::Key_PageDown);
    QCOMPARE(QSettings().value(QStringLiteral("cw/wpm")).toInt(), 25);
    QVERIFY(top->text().contains(QStringLiteral("25 WPM")));

    QVERIFY(QMetaObject::invokeMethod(m_window.get(), "setCwWpm", Q_ARG(int, 80)));
    QTest::keyClick(callEdit(), Qt::Key_PageUp);
    QCOMPARE(QSettings().value(QStringLiteral("cw/wpm")).toInt(), 80);
    QVERIFY(QMetaObject::invokeMethod(m_window.get(), "setCwWpm", Q_ARG(int, 5)));
    QTest::keyClick(callEdit(), Qt::Key_PageDown);
    QCOMPARE(QSettings().value(QStringLiteral("cw/wpm")).toInt(), 5);

    auto *mode = m_window->findChild<QComboBox *>(QStringLiteral("modeSelectorA"));
    mode->addItem(QStringLiteral("SSB"));
    mode->setCurrentText(QStringLiteral("SSB"));
    QTRY_VERIFY(!top->text().contains(QStringLiteral("WPM")));
}

void MainWindowUiTest::liveCwInputSendsImmediatelyAndEscapeStopsThenHides()
{
    QVERIFY(m_window->findChild<QDockWidget *>(QStringLiteral("cwKeyerDock")) == nullptr);
    QVERIFY(m_window->findChild<QComboBox *>(QStringLiteral("cwRadioSelector")) == nullptr);
    QSettings().setValue(QStringLiteral("cw/type"), static_cast<int>(CwKeyerType::Mock));
    m_window->findChild<QAction *>(QStringLiteral("reconnectCwKeyerAction"))->trigger();
    auto *status = m_window->findChild<QLabel *>(QStringLiteral("cwKeyerStatus"));
    QTRY_VERIFY(status->text().contains(QStringLiteral("CW: Ready")));

    QTest::keyClick(callEdit(), Qt::Key_K, Qt::ControlModifier);
    auto *inputWindow = m_window->findChild<QWidget *>(QStringLiteral("cwInputWindow"));
    auto *input = m_window->findChild<QLineEdit *>(QStringLiteral("cwMessageInput"));
    QVERIFY(inputWindow != nullptr);
    QVERIFY(input != nullptr);
    QTRY_VERIFY(inputWindow->isVisible());
    QTRY_VERIFY(input->hasFocus());
    QTest::keyClicks(input, "CQ TEST");
    QTRY_VERIFY(status->text().contains(QStringLiteral("TX VFO A")));
    QCOMPARE(input->text(), QStringLiteral("CQ TEST"));
    QTest::keyClick(input, Qt::Key_PageUp);
    QCOMPARE(QSettings().value(QStringLiteral("cw/wpm")).toInt(), 26);
    QTest::keyClick(input, Qt::Key_Escape);
    QTRY_VERIFY(status->text().contains(QStringLiteral("aborted")));
    QVERIFY(inputWindow->isVisible());
    QVERIFY(input->text().isEmpty());
    QTest::keyClick(input, Qt::Key_Escape);
    QTRY_VERIFY(!inputWindow->isVisible());
    QVERIFY(!status->text().contains(QStringLiteral("TX VFO")));

    QTest::keyClick(callEdit(), Qt::Key_K, Qt::ControlModifier);
    QTRY_VERIFY(inputWindow->isVisible());
    QTest::keyClick(input, Qt::Key_T);
    QTest::keyClick(input, Qt::Key_Escape);
    QTRY_VERIFY(status->text().contains(QStringLiteral("aborted")));
    QVERIFY(inputWindow->isVisible());
}

void MainWindowUiTest::liveCwInputFollowsActiveRadioAndVfo()
{
    auto *activeRadio = m_window->findChild<QComboBox *>(QStringLiteral("activeRadioSelector"));
    activeRadio->setCurrentIndex(activeRadio->findData(1));
    QSettings().setValue(QStringLiteral("cw/type"), static_cast<int>(CwKeyerType::Mock));
    m_window->findChild<QAction *>(QStringLiteral("reconnectCwKeyerAction"))->trigger();
    auto *status = m_window->findChild<QLabel *>(QStringLiteral("cwKeyerStatus"));
    QTRY_VERIFY(status->text().contains(QStringLiteral("CW: Ready")));
    RadioSnapshot snapshot;
    snapshot.state = ConnectionState::Connected;
    snapshot.mode = QStringLiteral("CW");
    snapshot.frequencyHz = 7'025'000;
    snapshot.focusVfo = 1;
    snapshot.dualVfoSupported = true;
    snapshot.vfos = {
        {QStringLiteral("A"), 0, 7'025'000, QStringLiteral("CW"), ConnectionState::Connected},
        {QStringLiteral("B"), 1, 7'030'000, QStringLiteral("CW"), ConnectionState::Connected}
    };
    QVERIFY(QMetaObject::invokeMethod(
        m_window.get(), "updateRadioSnapshotForRadio", Qt::DirectConnection,
        Q_ARG(int, 1), Q_ARG(logger::RadioSnapshot, snapshot)));
    m_window->findChild<QAction *>(QStringLiteral("cwInputAction"))->trigger();
    auto *input = m_window->findChild<QLineEdit *>(QStringLiteral("cwMessageInput"));
    QTest::keyClicks(input, "TEST");
    QTRY_VERIFY(status->text().contains(QStringLiteral("TX VFO B")));
    m_window->findChild<QAction *>(QStringLiteral("abortCwAction"))->trigger();
    QTRY_VERIFY(status->text().contains(QStringLiteral("aborted")));

    activeRadio->setCurrentIndex(activeRadio->findData(0));
    QTest::keyClicks(input, "CQ");
    QTRY_VERIFY(status->text().contains(QStringLiteral("TX VFO A")));
}

void MainWindowUiTest::bandmapSortAndKeyboardNavigation()
{
    QVERIFY(m_window->findChild<QAction *>(
                QStringLiteral("nextNewMultiplierSpotAction")) != nullptr);
    const QDateTime now = QDateTime::currentDateTimeUtc();
    const auto addSpot = [this, &now](const QString &callsign, qint64 frequency,
                                      int ageSeconds) {
        Spot spot;
        spot.callsign = callsign;
        spot.frequencyHz = frequency;
        spot.band = QStringLiteral("40m");
        spot.mode = QStringLiteral("CW");
        spot.spotter = QStringLiteral("K1ABC");
        spot.comment = QStringLiteral("CQ TEST");
        spot.timestampUtc = now.addSecs(-ageSeconds);
        spot.source = QStringLiteral("test");
        return QMetaObject::invokeMethod(
            m_window.get(), "receiveSpot", Qt::DirectConnection,
            Q_ARG(logger::Spot, spot));
    };
    QVERIFY(addSpot(QStringLiteral("K1NEW"), 7'040'000, 10));
    QVERIFY(addSpot(QStringLiteral("K1OLD"), 7'020'000, 60));
    QVERIFY(addSpot(QStringLiteral("K1MID"), 7'030'000, 30));

    auto *bandmap = m_window->findChild<QTableWidget *>(QStringLiteral("dxBandmap"));
    auto *bandFilter = m_window->findChild<QComboBox *>(
        QStringLiteral("bandmapBandFilter"));
    auto *sortSelector = m_window->findChild<QComboBox *>(
        QStringLiteral("bandmapSortSelector"));
    auto *previousAction = m_window->findChild<QAction *>(
        QStringLiteral("previousBandmapSpotAction"));
    auto *nextAction = m_window->findChild<QAction *>(
        QStringLiteral("nextBandmapSpotAction"));
    QVERIFY(bandmap != nullptr);
    QVERIFY(bandFilter != nullptr);
    QVERIFY(sortSelector != nullptr);
    QVERIFY(previousAction != nullptr);
    QVERIFY(nextAction != nullptr);
    bandFilter->setCurrentIndex(bandFilter->findData(QString()));
    QCOMPARE(bandmap->rowCount(), 3);
    QCOMPARE(bandmap->item(0, 1)->text(), QStringLiteral("K1OLD"));
    QCOMPARE(bandmap->item(1, 1)->text(), QStringLiteral("K1MID"));
    QCOMPARE(bandmap->item(2, 1)->text(), QStringLiteral("K1NEW"));

    sortSelector->setCurrentIndex(sortSelector->findData(QStringLiteral("time")));
    QCOMPARE(bandmap->item(0, 1)->text(), QStringLiteral("K1NEW"));
    QCOMPARE(bandmap->item(1, 1)->text(), QStringLiteral("K1MID"));
    QCOMPARE(bandmap->item(2, 1)->text(), QStringLiteral("K1OLD"));

    callEdit()->setFocus();
    QTest::keyClick(callEdit(), Qt::Key_Down, Qt::ControlModifier);
    QCOMPARE(bandmap->item(bandmap->currentRow(), 1)->text(), QStringLiteral("K1NEW"));
    QTest::keyClick(callEdit(), Qt::Key_Down, Qt::ControlModifier);
    QCOMPARE(bandmap->item(bandmap->currentRow(), 1)->text(), QStringLiteral("K1MID"));
    QTest::keyClick(callEdit(), Qt::Key_Up, Qt::ControlModifier);
    QCOMPARE(bandmap->item(bandmap->currentRow(), 1)->text(), QStringLiteral("K1NEW"));
    QTest::keyClick(callEdit(), Qt::Key_Up, Qt::ControlModifier);
    QCOMPARE(bandmap->item(bandmap->currentRow(), 1)->text(), QStringLiteral("K1OLD"));

    auto *nextMultiplierAction = m_window->findChild<QAction *>(
        QStringLiteral("nextNewMultiplierSpotAction"));
    QVERIFY(nextMultiplierAction != nullptr);
    QCOMPARE(nextMultiplierAction->shortcut(),
             QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_Down));
    enterQso(QStringLiteral("K1OLD"), QString(), QStringLiteral("1"));
    QVERIFY(addSpot(QStringLiteral("W1NEW"), 7'050'000, 5));
    QTRY_COMPARE(bandmap->rowCount(), 3);
    bandmap->setCurrentCell(bandmap->rowCount() - 1, 0);
    nextMultiplierAction->trigger();
    QCOMPARE(bandmap->item(bandmap->currentRow(), 1)->text(),
             QStringLiteral("W1NEW"));
    QCOMPARE(callEdit()->text(), QStringLiteral("W1NEW"));

    enterQso(QStringLiteral("W1NEW"), QString(), QStringLiteral("2"));
    nextMultiplierAction->trigger();
    QVERIFY(m_window->statusBar()->currentMessage().contains(
        QStringLiteral("No unworked new-multiplier spot")));
}

void MainWindowUiTest::bandmapSelectionDoesNotFollowRadioFrequency()
{
    const auto addSpot = [this](const QString &callsign, qint64 frequency) {
        Spot spot;
        spot.callsign = callsign;
        spot.frequencyHz = frequency;
        spot.band = QStringLiteral("40m");
        spot.mode = QStringLiteral("CW");
        spot.spotter = QStringLiteral("K1ABC");
        spot.comment = QStringLiteral("CQ TEST");
        spot.source = QStringLiteral("test");
        spot.timestampUtc = QDateTime::currentDateTimeUtc();
        return QMetaObject::invokeMethod(
            m_window.get(), "receiveSpot", Qt::DirectConnection,
            Q_ARG(logger::Spot, spot));
    };
    QVERIFY(addSpot(QStringLiteral("K1ONE"), 7'020'000));
    QVERIFY(addSpot(QStringLiteral("K1CLOSE"), 7'020'600));
    QVERIFY(addSpot(QStringLiteral("K1TWO"), 7'030'000));
    auto *bandmap = m_window->findChild<QTableWidget *>(QStringLiteral("dxBandmap"));
    QVERIFY(bandmap != nullptr);
    auto *bandFilter = m_window->findChild<QComboBox *>(QStringLiteral("bandmapBandFilter"));
    QVERIFY(bandFilter != nullptr);
    bandFilter->setCurrentIndex(bandFilter->findData(QString()));
    QTRY_COMPARE(bandmap->rowCount(), 3);
    RadioSnapshot snapshot;
    snapshot.state = ConnectionState::Connected;
    const auto tune = [&](qint64 frequency) {
        snapshot.frequencyHz = frequency;
        return QMetaObject::invokeMethod(
            m_window.get(), "updateRadioSnapshotForRadio", Qt::DirectConnection,
            Q_ARG(int, 0), Q_ARG(logger::RadioSnapshot, snapshot));
    };
    QVERIFY(tune(7'019'000));
    QCOMPARE(bandmap->currentRow(), -1);
    QVERIFY(tune(7'020'500));
    QCOMPARE(bandmap->currentRow(), -1);
    QTest::mouseClick(bandmap->viewport(), Qt::LeftButton, Qt::NoModifier,
                      bandmap->visualItemRect(bandmap->item(1, 0)).center());
    QVERIFY(tune(7'029'000));
    QVERIFY(bandmap->currentRow() >= 0);
    QCOMPARE(bandmap->item(bandmap->currentRow(), 1)->text(), QStringLiteral("K1CLOSE"));
    QVERIFY(tune(7'028'999));
    QCOMPARE(bandmap->item(bandmap->currentRow(), 1)->text(), QStringLiteral("K1CLOSE"));

    snapshot.dualVfoSupported = true;
    snapshot.vfos = {
        {QStringLiteral("A"), 0, 7'020'000, QStringLiteral("CW"), ConnectionState::Connected},
        {QStringLiteral("B"), 1, 7'030'000, QStringLiteral("CW"), ConnectionState::Connected}
    };
    QVERIFY(QMetaObject::invokeMethod(
        m_window.get(), "updateRadioSnapshotForRadio", Qt::DirectConnection,
        Q_ARG(int, 0), Q_ARG(logger::RadioSnapshot, snapshot)));
    auto *so2v = m_window->findChild<QCheckBox *>(QStringLiteral("so2vToggle"));
    auto *radioABandmap = m_window->findChild<QTableWidget *>(QStringLiteral("dxBandmapRadioA"));
    QVERIFY(so2v != nullptr);
    QVERIFY(radioABandmap != nullptr);
    so2v->setChecked(true);
    QVERIFY(so2v->isChecked());
    QCOMPARE(radioABandmap->currentRow(), -1);
    QVERIFY(bandmap->currentRow() >= 0);
    QCOMPARE(bandmap->item(bandmap->currentRow(), 1)->text(), QStringLiteral("K1CLOSE"));
    QTest::mouseClick(radioABandmap->viewport(), Qt::LeftButton, Qt::NoModifier,
                      radioABandmap->visualItemRect(radioABandmap->item(0, 0)).center());
    QCOMPARE(radioABandmap->item(radioABandmap->currentRow(), 1)->text(),
             QStringLiteral("K1ONE"));

    RadioSnapshot radioB;
    radioB.state = ConnectionState::Connected;
    radioB.focusVfo = 1;
    radioB.frequencyHz = 7'030'000;
    QVERIFY(QMetaObject::invokeMethod(
        m_window.get(), "updateRadioSnapshotForRadio", Qt::DirectConnection,
        Q_ARG(int, 1), Q_ARG(logger::RadioSnapshot, radioB)));
    auto *so2r = m_window->findChild<QCheckBox *>(QStringLiteral("so2rToggle"));
    QVERIFY(so2r != nullptr);
    so2r->setChecked(true);
    QVERIFY(so2r->isChecked());
    QVERIFY(radioABandmap->currentRow() >= 0);
    QVERIFY(bandmap->currentRow() >= 0);
    QCOMPARE(radioABandmap->item(radioABandmap->currentRow(), 1)->text(),
             QStringLiteral("K1ONE"));
    QCOMPARE(bandmap->item(bandmap->currentRow(), 1)->text(), QStringLiteral("K1CLOSE"));
}

void MainWindowUiTest::bandmapKeepsSelectionUntilUserOrSpotChange()
{
    const QDateTime now = QDateTime::currentDateTimeUtc();
    const auto addSpot = [this, &now](const QString &callsign, qint64 frequency,
                                      const QString &mode, int ageSeconds) {
        Spot spot;
        spot.callsign = callsign;
        spot.frequencyHz = frequency;
        spot.band = QStringLiteral("40m");
        spot.mode = mode;
        spot.spotter = QStringLiteral("K1ABC");
        spot.comment = QStringLiteral("CQ TEST");
        spot.source = QStringLiteral("test");
        spot.timestampUtc = now.addSecs(-ageSeconds);
        return QMetaObject::invokeMethod(
            m_window.get(), "receiveSpot", Qt::DirectConnection,
            Q_ARG(logger::Spot, spot));
    };
    QVERIFY(addSpot(QStringLiteral("K1ONE"), 7'020'000, QStringLiteral("CW"), 30));
    QVERIFY(addSpot(QStringLiteral("K1CLOSE"), 7'020'600, QStringLiteral("CW"), 20));
    QVERIFY(addSpot(QStringLiteral("K1TWO"), 7'030'000, QStringLiteral("CW"), 10));
    QVERIFY(addSpot(QStringLiteral("K1SSBLOW"), 7'010'000, QStringLiteral("SSB"), 5));
    QVERIFY(addSpot(QStringLiteral("K1SSBHIGH"), 7'035'000, QStringLiteral("SSB"), 50));

    auto *bandmap = m_window->findChild<QTableWidget *>(QStringLiteral("dxBandmap"));
    auto *bandFilter = m_window->findChild<QComboBox *>(
        QStringLiteral("bandmapBandFilter"));
    auto *modeFilter = m_window->findChild<QComboBox *>(
        QStringLiteral("bandmapModeFilter"));
    auto *sortSelector = m_window->findChild<QComboBox *>(
        QStringLiteral("bandmapSortSelector"));
    auto *hideWorked = m_window->findChild<QCheckBox *>(
        QStringLiteral("hideWorkedSpots"));
    auto *nextAction = m_window->findChild<QAction *>(
        QStringLiteral("nextBandmapSpotAction"));
    QVERIFY(bandmap != nullptr);
    QVERIFY(bandFilter != nullptr);
    QVERIFY(modeFilter != nullptr);
    QVERIFY(sortSelector != nullptr);
    QVERIFY(hideWorked != nullptr);
    QVERIFY(nextAction != nullptr);
    bandFilter->setCurrentIndex(bandFilter->findData(QString()));
    modeFilter->setCurrentIndex(modeFilter->findData(QString()));
    sortSelector->setCurrentIndex(sortSelector->findData(QStringLiteral("time")));
    hideWorked->setChecked(false);
    QTRY_COMPARE(bandmap->rowCount(), 5);
    RadioSnapshot radioSnapshot;
    radioSnapshot.state = ConnectionState::Connected;
    radioSnapshot.frequencyHz = 7'020'000;
    QVERIFY(QMetaObject::invokeMethod(
        m_window.get(), "updateRadioSnapshotForRadio", Qt::DirectConnection,
        Q_ARG(int, 0), Q_ARG(logger::RadioSnapshot, radioSnapshot)));

    const auto rowForCall = [bandmap](const QString &callsign) {
        for (int row = 0; row < bandmap->rowCount(); ++row) {
            if (bandmap->item(row, 1)->text() == callsign) {
                return row;
            }
        }
        return -1;
    };
    const auto selectedCall = [bandmap] {
        return bandmap->currentRow() < 0
            ? QString() : bandmap->item(bandmap->currentRow(), 1)->text();
    };
    const auto chooseCall = [&bandmap, &rowForCall, &selectedCall](const QString &callsign) {
        const int row = rowForCall(callsign);
        QVERIFY(row >= 0);
        const QRect itemRect = bandmap->visualItemRect(bandmap->item(row, 0));
        QTest::mouseClick(bandmap->viewport(), Qt::LeftButton, Qt::NoModifier,
                          itemRect.center());
        QCOMPARE(selectedCall(), callsign);
    };

    chooseCall(QStringLiteral("K1TWO"));
    nextAction->trigger();
    QCOMPARE(selectedCall(), QStringLiteral("K1CLOSE"));
    QVERIFY(addSpot(QStringLiteral("K1CLOSE"), 7'060'000, QStringLiteral("CW"), 1));
    QTRY_COMPARE(bandmap->rowCount(), 5);
    QCOMPARE(selectedCall(), QStringLiteral("K1CLOSE"));

    enterQso(QStringLiteral("K1CLOSE"), QString(), QStringLiteral("1"));
    QCOMPARE(selectedCall(), QString());

    chooseCall(QStringLiteral("K1TWO"));
    modeFilter->setCurrentIndex(modeFilter->findData(QStringLiteral("SSB")));
    QCOMPARE(selectedCall(), QString());
    modeFilter->setCurrentIndex(modeFilter->findData(QStringLiteral("CW")));
    QCOMPARE(selectedCall(), QString());
}

void MainWindowUiTest::onlineScoreboardCanBeEnabledAndDisabled()
{
#ifndef Q_OS_LINUX
    QSKIP("The isolated secret-store fixture uses the Linux secret-tool backend.");
#else
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QByteArray oldPath = qgetenv("PATH");
    const QByteArray oldSecretPath = qgetenv("LNXLOG_TEST_SECRET");
    const bool hadSecretPath = qEnvironmentVariableIsSet("LNXLOG_TEST_SECRET");
    const auto restoreEnvironment = qScopeGuard([&] {
        qputenv("PATH", oldPath);
        if (hadSecretPath) {
            qputenv("LNXLOG_TEST_SECRET", oldSecretPath);
        } else {
            qunsetenv("LNXLOG_TEST_SECRET");
        }
    });
    QFile script(fixture.filePath(QStringLiteral("secret-tool")));
    QVERIFY(script.open(QIODevice::WriteOnly));
    const QByteArray contents = QByteArrayLiteral(
        "#!/bin/sh\n"
        "case \"$1\" in\n"
        "store) /bin/cat > \"$LNXLOG_TEST_SECRET\" ;;\n"
        "lookup) /bin/cat \"$LNXLOG_TEST_SECRET\"; printf '\\n' ;;\n"
        "clear) /bin/rm -f \"$LNXLOG_TEST_SECRET\" ;;\n"
        "esac\n");
    QCOMPARE(script.write(contents), contents.size());
    script.close();
    QVERIFY(script.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
    const QString secretPath = fixture.filePath(QStringLiteral("secret"));
    qputenv("LNXLOG_TEST_SECRET", secretPath.toUtf8());
    qputenv("PATH", fixture.path().toUtf8() + ':' + oldPath);

    auto *action = m_window->findChild<QAction *>(QStringLiteral("configureOnlineScoreboardAction"));
    auto *status = m_window->findChild<QLabel *>(QStringLiteral("onlineScoreboardStatus"));
    QVERIFY(action != nullptr);
    QVERIFY(status != nullptr);
    QVERIFY(status->text().contains(QStringLiteral("Disabled")));
    runWhenModalAppears([](QDialog *dialog) {
        QCOMPARE(dialog->objectName(), QStringLiteral("onlineScoreboardDialog"));
        auto *enabled = dialog->findChild<QCheckBox *>(QStringLiteral("onlineScoreboardEnabled"));
        auto *username = dialog->findChild<QLineEdit *>(QStringLiteral("onlineScoreboardUsername"));
        auto *password = dialog->findChild<QLineEdit *>(QStringLiteral("onlineScoreboardPassword"));
        QVERIFY(enabled != nullptr);
        QVERIFY(username != nullptr);
        QVERIFY(password != nullptr);
        QVERIFY(!enabled->isChecked());
        QCOMPARE(password->echoMode(), QLineEdit::Password);
        enabled->setChecked(true);
        username->setText(QStringLiteral("sp9test"));
        password->setText(QStringLiteral(" secret "));
        dialog->accept();
    });
    action->trigger();
    QVERIFY(QSettings().value(QStringLiteral("onlineScoreboard/enabled")).toBool());
    QCOMPARE(QSettings().value(QStringLiteral("onlineScoreboard/username")).toString(),
             QStringLiteral("SP9TEST"));
    QVERIFY(!QSettings().contains(QStringLiteral("onlineScoreboard/password")));
    QFile secretFile(secretPath);
    QVERIFY(secretFile.open(QIODevice::ReadOnly));
    QCOMPARE(secretFile.readAll(), QByteArray(" secret "));
    secretFile.close();
    auto *timer = m_window->findChild<QTimer *>(QStringLiteral("onlineScoreboardTimer"));
    QVERIFY(timer != nullptr);
    QVERIFY(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    QVERIFY(status->text().contains(QStringLiteral("not supported")));

    m_window.reset();
    ScoreboardTestNetwork network;
    m_window = std::make_unique<MainWindow>(*m_repository, nullptr, &network);
    m_window->show();
    action = m_window->findChild<QAction *>(QStringLiteral("configureOnlineScoreboardAction"));
    status = m_window->findChild<QLabel *>(QStringLiteral("onlineScoreboardStatus"));
    timer = m_window->findChild<QTimer *>(QStringLiteral("onlineScoreboardTimer"));
    QVERIFY(action != nullptr);
    QVERIFY(status != nullptr);
    QVERIFY(timer != nullptr);
    QVERIFY2(status->text().contains(QStringLiteral("Waiting")), qPrintable(status->text()));
    QVERIFY(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    QVERIFY(status->text().contains(QStringLiteral("not supported")));
    QCOMPARE(network.requests, 0);
    auto *selector = m_window->findChild<QComboBox *>(QStringLiteral("contestSelector"));
    QVERIFY(selector != nullptr);
    const int wpx = selector->findText(QStringLiteral("CQ WPX Contest"), Qt::MatchContains);
    QVERIFY(wpx >= 0);
    selector->setCurrentIndex(wpx);
    QString error;
    const qint64 contestId = selector->currentData().toLongLong();
    const auto contests = m_repository->contests(&error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    const auto contest = std::find_if(contests.cbegin(), contests.cend(),
                                      [contestId](const Contest &item) {
                                          return item.id == contestId;
                                      });
    QVERIFY(contest != contests.cend());
    Qso qso;
    qso.contestId = contestId;
    qso.callsign = QStringLiteral("W1AW");
    qso.stationCallsign = QStringLiteral("SP9TEST");
    qso.band = QStringLiteral("20m");
    qso.mode = selector->currentText().contains(QStringLiteral("CW"))
        ? QStringLiteral("CW") : QStringLiteral("SSB");
    qso.frequencyHz = 14'025'000;
    qso.timestampUtc = QDateTime::currentDateTimeUtc();
    qso.sentExchange = QStringLiteral("599 001");
    qso.receivedExchange = QStringLiteral("599 002");
    qso.points = 3;
    QVERIFY2(m_repository->saveQso(qso, &error), qPrintable(error));
    QVERIFY2(m_repository->setSynchronizationEnabled(contest->logUuid, true, &error),
             qPrintable(error));
    QVERIFY(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    QCOMPARE(network.requests, 0);
    QVERIFY(status->text().contains(QStringLiteral("synchronization")));
    QVERIFY2(m_repository->setSynchronizationEnabled(contest->logUuid, false, &error),
             qPrintable(error));
    QVERIFY(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    QCOMPARE(network.requests, 1);
    QCOMPARE(network.request.url(), QUrl(QStringLiteral("https://contestonlinescore.com/post/")));
    QCOMPARE(network.request.rawHeader("Authorization"),
             QByteArray("Basic ") + QByteArray("SP9TEST: secret ").toBase64());
    QVERIFY(network.body.contains("<contest>CQ-WPX-"));
    QVERIFY(network.body.contains("<score>3</score>"));
    network.reply->complete(R"({"status":404})");
    QCOMPARE(timer->interval(), 60000);
    QVERIFY(status->text().contains(QStringLiteral("rejected")));
    qso.points = 7;
    QVERIFY2(m_repository->updateQso(qso, &error), qPrintable(error));
    QVERIFY(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    QCOMPARE(network.requests, 2);
    QVERIFY(network.body.contains("<score>7</score>"));
    network.reply->complete(R"({"status":200})");
    QCOMPARE(timer->interval(), 300000);
    QVERIFY(status->text().contains(QStringLiteral("accepted")));
    QVERIFY(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    QCOMPARE(network.requests, 3);
    QVERIFY(m_window->findChild<OnlineScorePublisher *>()->isSending());
    runWhenModalAppears([](QDialog *dialog) {
        auto *enabled = dialog->findChild<QCheckBox *>(QStringLiteral("onlineScoreboardEnabled"));
        auto *password = dialog->findChild<QLineEdit *>(QStringLiteral("onlineScoreboardPassword"));
        QVERIFY(enabled != nullptr);
        QVERIFY(password != nullptr);
        QVERIFY(enabled->isChecked());
        QVERIFY(password->text().isEmpty());
        enabled->setChecked(false);
        dialog->accept();
    });
    action->trigger();
    QVERIFY(!QSettings().value(QStringLiteral("onlineScoreboard/enabled")).toBool());
    QVERIFY(!timer->isActive());
    QVERIFY(status->text().contains(QStringLiteral("Disabled")));
    QVERIFY(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    QVERIFY(!m_window->findChild<OnlineScorePublisher *>()->isSending());
    QCOMPARE(network.requests, 3);
    m_window.reset();
#endif
}

void MainWindowUiTest::bandmapSpotLifetimeIsConfigurable()
{
    m_window.reset();
    Spot spot;
    spot.callsign = QStringLiteral("K1OLD");
    spot.frequencyHz = 7'040'000;
    spot.band = QStringLiteral("40m");
    spot.mode = QStringLiteral("CW");
    spot.spotter = QStringLiteral("K1ABC");
    spot.comment = QStringLiteral("CQ TEST");
    spot.timestampUtc = QDateTime::currentDateTimeUtc().addSecs(-120);
    spot.source = QStringLiteral("test");
    QString error;
    QVERIFY2(m_repository->saveSpot(spot, &error), qPrintable(error));
    m_window = std::make_unique<MainWindow>(*m_repository);
    m_window->show();

    auto *bandmap = m_window->findChild<QTableWidget *>(QStringLiteral("dxBandmap"));
    auto *bandFilter = m_window->findChild<QComboBox *>(
        QStringLiteral("bandmapBandFilter"));
    QVERIFY(bandmap != nullptr);
    QVERIFY(bandFilter != nullptr);
    bandFilter->setCurrentIndex(bandFilter->findData(QString()));
    QCOMPARE(bandmap->rowCount(), 1);

    QSettings().setValue(QStringLiteral("dxCluster/spotLifetimeMinutes"), 1);
    QVERIFY(QMetaObject::invokeMethod(m_window.get(), "refreshBandmap"));
    QCOMPARE(bandmap->rowCount(), 0);
}

void MainWindowUiTest::bandmapRetainsActiveSpotsUnderHeavyTraffic()
{
    Spot spot;
    spot.frequencyHz = 7'040'000;
    spot.band = QStringLiteral("40m");
    spot.mode = QStringLiteral("CW");
    spot.spotter = QStringLiteral("K1ABC");
    spot.comment = QStringLiteral("CQ TEST");
    spot.timestampUtc = QDateTime::currentDateTimeUtc();
    spot.source = QStringLiteral("test");
    for (int index = 0; index < 501; ++index) {
        spot.callsign = QStringLiteral("K1TEST%1").arg(index);
        QVERIFY(QMetaObject::invokeMethod(m_window.get(), "receiveSpot", Qt::DirectConnection,
                                          Q_ARG(logger::Spot, spot)));
    }
    auto *bandmap = m_window->findChild<QTableWidget *>(QStringLiteral("dxBandmap"));
    auto *bandFilter = m_window->findChild<QComboBox *>(QStringLiteral("bandmapBandFilter"));
    QVERIFY(bandmap != nullptr);
    QVERIFY(bandFilter != nullptr);
    bandFilter->setCurrentIndex(bandFilter->findData(QString()));
    QVERIFY(QMetaObject::invokeMethod(m_window.get(), "refreshBandmap"));
    QCOMPARE(bandmap->rowCount(), 501);

    m_window.reset();
    m_window = std::make_unique<MainWindow>(*m_repository);
    bandmap = m_window->findChild<QTableWidget *>(QStringLiteral("dxBandmap"));
    bandFilter = m_window->findChild<QComboBox *>(QStringLiteral("bandmapBandFilter"));
    QVERIFY(bandmap != nullptr);
    QVERIFY(bandFilter != nullptr);
    bandFilter->setCurrentIndex(bandFilter->findData(QString()));
    QCOMPARE(bandmap->rowCount(), 501);
}

void MainWindowUiTest::bandmapCanSwitchBetweenListAndAxis()
{
    const auto addSpot = [this](const QString &callsign, const QString &band,
                                qint64 frequency) {
        Spot spot;
        spot.callsign = callsign;
        spot.frequencyHz = frequency;
        spot.band = band;
        spot.mode = QStringLiteral("CW");
        spot.spotter = QStringLiteral("K1ABC");
        spot.comment = QStringLiteral("CQ TEST");
        spot.timestampUtc = QDateTime::currentDateTimeUtc();
        spot.source = QStringLiteral("test");
        return QMetaObject::invokeMethod(
            m_window.get(), "receiveSpot", Qt::DirectConnection,
            Q_ARG(logger::Spot, spot));
    };
    QVERIFY(addSpot(QStringLiteral("K1FORTY"), QStringLiteral("40m"), 7'040'000));
    QVERIFY(addSpot(QStringLiteral("K1TWENTY"), QStringLiteral("20m"), 14'020'000));

    auto *bandmap = m_window->findChild<QTableWidget *>(QStringLiteral("dxBandmap"));
    auto *axis = m_window->findChild<QWidget *>(QStringLiteral("dxBandmapFrequencyAxis"));
    auto *bandFilter = m_window->findChild<QComboBox *>(
        QStringLiteral("bandmapBandFilter"));
    auto *viewSelector = m_window->findChild<QCheckBox *>(
        QStringLiteral("bandmapViewSelector"));
    auto *modeFilter = m_window->findChild<QComboBox *>(
        QStringLiteral("bandmapModeFilter"));
    auto *activeBand = m_window->findChild<QComboBox *>(QStringLiteral("bandSelectorA"));
    QVERIFY(bandmap != nullptr);
    QVERIFY(axis != nullptr);
    QVERIFY(bandFilter != nullptr);
    QVERIFY(viewSelector != nullptr);
    QVERIFY(modeFilter != nullptr);
    QVERIFY(activeBand != nullptr);
    bandFilter->setCurrentIndex(bandFilter->findData(QStringLiteral("40m")));
    QTRY_COMPARE(bandmap->rowCount(), 1);
    QVERIFY(!viewSelector->isChecked());
    QVERIFY(bandmap->isVisible());
    QVERIFY(!axis->isVisible());

    viewSelector->setChecked(true);
    QCoreApplication::processEvents();
    QVERIFY(!bandmap->isVisible());
    QVERIFY(axis->isVisible());
    QCOMPARE(axis->property("band").toString(), QStringLiteral("40m"));
    QCOMPARE(axis->property("spotCount").toInt(), 1);
    QCOMPARE(axis->property("lowerFrequencyHz").toLongLong(), 7'000'000);
    QCOMPARE(axis->property("upperFrequencyHz").toLongLong(), 7'300'000);
    QTRY_VERIFY(axis->height() > 200);
    const QRectF plot = axis->contentsRect();
    const qreal markerY = plot.bottom() - (7'040'000.0 - 7'000'000.0)
        / (7'300'000.0 - 7'000'000.0) * plot.height();
    const QPoint markerPoint(qRound(plot.left()), qRound(markerY));
    QTest::mouseClick(axis, Qt::LeftButton, Qt::NoModifier, markerPoint);
    QCOMPARE(axis->property("selectedKey").toString(),
             QStringLiteral("K1FORTY|40m|CW"));
    QTest::mouseDClick(axis, Qt::LeftButton, Qt::NoModifier, markerPoint);
    QCOMPARE(callEdit()->text(), QStringLiteral("K1FORTY"));

    const QPoint zoomPoint(qRound(plot.left()), qRound(plot.center().y()));
    const auto sendWheel = [axis, &zoomPoint](int delta) {
        QWheelEvent event(QPointF(zoomPoint), QPointF(axis->mapToGlobal(zoomPoint)),
                          QPoint(), QPoint(0, delta), Qt::NoButton, Qt::NoModifier,
                          Qt::NoScrollPhase, false);
        QApplication::sendEvent(axis, &event);
    };
    sendWheel(120);
    qint64 viewLower = axis->property("viewLowerFrequencyHz").toLongLong();
    qint64 viewUpper = axis->property("viewUpperFrequencyHz").toLongLong();
    QCOMPARE(viewUpper - viewLower, qint64(240'000));
    const qreal fraction = (zoomPoint.y() - plot.top()) / plot.height();
    QCOMPARE(viewLower, qint64(7'300'000) - qRound64(fraction * 300'000)
                           - qRound64((1.0 - fraction) * 240'000));

    modeFilter->setCurrentIndex(modeFilter->findData(QStringLiteral("SSB")));
    QCOMPARE(axis->property("spotCount").toInt(), 0);
    QCOMPARE(axis->property("viewUpperFrequencyHz").toLongLong()
                 - axis->property("viewLowerFrequencyHz").toLongLong(),
             qint64(240'000));
    sendWheel(-120);
    QCOMPARE(axis->property("viewUpperFrequencyHz").toLongLong()
                 - axis->property("viewLowerFrequencyHz").toLongLong(),
             qint64(300'000));
    sendWheel(120);
    QTest::mouseDClick(axis, Qt::LeftButton, Qt::NoModifier, QPoint(70, 50));
    QCOMPARE(axis->property("viewLowerFrequencyHz").toLongLong(), qint64(7'000'000));
    QCOMPARE(axis->property("viewUpperFrequencyHz").toLongLong(), qint64(7'300'000));
    modeFilter->setCurrentIndex(modeFilter->findData(QString()));
    bandFilter->setCurrentIndex(bandFilter->findData(QString()));
    activeBand->setCurrentText(QStringLiteral("20m"));
    QCOMPARE(axis->property("band").toString(), QStringLiteral("20m"));
    QCOMPARE(axis->property("spotCount").toInt(), 1);
}

void MainWindowUiTest::bandmapFiltersSpotsByMode()
{
    const auto addSpot = [this](const QString &callsign, const QString &mode) {
        Spot spot;
        spot.callsign = callsign;
        spot.frequencyHz = 7'040'000;
        spot.band = QStringLiteral("40m");
        spot.mode = mode;
        spot.spotter = QStringLiteral("K1ABC");
        spot.comment = QStringLiteral("CQ TEST");
        spot.timestampUtc = QDateTime::currentDateTimeUtc();
        spot.source = QStringLiteral("test");
        return QMetaObject::invokeMethod(
            m_window.get(), "receiveSpot", Qt::DirectConnection,
            Q_ARG(logger::Spot, spot));
    };
    QVERIFY(addSpot(QStringLiteral("K1CW"), QStringLiteral("CW")));
    QVERIFY(addSpot(QStringLiteral("K1SSB"), QStringLiteral("SSB")));
    QVERIFY(addSpot(QStringLiteral("K1UNKNOWN"), QString()));

    auto *bandmap = m_window->findChild<QTableWidget *>(QStringLiteral("dxBandmap"));
    auto *bandFilter = m_window->findChild<QComboBox *>(
        QStringLiteral("bandmapBandFilter"));
    auto *modeFilter = m_window->findChild<QComboBox *>(
        QStringLiteral("bandmapModeFilter"));
    QVERIFY(bandmap != nullptr);
    QVERIFY(bandFilter != nullptr);
    QVERIFY(modeFilter != nullptr);
    bandFilter->setCurrentIndex(bandFilter->findData(QString()));
    QCOMPARE(bandmap->rowCount(), 3);

    modeFilter->setCurrentIndex(modeFilter->findData(QStringLiteral("CW")));
    QCOMPARE(bandmap->rowCount(), 1);
    QCOMPARE(bandmap->item(0, 1)->text(), QStringLiteral("K1CW"));

    modeFilter->setCurrentIndex(modeFilter->findData(QString()));
    QCOMPARE(bandmap->rowCount(), 3);

    auto *continentFilter = m_window->findChild<QComboBox *>(
        QStringLiteral("bandmapContinentFilter"));
    QVERIFY(continentFilter != nullptr);
    continentFilter->setCurrentIndex(
        continentFilter->findData(QStringLiteral("@unknown")));
    QCOMPARE(bandmap->rowCount(), 3);
    continentFilter->setCurrentIndex(
        continentFilter->findData(QStringLiteral("EU")));
    QCOMPARE(bandmap->rowCount(), 0);
    continentFilter->setCurrentIndex(continentFilter->findData(QString()));
    QCOMPARE(bandmap->rowCount(), 3);
}

void MainWindowUiTest::bandmapNewMultiplierFilterAndMatrixUpdate()
{
    const auto addSpot = [this](const QString &callsign) {
        Spot spot;
        spot.callsign = callsign;
        spot.frequencyHz = 7'040'000;
        spot.band = QStringLiteral("40m");
        spot.mode = QStringLiteral("CW");
        spot.spotter = QStringLiteral("K1ABC");
        spot.comment = QStringLiteral("CQ TEST");
        spot.timestampUtc = QDateTime::currentDateTimeUtc();
        spot.source = QStringLiteral("local-skimmer:7300");
        return QMetaObject::invokeMethod(
            m_window.get(), "receiveSpot", Qt::DirectConnection,
            Q_ARG(logger::Spot, spot));
    };
    QVERIFY(addSpot(QStringLiteral("W1AAA")));
    QVERIFY(addSpot(QStringLiteral("W1BBB")));
    QVERIFY(addSpot(QStringLiteral("K1AAA")));

    auto *bandmap =
        m_window->findChild<QTableWidget *>(QStringLiteral("dxBandmap"));
    auto *newMultiplierFilter = m_window->findChild<QCheckBox *>(
        QStringLiteral("bandmapNewMultiplierFilter"));
    auto *checkCallGrid =
        m_window->findChild<QTableWidget *>(QStringLiteral("checkCallGrid"));
    QVERIFY(bandmap != nullptr);
    QVERIFY(newMultiplierFilter != nullptr);
    QVERIFY(checkCallGrid != nullptr);
    QTRY_COMPARE(bandmap->rowCount(), 3);

    callEdit()->setText(QStringLiteral("W1BBB"));
    QCoreApplication::processEvents();
    QCOMPARE(checkCallGrid->item(1, 1)->text(), QStringLiteral("+M"));

    newMultiplierFilter->setChecked(true);
    QCOMPARE(bandmap->rowCount(), 3);
    enterQso(QStringLiteral("W1AAA"), QString(), QStringLiteral("1"));
    callEdit()->setText(QStringLiteral("W1BBB"));
    QCoreApplication::processEvents();
    QCOMPARE(checkCallGrid->item(1, 1)->text(), QStringLiteral("M"));
    QCOMPARE(checkCallGrid->item(1, 1)->toolTip(),
             QStringLiteral("Multiplier already worked."));
    QCOMPARE(bandmap->rowCount(), 1);
    QCOMPARE(bandmap->item(0, 1)->text(), QStringLiteral("K1AAA"));
}

void MainWindowUiTest::scoreSummarySeparatesMultiplierDefinitions_data()
{
    QTest::addColumn<QString>("contestName");
    QTest::addColumn<QStringList>("labels");
    QTest::addColumn<QStringList>("exchanges");
    QTest::addColumn<QStringList>("expected40m");
    QTest::addColumn<QStringList>("expected20m");
    QTest::addColumn<QStringList>("expectedTotal");
    QTest::addColumn<bool>("customAppearance");
    for (bool custom : {false, true}) {
        const QByteArray suffix = custom ? QByteArray("-custom-32pt") : QByteArray();
        QTest::newRow((QByteArray("cqww-zone-and-dxcc") + suffix).constData())
            << QStringLiteral("CQ WW DX Contest")
            << QStringList{QStringLiteral("CQ Zone"), QStringLiteral("DXCC")}
            << QStringList{QStringLiteral("599 5"), QStringLiteral("599 5"),
                           QStringLiteral("599 5"), QStringLiteral("599 4")}
            << QStringList{QStringLiteral("1"), QStringLiteral("2")}
            << QStringList{QStringLiteral("2"), QStringLiteral("1")}
            << QStringList{QStringLiteral("3"), QStringLiteral("3")} << custom;
        QTest::newRow((QByteArray("iaru-two-exchange-multipliers") + suffix).constData())
            << QStringLiteral("IARU HF Championship")
            << QStringList{QStringLiteral("ITU Zone"), QStringLiteral("HQ / official designator")}
            << QStringList{QStringLiteral("report=599 itu_zone=8"),
                           QStringLiteral("report=599 hq=RAC"),
                           QStringLiteral("report=599 itu_zone=8"),
                           QStringLiteral("report=599 itu_zone=9")}
            << QStringList{QStringLiteral("1"), QStringLiteral("1")}
            << QStringList{QStringLiteral("2"), QStringLiteral("0")}
            << QStringList{QStringLiteral("3"), QStringLiteral("1")} << custom;
    }
}

void MainWindowUiTest::scoreSummarySeparatesMultiplierDefinitions()
{
    QFETCH(QString, contestName);
    QFETCH(QStringList, labels);
    QFETCH(QStringList, exchanges);
    QFETCH(QStringList, expected40m);
    QFETCH(QStringList, expected20m);
    QFETCH(QStringList, expectedTotal);
    QFETCH(bool, customAppearance);
    auto *selector = m_window->findChild<QComboBox *>(QStringLiteral("contestSelector"));
    const int contestIndex = selector->findText(contestName, Qt::MatchContains);
    QVERIFY(contestIndex >= 0);
    const qint64 contestId = selector->itemData(contestIndex).toLongLong();
    QString error;
    const QStringList calls{QStringLiteral("W1AAA"), QStringLiteral("VE1AAA"),
                            QStringLiteral("W2AAA"), QStringLiteral("W3AAA")};
    for (int index = 0; index < calls.size(); ++index) {
        Qso qso;
        qso.contestId = contestId;
        qso.callsign = calls.at(index);
        qso.stationCallsign = QStringLiteral("SP9TEST");
        qso.band = index < 2 ? QStringLiteral("40m") : QStringLiteral("20m");
        qso.mode = QStringLiteral("CW");
        qso.frequencyHz = index < 2 ? 7025000 : 14025000;
        qso.timestampUtc = QDateTime::currentDateTimeUtc().addSecs(index - 10);
        qso.sentExchange = QStringLiteral("599 15");
        qso.receivedExchange = exchanges.at(index);
        qso.points = 3;
        QVERIFY2(m_repository->saveQso(qso, &error), qPrintable(error));
    }
    const QString path = m_dataDir.filePath(QStringLiteral("summary-cty.dat"));
    QFile cty(path);
    QVERIFY(cty.open(QIODevice::WriteOnly));
    cty.write("Poland: 15: 28: EU: 52: -18: -1: SP:\n SP;\n"
              "United States: 5: 8: NA: 40: 75: 5: K:\n K,W;\n"
              "Canada: 5: 9: NA: 45: 75: 5: VE:\n VE;\n");
    cty.close();
    QSettings().setValue(QStringLiteral("supportData/ctyDat"), path);
    AppearanceOverrides overrides;
    if (customAppearance) {
        const bool dark = contestName.startsWith(QLatin1String("CQ"));
        overrides[QStringLiteral("summary")].colors = {
            {QStringLiteral("background"), dark ? QColor("#17293B") : QColor("#F0E8D0")},
            {QStringLiteral("foreground"), dark ? Qt::white : Qt::black}};
        overrides[QStringLiteral("summary")].fontPointSizes = {
            {QStringLiteral("text"), 32}, {QStringLiteral("header"), 32}};
        QSettings settings;
        QVERIFY2(saveAppearanceSettings(settings, m_window->appearancePanels(), overrides, error),
                 qPrintable(error));
    }
    m_window.reset();
    m_window = std::make_unique<MainWindow>(*m_repository);
    m_window->show();
    selector = m_window->findChild<QComboBox *>(QStringLiteral("contestSelector"));
    selector->setCurrentIndex(selector->findData(contestId));
    auto *summary = m_window->findChild<QTableWidget *>(QStringLiteral("summaryTable"));
    auto *topStatus = m_window->findChild<QLabel *>(QStringLiteral("topStatus"));
    auto *rate = m_window->findChild<QLabel *>(QStringLiteral("rateText"));
    QVERIFY(summary != nullptr);
    QVERIFY(topStatus != nullptr);
    QVERIFY(rate != nullptr);
    QCOMPARE(summary->columnCount(), 6);
    QCOMPARE(summary->horizontalHeaderItem(3)->text(), labels.at(0));
    QCOMPARE(summary->horizontalHeaderItem(4)->text(), labels.at(1));
    if (customAppearance) {
        QCoreApplication::processEvents();
        QCOMPARE(summary->font().pointSize(), 32);
        QCOMPARE(summary->palette().color(QPalette::Base),
                 overrides.value(QStringLiteral("summary")).colors.value(QStringLiteral("background")));
        for (int column = 0; column < summary->columnCount(); ++column) {
            const int required = summary->horizontalHeader()->fontMetrics()
                .horizontalAdvance(summary->horizontalHeaderItem(column)->text()) + 8;
            QVERIFY2(summary->columnWidth(column) >= required,
                qPrintable(QStringLiteral("column %1: width %2, required %3, minimum %4")
                    .arg(column).arg(summary->columnWidth(column)).arg(required)
                    .arg(summary->horizontalHeader()->minimumSectionSize())));
        }
    }
    const auto checkRow = [summary](const QString &band, const QStringList &counts) {
        for (int row = 0; row < summary->rowCount(); ++row) {
            if (summary->item(row, 0)->text() == band) {
                QCOMPARE(summary->item(row, 3)->text(), counts.at(0));
                QCOMPARE(summary->item(row, 4)->text(), counts.at(1));
                return;
            }
        }
        QFAIL("Summary row not found");
    };
    checkRow(QStringLiteral("40m"), expected40m);
    checkRow(QStringLiteral("20m"), expected20m);
    checkRow(QStringLiteral("TOTAL"), expectedTotal);
    for (int index = 0; index < labels.size(); ++index) {
        QVERIFY(topStatus->text().contains(
            labels.at(index) + QLatin1Char(' ') + expectedTotal.at(index)));
        QVERIFY(rate->text().contains(
            labels.at(index) + QLatin1Char(' ') + expected40m.at(index)));
    }
    const auto stored = m_repository->qsosForContest(contestId, 0, &error);
    QCOMPARE(stored.size(), 4);
    for (const Qso &qso : stored) {
        QCOMPARE(qso.points, 3);
    }

    selector->setCurrentIndex(
        selector->findText(QStringLiteral("General QSO Logging"), Qt::MatchContains));
    QCOMPARE(summary->columnCount(), 5);
    QVERIFY(summary->isColumnHidden(3));
    selector->setCurrentIndex(
        selector->findText(QStringLiteral("Serial Sprint"), Qt::MatchContains));
    QCOMPARE(summary->columnCount(), 5);
    QCOMPARE(summary->horizontalHeaderItem(3)->text(), QStringLiteral("Mult"));
    QVERIFY(!summary->isColumnHidden(3));
    selector->setCurrentIndex(selector->findData(contestId));
    QCOMPARE(summary->columnCount(), 6);
    QVERIFY(!summary->isColumnHidden(3));
    QVERIFY(!summary->isColumnHidden(4));
    checkRow(QStringLiteral("TOTAL"), expectedTotal);
    if (contestName.startsWith(QStringLiteral("CQ WW"))) {
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        auto *finalScore = m_window->findChild<QLabel *>(QStringLiteral("finalScore"));
        QVERIFY(finalScore != nullptr);
        QCOMPARE(finalScore->text(), QStringLiteral("FINAL SCORE: 72"));
        panelA()->findChildren<QComboBox *>().first()->setCurrentText(QStringLiteral("20m"));
        QVERIFY(sentEdit(QStringLiteral("zone")) != nullptr);
        QVERIFY(exchangeEdit(QStringLiteral("zone")) != nullptr);
        callEdit()->setText(QStringLiteral("VE2AAA"));
        sentEdit(QStringLiteral("zone"))->setText(QStringLiteral("15"));
        exchangeEdit(QStringLiteral("zone"))->setText(QStringLiteral("3"));
        auto *logButton = m_window->findChild<QPushButton *>(QStringLiteral("logQsoA"));
        QVERIFY(logButton != nullptr);
        logButton->click();
        QVERIFY2(m_repository->qsosForContest(contestId, 0, &error).size() == 5,
                 qPrintable(message()));
        checkRow(QStringLiteral("20m"), {QStringLiteral("3"), QStringLiteral("2")});
        checkRow(QStringLiteral("TOTAL"), {QStringLiteral("4"), QStringLiteral("4")});
        QCOMPARE(finalScore->text(), QStringLiteral("FINAL SCORE: 120"));
        QVERIFY(topStatus->text().contains(QStringLiteral("CQ Zone 4")));
        QVERIFY(topStatus->text().contains(QStringLiteral("DXCC 4")));
    }
}

void MainWindowUiTest::neededSummaryCountsNewQsosAndMultipliers()
{
    const auto addSpot = [this](const QString &callsign, const QString &mode) {
        Spot spot;
        spot.callsign = callsign;
        spot.frequencyHz = 7'040'000;
        spot.band = QStringLiteral("40m");
        spot.mode = mode;
        spot.spotter = QStringLiteral("K1SPOTTER");
        spot.comment = QStringLiteral("CQ TEST");
        spot.timestampUtc = QDateTime::currentDateTimeUtc();
        spot.source = QStringLiteral("cluster");
        return QMetaObject::invokeMethod(
            m_window.get(), "receiveSpot", Qt::DirectConnection,
            Q_ARG(logger::Spot, spot));
    };
    QVERIFY(addSpot(QStringLiteral("W1AAA"), QStringLiteral("CW")));
    QVERIFY(addSpot(QStringLiteral("K1AAA"), QStringLiteral("CW")));

    auto *summary = m_window->findChild<QTableWidget *>(
        QStringLiteral("neededSummary"));
    QVERIFY(summary != nullptr);
    auto findCellRow = [summary](const QString &band, const QString &mode) {
        for (int row = 0; row < summary->rowCount(); ++row) {
            if (summary->item(row, 0)->text() == band
                && summary->item(row, 1)->text() == mode) {
                return row;
            }
        }
        return -1;
    };
    int row = findCellRow(QStringLiteral("40m"), QStringLiteral("CW"));
    QVERIFY(row >= 0);
    QTRY_COMPARE(summary->item(row, 2)->text(), QStringLiteral("2"));
    QCOMPARE(summary->item(row, 3)->text(), QStringLiteral("2"));

    enterQso(QStringLiteral("W1AAA"), QString(), QStringLiteral("1"));
    row = findCellRow(QStringLiteral("40m"), QStringLiteral("CW"));
    QVERIFY(row >= 0);
    QCOMPARE(summary->item(row, 2)->text(), QStringLiteral("1"));
    QCOMPARE(summary->item(row, 3)->text(), QStringLiteral("1"));

    auto *bandFilter = m_window->findChild<QComboBox *>(
        QStringLiteral("bandmapBandFilter"));
    auto *modeFilter = m_window->findChild<QComboBox *>(
        QStringLiteral("bandmapModeFilter"));
    auto *multFilter = m_window->findChild<QCheckBox *>(
        QStringLiteral("bandmapNewMultiplierFilter"));
    auto *summaryDock = m_window->findChild<QDockWidget *>(
        QStringLiteral("neededSummaryDock"));
    QVERIFY(bandFilter != nullptr);
    QVERIFY(modeFilter != nullptr);
    QVERIFY(multFilter != nullptr);
    QVERIFY(summaryDock != nullptr);
    summaryDock->raise();
    QCoreApplication::processEvents();
    QVERIFY(QMetaObject::invokeMethod(
        summary, "cellClicked", Qt::DirectConnection,
        Q_ARG(int, row), Q_ARG(int, 0)));
    QCOMPARE(bandFilter->currentData().toString(), QStringLiteral("40m"));
    QCOMPARE(modeFilter->currentData().toString(), QStringLiteral("CW"));
    QVERIFY(multFilter->isChecked());
}

void MainWindowUiTest::bandmapBlacklistAndDeduplicatesSpots()
{
    const auto addSpot = [this](const QString &callsign, const QString &spotter,
                                const QString &source) {
        Spot spot;
        spot.callsign = callsign;
        spot.frequencyHz = 7'040'000;
        spot.band = QStringLiteral("40m");
        spot.mode = QStringLiteral("CW");
        spot.spotter = spotter;
        spot.comment = QStringLiteral("CQ TEST");
        spot.timestampUtc = QDateTime::currentDateTimeUtc();
        spot.source = source;
        return QMetaObject::invokeMethod(
            m_window.get(), "receiveSpot", Qt::DirectConnection,
            Q_ARG(logger::Spot, spot));
    };
    QVERIFY(addSpot(QStringLiteral("W1GOOD"), QStringLiteral("K1SPOTTER"),
                    QStringLiteral("cluster-a")));
    QVERIFY(addSpot(QStringLiteral("W1GOOD"), QStringLiteral("K2SPOTTER"),
                    QStringLiteral("skimmer-b")));
    QVERIFY(addSpot(QStringLiteral("W1BAD"), QStringLiteral("K1SPOTTER"),
                    QStringLiteral("cluster-a")));

    auto *bandmap = m_window->findChild<QTableWidget *>(QStringLiteral("dxBandmap"));
    auto *bandFilter = m_window->findChild<QComboBox *>(
        QStringLiteral("bandmapBandFilter"));
    QVERIFY(bandmap != nullptr);
    QVERIFY(bandFilter != nullptr);
    bandFilter->setCurrentIndex(bandFilter->findData(QString()));
    QCOMPARE(bandmap->rowCount(), 2);

    int goodRow = -1;
    for (int row = 0; row < bandmap->rowCount(); ++row) {
        if (bandmap->item(row, 1)->text() == QStringLiteral("W1GOOD")) {
            goodRow = row;
        }
    }
    QVERIFY(goodRow >= 0);
    QSettings().setValue(QStringLiteral("dxCluster/spotBlacklist"),
                         QStringLiteral("W1BAD, K1SPOTTER"));
    QVERIFY(QMetaObject::invokeMethod(m_window.get(), "refreshBandmap"));
    QCOMPARE(bandmap->rowCount(), 1);
    QCOMPARE(bandmap->item(0, 1)->text(), QStringLiteral("W1GOOD"));
}

void MainWindowUiTest::languagePreferenceIsPersisted()
{
    QTranslator catalog;
    QVERIFY(catalog.load(QStringLiteral(":/i18n/lnxlog_pl.qm")));
    auto *newLog = m_window->findChild<QAction *>(QStringLiteral("newLogAction"));
    QVERIFY(newLog != nullptr);
    auto *bandmap = m_window->findChild<QTableWidget *>(QStringLiteral("dxBandmap"));
    QVERIFY(bandmap != nullptr);
    callEdit()->setText(QStringLiteral("SP9DRAFT"));
    const auto *originalWindow = m_window.get();
    auto *polish = m_window->findChild<QAction *>(
        QStringLiteral("languagePolishAction"));
    auto *english = m_window->findChild<QAction *>(
        QStringLiteral("languageEnglishAction"));
    QVERIFY(polish != nullptr);
    QVERIFY(english != nullptr);
    QVERIFY(english->isChecked());
    polish->trigger();
    QCOMPARE(QSettings().value(QStringLiteral("ui/language")).toString(),
             QStringLiteral("pl"));
    QVERIFY(polish->isChecked());
    QCOMPARE(newLog->text(), QString::fromUtf8("&Nowy log..."));
    QCOMPARE(english->text(), QString::fromUtf8("Angielski"));
    QCOMPARE(bandmap->horizontalHeaderItem(1)->text(), QStringLiteral("Znak"));
    QCOMPARE(callEdit()->text(), QStringLiteral("SP9DRAFT"));
    QCOMPARE(m_window.get(), originalWindow);
    english->trigger();
    QCOMPARE(QSettings().value(QStringLiteral("ui/language")).toString(),
             QStringLiteral("en"));
    QVERIFY(english->isChecked());
    QCOMPARE(newLog->text(), QStringLiteral("&New log..."));
    QCOMPARE(english->text(), QStringLiteral("English"));
    QCOMPARE(bandmap->horizontalHeaderItem(1)->text(), QStringLiteral("Call"));
    QCOMPARE(callEdit()->text(), QStringLiteral("SP9DRAFT"));
}

void MainWindowUiTest::polishCatalogTranslatesWindowAfterRestart()
{
    auto *polish = m_window->findChild<QAction *>(
        QStringLiteral("languagePolishAction"));
    QVERIFY(polish != nullptr);
    polish->trigger();
    QCOMPARE(QSettings().value(QStringLiteral("ui/language")).toString(),
             QStringLiteral("pl"));
    m_window.reset();

    QTranslator translator;
    QVERIFY(translator.load(QStringLiteral(":/i18n/lnxlog_pl.qm")));
    QVERIFY(QCoreApplication::installTranslator(&translator));
    m_window = std::make_unique<MainWindow>(*m_repository);
    auto *newLog = m_window->findChild<QAction *>(QStringLiteral("newLogAction"));
    QVERIFY(newLog != nullptr);
    QCOMPARE(newLog->text(), QString::fromUtf8("&Nowy log..."));
    auto *scoreboardAction = m_window->findChild<QAction *>(
        QStringLiteral("configureOnlineScoreboardAction"));
    QVERIFY(scoreboardAction != nullptr);
    QCOMPARE(scoreboardAction->text(), QString::fromUtf8("Ustawienia tablicy wyników online..."));
    auto *scoreboardStatus = m_window->findChild<QLabel *>(QStringLiteral("onlineScoreboardStatus"));
    QVERIFY(scoreboardStatus != nullptr);
    QCOMPARE(scoreboardStatus->text(), QString::fromUtf8("Wynik online: Wyłączony"));
    QCOMPARE(QCoreApplication::translate("logger::OnlineScorePublisher", "Score accepted."),
             QString::fromUtf8("Wynik przyjęty."));
    auto *bandmap = m_window->findChild<QTableWidget *>(QStringLiteral("dxBandmap"));
    QVERIFY(bandmap != nullptr);
    QCOMPARE(bandmap->horizontalHeaderItem(1)->text(), QString::fromUtf8("Znak"));
    auto *neededSummary = m_window->findChild<QTableWidget *>(
        QStringLiteral("neededSummary"));
    QVERIFY(neededSummary != nullptr);
    QCOMPARE(neededSummary->horizontalHeaderItem(2)->text(),
             QString::fromUtf8("Nowe QSO"));
    auto *english = m_window->findChild<QAction *>(
        QStringLiteral("languageEnglishAction"));
    QVERIFY(english != nullptr);
    QCOMPARE(english->text(), QString::fromUtf8("Angielski"));
    english->trigger();
    m_window.reset();
    QVERIFY(QCoreApplication::removeTranslator(&translator));

    m_window = std::make_unique<MainWindow>(*m_repository);
    newLog = m_window->findChild<QAction *>(QStringLiteral("newLogAction"));
    QVERIFY(newLog != nullptr);
    QCOMPARE(newLog->text(), QStringLiteral("&New log..."));
}

void MainWindowUiTest::aboutDialogShowsVersionBuildAndAuthor()
{
    auto *action = m_window->findChild<QAction *>(QStringLiteral("aboutAction"));
    QVERIFY(action != nullptr);
    auto *helpMenu = m_window->findChild<QMenu *>(QStringLiteral("helpMenu"));
    QVERIFY(helpMenu != nullptr);
    auto *polish = m_window->findChild<QAction *>(
        QStringLiteral("languagePolishAction"));
    auto *english = m_window->findChild<QAction *>(
        QStringLiteral("languageEnglishAction"));
    QVERIFY(polish != nullptr);
    QVERIFY(english != nullptr);
    polish->trigger();
    QCOMPARE(helpMenu->title(), QString::fromUtf8("&Pomoc"));
    QCOMPARE(action->text(), QString::fromUtf8("&O programie LnxLog"));
    english->trigger();
    QCOMPARE(helpMenu->title(), QStringLiteral("&Help"));
    QCOMPARE(action->text(), QStringLiteral("&About LnxLog"));

    runWhenModalAppears([](QDialog *dialog) {
        auto *messageBox = qobject_cast<QMessageBox *>(dialog);
        QVERIFY(messageBox != nullptr);
        QCOMPARE(messageBox->windowTitle(), QStringLiteral("About LnxLog"));
        const QStringList details = messageBox->informativeText().split(QLatin1Char('\n'));
        QCOMPARE(details.size(), 3);
        QVERIFY(details.at(0).startsWith(QStringLiteral("Version: ")));
        QVERIFY(details.at(0).size() > QStringLiteral("Version: ").size());
        QVERIFY(details.at(1).startsWith(QStringLiteral("Build: ")));
        QVERIFY(details.at(1).size() > QStringLiteral("Build: ").size());
        QCOMPARE(details.at(2), QStringLiteral("Author: Marcin SP6MI"));
        messageBox->accept();
    });
    action->trigger();
}

void MainWindowUiTest::userGuideActionRendersMarkdown()
{
    auto *action = m_window->findChild<QAction *>(QStringLiteral("userGuideAction"));
    QVERIFY(action != nullptr);
    action->trigger();

    auto *dialog = m_window->findChild<QDialog *>(QString(), Qt::FindDirectChildrenOnly);
    QVERIFY(dialog != nullptr);
    QCOMPARE(dialog->windowTitle(), QStringLiteral("LnxLog Documentation"));
    auto *browser = dialog->findChild<QTextBrowser *>(QStringLiteral("userGuideBrowser"));
    QVERIFY(browser != nullptr);
    auto *documents = dialog->findChild<QListWidget *>(
        QStringLiteral("userGuideDocumentsList"));
    QVERIFY(documents != nullptr);
    QCOMPARE(documents->count(), 7);
    QVERIFY(documents->currentItem() != nullptr);
    QCOMPARE(documents->currentItem()->data(Qt::UserRole).toString(),
             QStringLiteral("Instrukcja_obslugi.md"));
    QVERIFY(browser->toPlainText().contains(QStringLiteral("LnxLog")));
    const int userGuideRow = documents->currentRow();
    QListWidgetItem *appearancePlan = nullptr;
    for (int row = 0; row < documents->count(); ++row) {
        documents->setCurrentRow(row);
        QVERIFY2(browser->toHtml().contains(QStringLiteral("<h1")),
                 qPrintable(documents->currentItem()->text()));
        if (documents->currentItem()->data(Qt::UserRole).toString()
            == QLatin1String("Plan_implementacji.md")) {
            appearancePlan = documents->currentItem();
        }
    }
    QVERIFY(appearancePlan != nullptr);
    documents->setCurrentItem(appearancePlan);
    const QUrl planUrl = browser->source();
    QCOMPARE(planUrl, QUrl(QStringLiteral("qrc:/docs_pl/Plan_implementacji.md")));
    QVERIFY(browser->toPlainText().startsWith(QStringLiteral("Plan implementacji wyglądu okien")));
    browser->setSource(planUrl.resolved(QUrl(QStringLiteral("../TODO.md"))));
    QVERIFY(browser->toPlainText().startsWith(QStringLiteral("TODO")));
    browser->setSource(planUrl.resolved(QUrl(QStringLiteral("../FUNKCJONALNOSCI.md"))));
    QVERIFY(browser->toPlainText().startsWith(QStringLiteral("Funkcjonalności programu")));
    documents->setCurrentRow(userGuideRow);
    QCOMPARE(browser->source(), QUrl(QStringLiteral("qrc:/docs_pl/Instrukcja_obslugi.md")));
    QVERIFY(browser->toPlainText().contains(QStringLiteral("LnxLog")));
    dialog->close();
}

void MainWindowUiTest::colorPaletteOptionIsRemoved()
{
    QVERIFY(m_window->findChild<QMenu *>(QStringLiteral("colorPaletteMenu")) == nullptr);
    QVERIFY(m_window->findChild<QAction *>(
                QStringLiteral("colorPaletteCurrentAction")) == nullptr);
    QVERIFY(m_window->findChild<QAction *>(
                QStringLiteral("colorPaletteMonokaiAction")) == nullptr);
    QVERIFY(!QSettings().contains(QStringLiteral("ui/colorPalette")));
    QVERIFY(m_window->styleSheet().contains(QStringLiteral("#20B2AA")));
}

void MainWindowUiTest::appearanceRegistryTracksIndependentPanelsAndLanguage()
{
    const QMap<QString, QString> expectedObjects{
        {QStringLiteral("recentQsos"), QStringLiteral("recentQsos")},
        {QStringLiteral("entryA"), QStringLiteral("entryPanel")},
        {QStringLiteral("entryB"), QStringLiteral("entryPanel")},
        {QStringLiteral("bandmapA"), QStringLiteral("radioABandmapPane")},
        {QStringLiteral("bandmapB"), QStringLiteral("bandmapPane")},
        {QStringLiteral("checkCall"), QStringLiteral("checkCallPane")},
        {QStringLiteral("checkPartial"), QStringLiteral("checkPartialPane")},
        {QStringLiteral("neededSummary"), QStringLiteral("neededSummaryPane")},
        {QStringLiteral("summary"), QStringLiteral("summaryPane")},
        {QStringLiteral("rate"), QStringLiteral("ratePane")},
        {QStringLiteral("cluster"), QStringLiteral("clusterPane")},
        {QStringLiteral("contestInfo"), QStringLiteral("contestInfoPane")},
        {QStringLiteral("greyline"), QStringLiteral("greylinePane")},
        {QStringLiteral("networkStations"), QStringLiteral("networkStationsPane")},
        {QStringLiteral("cwInput"), QStringLiteral("cwInputWindow")},
        {QStringLiteral("topStatus"), QStringLiteral("topStatus")}
    };
    QMap<QString, QWidget *> roots;
    for (const AppearancePanel &panel : m_window->appearancePanels()) {
        QVERIFY2(expectedObjects.contains(panel.id), qPrintable(panel.id));
        QVERIFY2(!roots.contains(panel.id), qPrintable(panel.id));
        QVERIFY(!panel.widget.isNull());
        QCOMPARE(panel.widget->objectName(), expectedObjects.value(panel.id));
        QVERIFY(!panel.displayName().isEmpty());
        roots.insert(panel.id, panel.widget.data());
    }
    QCOMPARE(roots.size(), expectedObjects.size());
    QCOMPARE(roots.value(QStringLiteral("entryA")), panelA());
    auto *callB = m_window->findChild<QLineEdit *>(QStringLiteral("callsignInputB"));
    QVERIFY(callB != nullptr);
    QVERIFY(roots.value(QStringLiteral("entryB"))->isAncestorOf(callB));
    QVERIFY(roots.value(QStringLiteral("entryA")) != roots.value(QStringLiteral("entryB")));
    QVERIFY(roots.value(QStringLiteral("entryB"))->isHidden());
    QVERIFY(roots.value(QStringLiteral("bandmapA"))->isAncestorOf(
        m_window->findChild<QTableWidget *>(QStringLiteral("dxBandmapRadioA"))));
    QVERIFY(roots.value(QStringLiteral("bandmapB"))->isAncestorOf(
        m_window->findChild<QTableWidget *>(QStringLiteral("dxBandmap"))));

    auto *so2v = m_window->findChild<QCheckBox *>(QStringLiteral("so2vToggle"));
    QVERIFY(so2v != nullptr);
    RadioSnapshot snapshot;
    snapshot.state = ConnectionState::Connected;
    snapshot.dualVfoSupported = true;
    snapshot.frequencyHz = 7'030'000;
    snapshot.mode = QStringLiteral("CW");
    snapshot.vfos = {
        {QStringLiteral("A"), 0, 7'030'000, QStringLiteral("CW"), ConnectionState::Connected},
        {QStringLiteral("B"), 1, 7'040'000, QStringLiteral("CW"), ConnectionState::Connected}
    };
    QVERIFY(QMetaObject::invokeMethod(
        m_window.get(), "updateRadioSnapshotForRadio", Qt::DirectConnection,
        Q_ARG(int, 0), Q_ARG(logger::RadioSnapshot, snapshot)));
    so2v->setChecked(true);
    QVERIFY(!roots.value(QStringLiteral("entryB"))->isHidden());
    so2v->setChecked(false);
    auto *polish = m_window->findChild<QAction *>(QStringLiteral("languagePolishAction"));
    auto *english = m_window->findChild<QAction *>(QStringLiteral("languageEnglishAction"));
    QVERIFY(polish != nullptr);
    QVERIFY(english != nullptr);
    polish->trigger();
    QString translated;
    for (const AppearancePanel &panel : m_window->appearancePanels()) {
        QCOMPARE(panel.widget.data(), roots.value(panel.id));
        if (panel.id == QLatin1String("entryA")) {
            translated = panel.displayName();
        }
    }
    english->trigger();
    QCOMPARE(translated, QString::fromUtf8("Formularz QSO A"));
    for (const AppearancePanel &panel : m_window->appearancePanels()) {
        if (panel.id == QLatin1String("entryA")) {
            QCOMPARE(panel.displayName(), QStringLiteral("QSO entry A"));
        }
    }
    const QPointer<QWidget> oldEntry = roots.value(QStringLiteral("entryA"));
    m_window.reset();
    QVERIFY(oldEntry.isNull());
    m_window = std::make_unique<MainWindow>(*m_repository);
    QSet<QString> restoredIds;
    for (const AppearancePanel &panel : m_window->appearancePanels()) {
        QVERIFY(!panel.widget.isNull());
        restoredIds.insert(panel.id);
    }
    QCOMPARE(restoredIds, QSet<QString>(expectedObjects.keyBegin(), expectedObjects.keyEnd()));
    QVERIFY(!QSettings().contains(QStringLiteral("ui/appearance/entryA/background")));
}

void MainWindowUiTest::appearanceRegistryMatchesRenderedDefaults()
{
    QMap<QString, AppearancePanel> panels;
    for (const AppearancePanel &panel : m_window->appearancePanels()) {
        panels.insert(panel.id, panel);
    }
    const QStringList settingsBefore = QSettings().allKeys();
    const QString styleBefore = m_window->styleSheet();
    const QMap<QString, QString> tables{
        {QStringLiteral("recentQsos"), QStringLiteral("recentQsos")},
        {QStringLiteral("bandmapA"), QStringLiteral("dxBandmapRadioA")},
        {QStringLiteral("bandmapB"), QStringLiteral("dxBandmap")},
        {QStringLiteral("checkCall"), QStringLiteral("checkCallGrid")},
        {QStringLiteral("neededSummary"), QStringLiteral("neededSummary")},
        {QStringLiteral("summary"), QStringLiteral("summaryTable")},
        {QStringLiteral("cluster"), QStringLiteral("clusterLog")},
        {QStringLiteral("networkStations"), QStringLiteral("networkStationsTable")}
    };
    for (auto it = tables.cbegin(); it != tables.cend(); ++it) {
        const auto *widget = m_window->findChild<QTableWidget *>(it.value());
        QVERIFY(widget != nullptr);
        const AppearancePanel &panel = panels[it.key()];
        QCOMPARE(panel.defaultColors.value(QStringLiteral("background")),
                 widget->palette().color(QPalette::Base));
        QCOMPARE(panel.defaultColors.value(QStringLiteral("foreground")),
                 widget->palette().color(QPalette::Text));
        QCOMPARE(panel.defaultFonts.value(QStringLiteral("text")), widget->font());
        QCOMPARE(panel.defaultFonts.value(QStringLiteral("header")),
                 widget->horizontalHeader()->font());
    }
    for (const auto &role : {QStringLiteral("entryA"), QStringLiteral("entryB")}) {
        const AppearancePanel &panel = panels[role];
        const auto *call = panel.widget->findChild<QLineEdit *>(
            role == QLatin1String("entryA") ? QStringLiteral("callsignInputA")
                                          : QStringLiteral("callsignInputB"));
        QVERIFY(call != nullptr);
        QCOMPARE(panel.defaultFonts.value(QStringLiteral("callsign")), call->font());
        const auto *caption = panel.widget->findChild<QLabel *>(QStringLiteral("fieldCaption"));
        QVERIFY(caption != nullptr);
        QCOMPARE(panel.defaultFonts.value(QStringLiteral("caption")), caption->font());
    }
    const AppearancePanel &entry = panels[QStringLiteral("entryA")];
    QCOMPARE(entry.defaultFonts.value(QStringLiteral("receivedExchange")),
             exchangeEdit(QStringLiteral("serial"))->font());
    const auto *topStatus = m_window->findChild<QLabel *>(QStringLiteral("topStatus"));
    QVERIFY(topStatus != nullptr);
    QCOMPARE(panels[QStringLiteral("topStatus")].defaultColors.value(QStringLiteral("background")),
             topStatus->palette().color(QPalette::Window));
    const auto *summary = m_window->findChild<QTableWidget *>(QStringLiteral("summaryTable"));
    QVERIFY(summary != nullptr);
    const auto *total = summary->item(summary->rowCount() - 1, 0);
    QVERIFY(total != nullptr);
    QCOMPARE(panels[QStringLiteral("summary")].defaultColors.value(QStringLiteral("totalBackground")),
             total->background().color());
    QCOMPARE(panels[QStringLiteral("summary")].defaultColors.value(QStringLiteral("totalForeground")),
             total->foreground().color());
    QCOMPARE(QSettings().allKeys(), settingsBefore);
    QCOMPARE(m_window->styleSheet(), styleBefore);

    enterQso(QStringLiteral("W1AW"), QStringLiteral("599"), QStringLiteral("1"));
    QCOMPARE(table()->rowCount(), 1);
    callEdit()->setText(QStringLiteral("W1AW"));
    const auto *partial = m_window->findChild<QListWidget *>(QStringLiteral("checkPartial"));
    QVERIFY(partial != nullptr);
    const auto matches = partial->findItems(QStringLiteral("W1AW"), Qt::MatchExactly);
    QCOMPARE(matches.size(), 1);
    QCOMPARE(matches.first()->foreground().color(),
             panels[QStringLiteral("checkPartial")].defaultColors.value(QStringLiteral("dupeForeground")));
    QCOMPARE(matches.first()->font(),
             panels[QStringLiteral("checkPartial")].defaultFonts.value(QStringLiteral("exactMatch")));
    runWhenModalAppears([](QDialog *dialog) {
        auto *question = qobject_cast<QMessageBox *>(dialog);
        QVERIFY(question != nullptr);
        question->button(QMessageBox::Yes)->click();
    });
    QVERIFY(QMetaObject::invokeMethod(m_window.get(), "setSelectedQsoInvalid",
                                     Q_ARG(int, 0), Q_ARG(bool, true)));
    QCOMPARE(table()->item(0, 0)->foreground().color(),
             panels[QStringLiteral("recentQsos")].defaultColors.value(QStringLiteral("invalidForeground")));
    QCOMPARE(table()->item(0, 0)->font(),
             panels[QStringLiteral("recentQsos")].defaultFonts.value(QStringLiteral("invalid")));
}

void MainWindowUiTest::appearanceSettingsRoundTripAndReset()
{
    const auto &panels = m_window->appearancePanels();
    QMap<QString, AppearancePanel> registry;
    for (const AppearancePanel &panel : panels) {
        registry.insert(panel.id, panel);
    }
    QSettings settings(m_settingsDir.filePath(QStringLiteral("appearance-roundtrip.ini")),
                       QSettings::IniFormat);
    settings.setValue(QStringLiteral("ui/mainWindowStateV2"), QByteArray("layout"));
    settings.setValue(QStringLiteral("station/callsign"), QStringLiteral("SP9TEST"));
    AppearanceOverrides overrides;
    overrides[QStringLiteral("summary")].colors.insert(QStringLiteral("background"), Qt::black);
    overrides[QStringLiteral("summary")].fontPointSizes.insert(QStringLiteral("text"), 15);
    overrides[QStringLiteral("entryA")].fontPointSizes.insert(QStringLiteral("callsign"), 32);
    overrides[QStringLiteral("entryB")].fontPointSizes.insert(QStringLiteral("receivedExchange"), 8);
    const QColor night(12, 34, 56, 78);
    overrides[QStringLiteral("greyline")].colors.insert(QStringLiteral("night"), night);
    QString error;
    QVERIFY2(saveAppearanceSettings(settings, panels, overrides, error), qPrintable(error));
    QCOMPARE(settings.value(QStringLiteral("ui/appearance/entryA/callsignPointSize")).toInt(), 32);
    QCOMPARE(settings.value(QStringLiteral("ui/appearance/summary/fontPointSize")).toInt(), 15);
    QVERIFY(!settings.contains(QStringLiteral("ui/appearance/entryB/callsignPointSize")));
    QVERIFY(!settings.contains(QStringLiteral("ui/appearance/summary/foreground")));
    QCOMPARE(settings.value(QStringLiteral("ui/appearance/greyline/night")).toString(),
             night.name(QColor::HexArgb));

    QSettings reopened(settings.fileName(), QSettings::IniFormat);
    AppearanceOverrides loaded;
    QStringList diagnostics;
    QVERIFY2(loadAppearanceSettings(reopened, panels, loaded, diagnostics, error), qPrintable(error));
    QVERIFY(diagnostics.isEmpty());
    QVERIFY(loaded == overrides);
    reopened.setValue(QStringLiteral("ui/appearance/summary/fontPointSize"), QStringLiteral("15"));
    reopened.setValue(QStringLiteral("ui/appearance/greyline/night"), night);
    QVERIFY2(loadAppearanceSettings(reopened, panels, loaded, diagnostics, error), qPrintable(error));
    QVERIFY(diagnostics.isEmpty());
    QVERIFY(loaded == overrides);
    ResolvedPanelAppearance resolved;
    QVERIFY2(resolvePanelAppearance(registry[QStringLiteral("entryB")],
                                    loaded.value(QStringLiteral("entryB")), resolved, error),
             qPrintable(error));
    QFont expected = registry[QStringLiteral("entryB")].defaultFonts.value(QStringLiteral("receivedExchange"));
    expected.setPointSize(8);
    QCOMPARE(resolved.fonts.value(QStringLiteral("receivedExchange")), expected);
    QCOMPARE(resolved.fonts.value(QStringLiteral("callsign")),
             registry[QStringLiteral("entryB")].defaultFonts.value(QStringLiteral("callsign")));
    QCOMPARE(resolved.colors, registry[QStringLiteral("entryB")].defaultColors);
    QCOMPARE(m_window->findChild<QLineEdit *>(QStringLiteral("callsignInputA"))->font(),
             registry[QStringLiteral("entryA")].defaultFonts.value(QStringLiteral("callsign")));

    overrides[QStringLiteral("summary")].colors.remove(QStringLiteral("background"));
    overrides.remove(QStringLiteral("entryA"));
    QVERIFY2(saveAppearanceSettings(settings, panels, overrides, error), qPrintable(error));
    QVERIFY(!settings.contains(QStringLiteral("ui/appearance/summary/background")));
    QVERIFY(!settings.contains(QStringLiteral("ui/appearance/entryA/callsignPointSize")));
    QCOMPARE(settings.value(QStringLiteral("ui/appearance/entryB/receivedExchangePointSize")).toInt(), 8);
    QVERIFY2(resolvePanelAppearance(registry[QStringLiteral("summary")],
                                    overrides.value(QStringLiteral("summary")), resolved, error),
             qPrintable(error));
    QCOMPARE(resolved.colors, registry[QStringLiteral("summary")].defaultColors);
    QCOMPARE(resolved.fonts.value(QStringLiteral("text")).pointSize(), 15);
    overrides.clear();
    QVERIFY2(saveAppearanceSettings(settings, panels, overrides, error), qPrintable(error));
    QVERIFY2(loadAppearanceSettings(reopened, panels, loaded, diagnostics, error), qPrintable(error));
    QVERIFY(loaded.isEmpty());
    QVERIFY(diagnostics.isEmpty());
    QCOMPARE(settings.allKeys(),
             QStringList({QStringLiteral("station/callsign"), QStringLiteral("ui/mainWindowStateV2")}));
    QCOMPARE(settings.value(QStringLiteral("ui/mainWindowStateV2")).toByteArray(), QByteArray("layout"));
    QCOMPARE(settings.value(QStringLiteral("station/callsign")).toString(), QStringLiteral("SP9TEST"));
    QVERIFY2(resolvePanelAppearance(registry[QStringLiteral("entryA")], {}, resolved, error),
             qPrintable(error));
    QCOMPARE(resolved.fonts, registry[QStringLiteral("entryA")].defaultFonts);
}

void MainWindowUiTest::appearanceSettingsRejectsInvalidStoredValues_data()
{
    QTest::addColumn<QString>("key");
    QTest::addColumn<QVariant>("value");
    QTest::newRow("invalid-color") << QStringLiteral("summary/background") << QVariant("not-a-color");
    QTest::newRow("numeric-color") << QStringLiteral("summary/background") << QVariant(123);
    QTest::newRow("small-font") << QStringLiteral("summary/fontPointSize") << QVariant(7);
    QTest::newRow("large-font") << QStringLiteral("summary/fontPointSize") << QVariant(33);
    QTest::newRow("overflow-font") << QStringLiteral("summary/fontPointSize")
                                 << QVariant::fromValue<qlonglong>(4'294'967'312LL);
    QTest::newRow("boolean-font") << QStringLiteral("summary/fontPointSize") << QVariant(true);
    QTest::newRow("double-font") << QStringLiteral("summary/fontPointSize") << QVariant(12.0);
    QTest::newRow("fractional-font") << QStringLiteral("summary/fontPointSize") << QVariant("12.5");
    QTest::newRow("unknown-panel") << QStringLiteral("missing/background") << QVariant("#123456");
    QTest::newRow("unknown-color") << QStringLiteral("summary/missing") << QVariant("#123456");
    QTest::newRow("unknown-font") << QStringLiteral("summary/missingPointSize") << QVariant(12);
    QTest::newRow("nested-key") << QStringLiteral("summary/nested/background") << QVariant("#123456");
}

void MainWindowUiTest::appearanceSettingsRejectsInvalidStoredValues()
{
    QFETCH(QString, key);
    QFETCH(QVariant, value);
    QSettings settings(m_settingsDir.filePath(QStringLiteral("appearance-invalid.ini")),
                       QSettings::IniFormat);
    settings.clear();
    settings.setValue(QStringLiteral("ui/appearance/summary/foreground"), QStringLiteral("#123456"));
    const QString fullKey = QStringLiteral("ui/appearance/") + key;
    settings.setValue(fullKey, value);
    AppearanceOverrides loaded;
    QStringList diagnostics;
    QString error;
    QVERIFY2(loadAppearanceSettings(settings, m_window->appearancePanels(), loaded, diagnostics, error),
             qPrintable(error));
    QVERIFY(error.isEmpty());
    QCOMPARE(diagnostics.size(), 1);
    QVERIFY(diagnostics.first().contains(fullKey));
    AppearanceOverrides expected;
    expected[QStringLiteral("summary")].colors.insert(QStringLiteral("foreground"), QColor("#123456"));
    QVERIFY(loaded == expected);
    QCOMPARE(settings.value(fullKey), value);
    for (const AppearancePanel &panel : m_window->appearancePanels()) {
        if (panel.id == QLatin1String("summary")) {
            ResolvedPanelAppearance resolved;
            QVERIFY2(resolvePanelAppearance(panel, loaded.value(panel.id), resolved, error),
                     qPrintable(error));
            QCOMPARE(resolved.colors.value(QStringLiteral("background")),
                     panel.defaultColors.value(QStringLiteral("background")));
            QCOMPARE(resolved.fonts, panel.defaultFonts);
        }
    }
}

void MainWindowUiTest::appearanceSettingsRejectsInvalidOverrides()
{
    QSettings settings(m_settingsDir.filePath(QStringLiteral("appearance-validation.ini")),
                       QSettings::IniFormat);
    AppearanceOverrides saved;
    saved[QStringLiteral("summary")].colors.insert(QStringLiteral("foreground"), Qt::white);
    QString error;
    QVERIFY2(saveAppearanceSettings(settings, m_window->appearancePanels(), saved, error),
             qPrintable(error));
    const QStringList keys = settings.allKeys();
    QVector<AppearanceOverrides> invalidCases;
    auto invalid = saved;
    invalid[QStringLiteral("summary")].colors.insert(QStringLiteral("background"), QColor());
    invalidCases.append(invalid);
    invalid = saved;
    invalid[QStringLiteral("summary")].fontPointSizes.insert(QStringLiteral("text"), 33);
    invalidCases.append(invalid);
    invalid = saved;
    invalid[QStringLiteral("summary")].fontPointSizes.insert(QStringLiteral("missing"), 12);
    invalidCases.append(invalid);
    invalid = saved;
    invalid[QStringLiteral("missing")].colors.insert(QStringLiteral("background"), Qt::black);
    invalidCases.append(invalid);
    for (const auto &candidate : invalidCases) {
        QVERIFY(!saveAppearanceSettings(settings, m_window->appearancePanels(), candidate, error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(settings.allKeys(), keys);
        AppearanceOverrides loaded;
        QStringList diagnostics;
        QVERIFY2(loadAppearanceSettings(settings, m_window->appearancePanels(), loaded, diagnostics, error),
                 qPrintable(error));
        QVERIFY(loaded == saved);
        QVERIFY(diagnostics.isEmpty());
    }
    for (const AppearancePanel &panel : m_window->appearancePanels()) {
        if (panel.id == QLatin1String("summary")) {
            ResolvedPanelAppearance resolved{panel.defaultColors, panel.defaultFonts};
            QVERIFY(!resolvePanelAppearance(panel, invalidCases.first().value(panel.id), resolved, error));
            QVERIFY(!error.isEmpty());
            QCOMPARE(resolved.colors, panel.defaultColors);
            QCOMPARE(resolved.fonts, panel.defaultFonts);
        }
    }
}

void MainWindowUiTest::appearanceSettingsReportsStorageErrors()
{
    QFile blocker(m_settingsDir.filePath(QStringLiteral("appearance-blocker")));
    QVERIFY(blocker.open(QIODevice::WriteOnly));
    blocker.write("not a directory");
    blocker.close();
    QSettings unwritable(QDir(blocker.fileName()).filePath(QStringLiteral("settings.ini")),
                         QSettings::IniFormat);
    AppearanceOverrides overrides;
    overrides[QStringLiteral("summary")].fontPointSizes.insert(QStringLiteral("text"), 16);
    QString error;
    QVERIFY(!saveAppearanceSettings(unwritable, m_window->appearancePanels(), overrides, error));
    QVERIFY(!error.isEmpty());
    QVERIFY(unwritable.status() != QSettings::NoError);

    QFile malformed(m_settingsDir.filePath(QStringLiteral("appearance-malformed.ini")));
    QVERIFY(malformed.open(QIODevice::WriteOnly));
    malformed.write("[unterminated\nbackground=black\n");
    malformed.close();
    QSettings broken(malformed.fileName(), QSettings::IniFormat);
    QStringList diagnostics;
    const auto unchanged = overrides;
    QVERIFY(!loadAppearanceSettings(broken, m_window->appearancePanels(), overrides, diagnostics, error));
    QVERIFY(!error.isEmpty());
    QVERIFY(overrides == unchanged);
    QSettings nested(m_settingsDir.filePath(QStringLiteral("appearance-nested.ini")),
                     QSettings::IniFormat);
    nested.beginGroup(QStringLiteral("network"));
    QVERIFY(!saveAppearanceSettings(nested, m_window->appearancePanels(), overrides, error));
    QVERIFY(!error.isEmpty());
    QCOMPARE(nested.group(), QStringLiteral("network"));
    QVERIFY(nested.allKeys().isEmpty());
}

void MainWindowUiTest::appearancePreferencesLoadAndSurviveRebuilds()
{
    QFile master(m_dataDir.filePath(QStringLiteral("appearance-master.scp")));
    QVERIFY(master.open(QIODevice::WriteOnly));
    master.write("DL1NEW\n");
    master.close();
    QSettings settings;
    settings.setValue(QStringLiteral("supportData/masterCpyFiles"), QStringList{master.fileName()});
    AppearanceOverrides overrides;
    const QColor background(QStringLiteral("#19334D"));
    const QColor foreground(QStringLiteral("#F2E6D9"));
    for (const AppearancePanel &panel : m_window->appearancePanels()) {
        overrides[panel.id].colors.insert(QStringLiteral("background"), background);
        overrides[panel.id].colors.insert(QStringLiteral("foreground"), foreground);
        overrides[panel.id].fontPointSizes.insert(QStringLiteral("text"), 16);
    }
    overrides[QStringLiteral("entryA")].fontPointSizes.insert(QStringLiteral("callsign"), 24);
    overrides[QStringLiteral("entryA")].fontPointSizes.insert(QStringLiteral("sentExchange"), 20);
    overrides[QStringLiteral("entryA")].fontPointSizes.insert(QStringLiteral("receivedExchange"), 22);
    overrides[QStringLiteral("entryA")].fontPointSizes.insert(QStringLiteral("caption"), 12);
    overrides[QStringLiteral("entryB")].colors[QStringLiteral("background")] = QColor("#452050");
    overrides[QStringLiteral("entryB")].fontPointSizes.insert(QStringLiteral("callsign"), 20);
    QString error;
    QVERIFY2(saveAppearanceSettings(settings, m_window->appearancePanels(), overrides, error),
             qPrintable(error));
    m_window.reset();
    m_window = std::make_unique<MainWindow>(*m_repository);
    m_window->show();
    auto *selector = m_window->findChild<QComboBox *>(QStringLiteral("contestSelector"));
    QVERIFY(selector != nullptr);
    const int cqww = selector->findText(QStringLiteral("CQ WW"), Qt::MatchContains);
    QVERIFY(cqww >= 0);
    selector->setCurrentIndex(cqww);
    const int sprint = selector->findText(QStringLiteral("Serial Sprint"), Qt::MatchContains);
    QVERIFY(sprint >= 0);
    selector->setCurrentIndex(sprint);
    QCoreApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    for (const AppearancePanel &panel : m_window->appearancePanels()) {
        QCOMPARE(panel.widget->palette().color(QPalette::Window),
                 overrides.value(panel.id).colors.value(QStringLiteral("background")));
    }
    QCOMPARE(callEdit()->font().pointSize(), 24);
    QCOMPARE(m_window->findChild<QLineEdit *>(QStringLiteral("callsignInputB"))->font().pointSize(), 20);
    QCOMPARE(exchangeEdit(QStringLiteral("serial"))->font().pointSize(), 22);
    QCOMPARE(sentEdit(QStringLiteral("serial"))->font().pointSize(), 20);
    QCOMPARE(panelA()->findChild<QLabel *>(QStringLiteral("fieldCaption"))->font().pointSize(), 12);
    QCOMPARE(table()->font().pointSize(), 16);
    QVERIFY(table()->verticalHeader()->defaultSectionSize() >= QFontMetrics(table()->font()).height());
    QCOMPARE(table()->horizontalHeader()->palette().color(QPalette::Window), background);
    QCOMPARE(m_window->findChild<QLabel *>(QStringLiteral("rateText"))->font().pointSize(), 16);

    callEdit()->setText(QStringLiteral("DL1"));
    auto *partial = m_window->findChild<QListWidget *>(QStringLiteral("checkPartial"));
    QVERIFY(partial != nullptr);
    const auto newCalls = partial->findItems(QStringLiteral("DL1NEW"), Qt::MatchExactly);
    QCOMPARE(newCalls.size(), 1);
    QCOMPARE(newCalls.first()->foreground().color(), foreground);
    QCOMPARE(newCalls.first()->font().pointSize(), 16);
    QVERIFY(!newCalls.first()->font().bold());

    auto *band = m_window->findChild<QComboBox *>(QStringLiteral("bandSelectorA"));
    band->setCurrentText(QStringLiteral("40m"));
    enterQso(QStringLiteral("DL1LOG"), QStringLiteral("599"), QStringLiteral("1"));
    QCOMPARE(table()->rowCount(), 1);
    QCOMPARE(table()->item(0, 0)->foreground().color(), foreground);
    QCOMPARE(table()->font().pointSize(), 16);
    callEdit()->setText(QStringLiteral("DL1LOG"));
    const auto dupes = partial->findItems(QStringLiteral("DL1LOG"), Qt::MatchExactly);
    QCOMPARE(dupes.size(), 1);
    QCOMPARE(dupes.first()->foreground().color(), QColor(QStringLiteral("#FF4040")));
    QCOMPARE(dupes.first()->font().pointSize(), 16);
    QVERIFY(dupes.first()->font().bold());

    DxClusterStatus connected;
    connected.state = ConnectionState::Connected;
    QVERIFY(QMetaObject::invokeMethod(m_window.get(), "updateDxClusterStatus",
                                     Q_ARG(logger::DxClusterStatus, connected)));
    Spot spot;
    spot.callsign = QStringLiteral("DL1SPOT");
    spot.band = QStringLiteral("40m");
    spot.mode = QStringLiteral("CW");
    spot.frequencyHz = 7'030'000;
    spot.timestampUtc = QDateTime::currentDateTimeUtc();
    spot.spotter = QStringLiteral("K1ABC");
    spot.comment = QStringLiteral("CQ TEST");
    spot.source = QStringLiteral("test");
    QVERIFY(QMetaObject::invokeMethod(m_window.get(), "receiveSpot", Q_ARG(logger::Spot, spot)));
    auto *cluster = m_window->findChild<QTableWidget *>(QStringLiteral("clusterLog"));
    QVERIFY2(cluster->rowCount() == 1, qPrintable(m_window->statusBar()->currentMessage()));
    auto *bandmap = m_window->findChild<QTableWidget *>(QStringLiteral("dxBandmap"));
    auto *bandFilter = m_window->findChild<QComboBox *>(QStringLiteral("bandmapBandFilter"));
    bandFilter->setCurrentIndex(bandFilter->findData(QStringLiteral("40m")));
    m_window->findChild<QCheckBox *>(QStringLiteral("bandmapNewMultiplierFilter"))->setChecked(false);
    QTRY_COMPARE(bandmap->rowCount(), 1);
    QCOMPARE(bandmap->item(0, 1)->foreground().color(), foreground);
    QCOMPARE(bandmap->item(0, 0)->foreground().color(), foreground);
    QCOMPARE(bandmap->item(0, 1)->font().pointSize(), 16);
    QCOMPARE(cluster->rowCount(), 1);
    QCOMPARE(cluster->item(0, 0)->foreground().color(), foreground);
    QCOMPARE(cluster->item(0, 2)->foreground().color(), QColor(Qt::yellow));
    band->setCurrentText(QStringLiteral("20m"));
    band->setCurrentText(QStringLiteral("40m"));
    QCOMPARE(bandmap->item(0, 1)->foreground().color(), foreground);
    auto *summary = m_window->findChild<QTableWidget *>(QStringLiteral("summaryTable"));
    QCOMPARE(summary->font().pointSize(), 16);
    QCOMPARE(summary->item(summary->rowCount() - 1, 0)->foreground().color(), QColor(Qt::black));
    const auto *needed = m_window->findChild<QTableWidget *>(QStringLiteral("neededSummary"));
    QVERIFY(needed->rowCount() > 0);
    QCOMPARE(needed->item(0, 0)->foreground().color(), foreground);
    auto *dock = m_window->findChild<QDockWidget *>(QStringLiteral("summaryDock"));
    dock->setFloating(true);
    QCoreApplication::processEvents();
    QCOMPARE(summary->palette().color(QPalette::Base), background);
    dock->setFloating(false);
}

void MainWindowUiTest::appearanceCanBeAppliedAndResetWithoutReloadingData()
{
    enterQso(QStringLiteral("W1AW"), QStringLiteral("599"), QStringLiteral("1"));
    table()->setCurrentCell(0, 5);
    auto *item = table()->item(0, 5);
    callEdit()->setText(QStringLiteral("SP9DRAFT"));
    callEdit()->setFocus();
    callEdit()->setCursorPosition(3);
    const QStringList settingsBefore = QSettings().allKeys();
    const QString scoreBefore = m_window->findChild<QLabel *>(QStringLiteral("finalScore"))->text();
    const QFont fontBefore = callEdit()->font();
    AppearanceOverrides overrides;
    overrides[QStringLiteral("recentQsos")].colors.insert(QStringLiteral("foreground"), QColor("#AABBCC"));
    overrides[QStringLiteral("recentQsos")].fontPointSizes.insert(QStringLiteral("text"), 20);
    overrides[QStringLiteral("entryA")].fontPointSizes.insert(QStringLiteral("callsign"), 28);
    overrides[QStringLiteral("summary")].colors.insert(QStringLiteral("totalBackground"), QColor("#123456"));
    overrides[QStringLiteral("summary")].colors.insert(QStringLiteral("resultForeground"), QColor("#ABCDEF"));
    overrides[QStringLiteral("checkCall")].colors.insert(QStringLiteral("currentBackground"), QColor("#426284"));
    overrides[QStringLiteral("cwInput")].colors.insert(QStringLiteral("errorForeground"), QColor("#FF8844"));
    QString error;
    QVERIFY2(m_window->applyAppearanceOverrides(overrides, error), qPrintable(error));
    QCOMPARE(table()->item(0, 5), item);
    QCOMPARE(table()->currentItem(), item);
    QCOMPARE(item->foreground().color(), QColor("#AABBCC"));
    QCOMPARE(table()->font().pointSize(), 20);
    QCOMPARE(callEdit()->font().pointSize(), 28);
    QCOMPARE(callEdit()->text(), QStringLiteral("SP9DRAFT"));
    QCOMPARE(callEdit()->cursorPosition(), 3);
    QCOMPARE(m_window->findChild<QLabel *>(QStringLiteral("finalScore"))->text(), scoreBefore);
    const auto *summary = m_window->findChild<QTableWidget *>(QStringLiteral("summaryTable"));
    QCOMPARE(summary->item(summary->rowCount() - 1, 0)->background().color(), QColor("#123456"));
    CwKeyerStatus cw;
    cw.state = ConnectionState::Error;
    cw.error = QStringLiteral("test keyer error");
    QVERIFY(QMetaObject::invokeMethod(m_window.get(), "updateCwStatus", Q_ARG(logger::CwKeyerStatus, cw)));
    const auto *cwStatus = m_window->findChild<QLabel *>(QStringLiteral("cwKeyerStatus"));
    QCOMPARE(cwStatus->palette().color(QPalette::WindowText), QColor("#FF8844"));
    const QString style = panelA()->styleSheet();
    auto invalid = overrides;
    invalid[QStringLiteral("entryA")].fontPointSizes[QStringLiteral("callsign")] = 0;
    QVERIFY(!m_window->applyAppearanceOverrides(invalid, error));
    QVERIFY(!error.isEmpty());
    QCOMPARE(panelA()->styleSheet(), style);
    QCOMPARE(callEdit()->font().pointSize(), 28);
    QVERIFY2(m_window->applyAppearanceOverrides({}, error), qPrintable(error));
    QCOMPARE(callEdit()->font(), fontBefore);
    QCOMPARE(item, table()->item(0, 5));
    QCOMPARE(item->foreground().color(), QColor(Qt::black));
    QCOMPARE(callEdit()->text(), QStringLiteral("SP9DRAFT"));
    QCOMPARE(summary->item(summary->rowCount() - 1, 0)->background().color(), QColor("#C0C0C0"));
    QCOMPARE(cwStatus->palette().color(QPalette::WindowText), QColor("#C62828"));
    QCOMPARE(QSettings().allKeys(), settingsBefore);
    for (const AppearancePanel &panel : m_window->appearancePanels()) {
        QVERIFY(panel.widget->styleSheet().isEmpty());
    }
}

void MainWindowUiTest::appearanceColorsReachCustomPainters()
{
    enterQso(QStringLiteral("W1AW"), QStringLiteral("599"), QStringLiteral("1"));
    AppearanceOverrides overrides;
    const QColor background(QStringLiteral("#192837"));
    overrides[QStringLiteral("rate")].colors.insert(QStringLiteral("background"), background);
    overrides[QStringLiteral("greyline")].colors.insert(QStringLiteral("background"), background);
    overrides[QStringLiteral("bandmapB")].colors.insert(QStringLiteral("background"), background);
    overrides[QStringLiteral("bandmapB")].fontPointSizes.insert(QStringLiteral("text"), 18);
    for (const QString &panel : {QStringLiteral("rate"), QStringLiteral("greyline"),
                                  QStringLiteral("bandmapB")}) {
        overrides[panel].colors.insert(QStringLiteral("foreground"), Qt::white);
    }
    overrides[QStringLiteral("greyline")].colors.insert(QStringLiteral("ocean"), QColor("#115599"));
    overrides[QStringLiteral("greyline")].colors.insert(QStringLiteral("land"), QColor("#88AA22"));
    overrides[QStringLiteral("rate")].colors.insert(QStringLiteral("chartBar"), QColor("#CC66AA"));
    QString error;
    QVERIFY2(m_window->applyAppearanceOverrides(overrides, error), qPrintable(error));
    auto *axisToggle = m_window->findChild<QCheckBox *>(QStringLiteral("bandmapViewSelector"));
    axisToggle->setChecked(true);
    for (const auto &name : {QStringLiteral("ratePaceChart"), QStringLiteral("greylineMap"),
                              QStringLiteral("dxBandmapFrequencyAxis")}) {
        QWidget *widget = m_window->findChild<QWidget *>(name);
        QVERIFY(widget != nullptr);
        widget->resize(300, 200);
        QImage image(widget->size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        widget->render(&image);
        QCOMPARE(image.pixelColor(1, 1), background);
        if (name == QLatin1String("greylineMap")) {
            QVERIFY(countColorPixels(image, QColor("#115599"), image.rect()) > 0);
            QVERIFY(countColorPixels(image, QColor("#88AA22"), image.rect()) > 0);
        } else if (name == QLatin1String("ratePaceChart")) {
            QVERIFY(countColorPixels(image, QColor("#CC66AA"), image.rect()) > 0);
        }
    }
    QCOMPARE(m_window->findChild<QWidget *>(QStringLiteral("dxBandmapFrequencyAxis"))->font().pointSize(), 18);
    QVERIFY2(m_window->applyAppearanceOverrides({}, error), qPrintable(error));
}

void MainWindowUiTest::appearanceStartupReportsInvalidSettings()
{
    QSettings settings;
    settings.setValue(QStringLiteral("ui/appearance/summary/background"), QStringLiteral("#123456"));
    settings.setValue(QStringLiteral("ui/appearance/summary/fontPointSize"), 0);
    settings.sync();
    QTest::ignoreMessage(QtWarningMsg,
        "Appearance settings: Invalid appearance setting: ui/appearance/summary/fontPointSize.");
    m_window.reset();
    m_window = std::make_unique<MainWindow>(*m_repository);
    m_window->show();
    QCoreApplication::processEvents();
    auto *summary = m_window->findChild<QTableWidget *>(QStringLiteral("summaryTable"));
    QCOMPARE(summary->palette().color(QPalette::Base), QColor("#123456"));
    QCOMPARE(summary->font().pointSize(), 10);
    QVERIFY(m_window->statusBar()->currentMessage().contains(QStringLiteral("fontPointSize")));
    QCOMPARE(settings.value(QStringLiteral("ui/appearance/summary/fontPointSize")).toInt(), 0);
}

void MainWindowUiTest::appearanceRolesAreApplicableAndTranslated()
{
    AppearanceColorRole background;
    for (const auto &panel : m_window->appearancePanels()) {
        QSet<QString> ids;
        for (const auto &role : panel.colorRoles()) {
            QVERIFY(panel.defaultColors.contains(role.id));
            QVERIFY(!ids.contains(role.id));
            ids.insert(role.id);
            QCOMPARE(role.advanced, role.id != QLatin1String("background")
                                       && role.id != QLatin1String("foreground"));
            if (role.id == QLatin1String("background")) {
                background = role;
            }
            if (panel.id == QLatin1String("checkCall") && role.id == QLatin1String("workedForeground")) {
                QCOMPARE(role.displayName(), QStringLiteral("New multiplier text"));
            }
        }
        QCOMPARE(ids.size(), panel.defaultColors.size());
    }
    QCOMPARE(background.displayName(), QStringLiteral("Background"));
    m_window->findChild<QAction *>(QStringLiteral("languagePolishAction"))->trigger();
    QCOMPARE(background.displayName(), QStringLiteral("Tło"));
    QCOMPARE(background.id, QStringLiteral("background"));
    m_window->findChild<QAction *>(QStringLiteral("languageEnglishAction"))->trigger();
}

void MainWindowUiTest::appearanceContrastRatio_data()
{
    QTest::addColumn<QColor>("foreground");
    QTest::addColumn<QColor>("background");
    QTest::addColumn<QColor>("backdrop");
    QTest::addColumn<double>("expected");
    QTest::newRow("black-white") << QColor(Qt::black) << QColor(Qt::white) << QColor(Qt::black) << 21.0;
    QTest::newRow("identical") << QColor(Qt::black) << QColor(Qt::black) << QColor(Qt::white) << 1.0;
    QTest::newRow("above-threshold") << QColor("#767676") << QColor(Qt::white) << QColor(Qt::white) << 4.542225;
    QTest::newRow("below-threshold") << QColor("#777777") << QColor(Qt::white) << QColor(Qt::white) << 4.478089;
    QTest::newRow("transparent-text") << QColor(0, 0, 0, 0) << QColor(Qt::white) << QColor(Qt::black) << 1.0;
    QTest::newRow("translucent-text") << QColor(0, 0, 0, 128) << QColor(Qt::white) << QColor(Qt::white) << 4.004107;
    QTest::newRow("transparent-background") << QColor(Qt::white) << QColor(255, 255, 255, 0) << QColor(Qt::black) << 21.0;
    QTest::newRow("translucent-background") << QColor(Qt::black) << QColor(255, 255, 255, 128) << QColor(Qt::black) << 5.317210;
}

void MainWindowUiTest::appearanceContrastRatio()
{
    QFETCH(QColor, foreground);
    QFETCH(QColor, background);
    QFETCH(QColor, backdrop);
    QFETCH(double, expected);
    QVERIFY(qAbs(logger::appearanceContrastRatio(foreground, background, backdrop) - expected) < 0.001);
}

void MainWindowUiTest::appearanceContrastWarningsDoNotRejectSettings()
{
    AppearanceOverrides overrides;
    overrides[QStringLiteral("summary")].colors = {
        {QStringLiteral("background"), Qt::white},
        {QStringLiteral("foreground"), QColor("#777777")}
    };
    QString error;
    QVERIFY2(m_window->applyAppearanceOverrides(overrides, error), qPrintable(error));
    QVERIFY(error.isEmpty());
    QCOMPARE(m_window->appearanceWarnings().size(), 1);
    QVERIFY(m_window->appearanceWarnings().first().contains(QStringLiteral("4.48:1")));
    QCoreApplication::processEvents();
    QVERIFY(m_window->statusBar()->currentMessage().contains(QStringLiteral("4.48:1")));
    QSettings settings;
    QVERIFY2(saveAppearanceSettings(settings, m_window->appearancePanels(), overrides, error), qPrintable(error));
    m_window.reset();
    m_window = std::make_unique<MainWindow>(*m_repository);
    QCoreApplication::processEvents();
    QCOMPARE(m_window->appearanceWarnings().size(), 1);
    QVERIFY(m_window->statusBar()->currentMessage().contains(QStringLiteral("4.48:1")));

    overrides[QStringLiteral("summary")].colors[QStringLiteral("foreground")] = QColor("#767676");
    QVERIFY2(m_window->applyAppearanceOverrides(overrides, error), qPrintable(error));
    QVERIFY(m_window->appearanceWarnings().isEmpty());
    QVERIFY(!m_window->statusBar()->currentMessage().contains(QStringLiteral("Appearance contrast")));
    overrides[QStringLiteral("summary")].colors[QStringLiteral("foreground")] = QColor("#777777");
    QVERIFY(m_window->applyAppearanceOverrides(overrides, error));
    QVERIFY(m_window->applyAppearanceOverrides({}, error));
    QCoreApplication::processEvents();
    QVERIFY(m_window->appearanceWarnings().isEmpty());
    QVERIFY(!m_window->statusBar()->currentMessage().contains(QStringLiteral("Appearance contrast")));
    overrides.clear();
    overrides[QStringLiteral("entryA")].colors = {
        {QStringLiteral("inputForeground"), Qt::white},
        {QStringLiteral("inputBackground"), Qt::white},
        {QStringLiteral("focusBackground"), Qt::white},
        {QStringLiteral("sentForeground"), Qt::white}
    };
    QVERIFY(m_window->applyAppearanceOverrides(overrides, error));
    QCOMPARE(m_window->appearanceWarnings().size(), 3);
    overrides[QStringLiteral("entryA")].colors = {
        {QStringLiteral("background"), Qt::black},
        {QStringLiteral("foreground"), Qt::white},
        {QStringLiteral("inputForeground"), Qt::white},
        {QStringLiteral("inputBackground"), Qt::transparent},
        {QStringLiteral("focusBackground"), Qt::black}
    };
    QVERIFY(m_window->applyAppearanceOverrides(overrides, error));
    QVERIFY(m_window->appearanceWarnings().isEmpty());
    QVERIFY(m_window->applyAppearanceOverrides({}, error));
}

void MainWindowUiTest::appearanceSemanticStatesAndSelection()
{
    enterQso(QStringLiteral("W1AW"), QStringLiteral("599"), QStringLiteral("1"));
    callEdit()->setText(QStringLiteral("W1AW"));
    AppearanceOverrides overrides;
    overrides[QStringLiteral("entryA")].colors = {
        {QStringLiteral("dupeForeground"), QColor("#FFEECC")},
        {QStringLiteral("dupeBackground"), QColor("#442244")},
        {QStringLiteral("multiplierForeground"), QColor("#AADDFF")},
        {QStringLiteral("multiplierBackground"), QColor("#002244")},
        {QStringLiteral("workedBandForeground"), QColor("#00FF66")}
    };
    overrides[QStringLiteral("checkPartial")].colors = {
        {QStringLiteral("dupeForeground"), QColor("#E080FF")},
        {QStringLiteral("workedForeground"), QColor("#006622")}
    };
    overrides[QStringLiteral("recentQsos")].colors = {
        {QStringLiteral("invalidForeground"), QColor("#7926AB")},
        {QStringLiteral("selectionForeground"), QColor("#FFEECC")},
        {QStringLiteral("selectionBackground"), QColor("#223344")}
    };
    overrides[QStringLiteral("recentQsos")].fontPointSizes.insert(QStringLiteral("text"), 20);
    overrides[QStringLiteral("bandmapB")].colors = {
        {QStringLiteral("workedForeground"), QColor("#007755")},
        {QStringLiteral("multiplierForeground"), QColor("#AA2266")}
    };
    overrides[QStringLiteral("cluster")].colors = {
        {QStringLiteral("callsignForeground"), QColor("#99FF22")},
        {QStringLiteral("selectionForeground"), QColor("#FFEEDD")},
        {QStringLiteral("selectionBackground"), QColor("#333344")}
    };
    overrides[QStringLiteral("summary")].colors = {
        {QStringLiteral("currentBackground"), QColor("#335577")},
        {QStringLiteral("currentForeground"), QColor("#FFDD99")},
        {QStringLiteral("totalBackground"), QColor("#334455")},
        {QStringLiteral("totalForeground"), QColor("#CCEEFF")},
        {QStringLiteral("resultForeground"), QColor("#113399")}
    };
    QString error;
    QVERIFY2(m_window->applyAppearanceOverrides(overrides, error), qPrintable(error));
    auto *badge = panelA()->findChild<QLabel *>(QStringLiteral("dupeBadge"));
    QVERIFY(badge != nullptr);
    QCOMPARE(badge->text(), QStringLiteral("DUPE"));
    QCOMPARE(badge->palette().color(QPalette::WindowText), QColor("#FFEECC"));
    QCOMPARE(badge->palette().color(QPalette::Window), QColor("#442244"));
    QCoreApplication::processEvents();
    auto *workedBands = panelA()->findChild<QLabel *>(QStringLiteral("workedBands"));
    QImage workedImage(workedBands->size(), QImage::Format_ARGB32_Premultiplied);
    workedImage.fill(Qt::transparent);
    workedBands->render(&workedImage);
    QVERIFY2(countColorPixels(workedImage, QColor("#00FF66"), workedImage.rect()) > 0,
             qPrintable(workedBands->text()));
    auto *partial = m_window->findChild<QListWidget *>(QStringLiteral("checkPartial"));
    const auto duplicate = partial->findItems(QStringLiteral("W1AW"), Qt::MatchExactly);
    QCOMPARE(duplicate.size(), 1);
    QCOMPARE(duplicate.first()->foreground().color(), QColor("#E080FF"));
    runWhenModalAppears([](QDialog *dialog) {
        auto *question = qobject_cast<QMessageBox *>(dialog);
        QVERIFY(question != nullptr);
        question->button(QMessageBox::Yes)->click();
    });
    QVERIFY(QMetaObject::invokeMethod(m_window.get(), "setSelectedQsoInvalid",
                                     Q_ARG(int, 0), Q_ARG(bool, true)));
    auto *invalid = table()->item(0, 5);
    QCOMPARE(invalid->foreground().color(), QColor("#7926AB"));
    QVERIFY(invalid->font().strikeOut());
    table()->setCurrentCell(0, 5);
    table()->scrollToItem(invalid);
    for (QWidget *focus : {static_cast<QWidget *>(table()), static_cast<QWidget *>(callEdit())}) {
        focus->setFocus();
        QCoreApplication::processEvents();
        const QRect cell = table()->visualItemRect(invalid);
        QVERIFY(cell.isValid());
        QImage image(table()->viewport()->size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        table()->viewport()->render(&image);
        QCOMPARE(image.pixelColor(cell.topLeft() + QPoint(2, 2)), QColor("#223344"));
        QVERIFY(countColorPixels(image, QColor("#FFEECC"), cell) > 0);
        QCOMPARE(invalid->foreground().color(), QColor("#7926AB"));
        QVERIFY(invalid->font().strikeOut());
    }

    callEdit()->setText(QStringLiteral("DL1NEW"));
    QCOMPARE(badge->text(), QStringLiteral("NEW MULT"));
    QCOMPARE(badge->palette().color(QPalette::WindowText), QColor("#AADDFF"));
    QCOMPARE(badge->palette().color(QPalette::Window), QColor("#002244"));
    enterQso(QStringLiteral("DL1NEW"), QStringLiteral("599"), QStringLiteral("2"));
    m_window->findChild<QComboBox *>(QStringLiteral("bandSelectorA"))->setCurrentText(QStringLiteral("20m"));
    callEdit()->setText(QStringLiteral("DL1NEW"));
    const auto otherBand = partial->findItems(QStringLiteral("DL1NEW"), Qt::MatchExactly);
    QCOMPARE(otherBand.size(), 1);
    QCOMPARE(otherBand.first()->foreground().color(), QColor("#006622"));
    auto *summary = m_window->findChild<QTableWidget *>(QStringLiteral("summaryTable"));
    const auto current = summary->findItems(QStringLiteral("20m"), Qt::MatchExactly);
    QCOMPARE(current.size(), 1);
    QCOMPARE(current.first()->background().color(), QColor("#335577"));
    QCOMPARE(current.first()->foreground().color(), QColor("#FFDD99"));
    QCOMPARE(summary->item(summary->rowCount() - 1, 0)->background().color(), QColor("#334455"));
    QCOMPARE(summary->item(summary->rowCount() - 1, 0)->foreground().color(), QColor("#CCEEFF"));
    QCOMPARE(m_window->findChild<QLabel *>(QStringLiteral("finalScore"))->palette().color(QPalette::WindowText), QColor("#113399"));

    DxClusterStatus connected;
    connected.state = ConnectionState::Connected;
    QVERIFY(QMetaObject::invokeMethod(m_window.get(), "updateDxClusterStatus",
                                     Q_ARG(logger::DxClusterStatus, connected)));
    auto *filter = m_window->findChild<QComboBox *>(QStringLiteral("bandmapBandFilter"));
    filter->setCurrentIndex(filter->findData(QString()));
    m_window->findChild<QCheckBox *>(QStringLiteral("hideWorkedSpots"))->setChecked(false);
    for (const QString &call : {QStringLiteral("DL1NEW"), QStringLiteral("K2NEW")}) {
        Spot spot;
        spot.callsign = call;
        spot.band = QStringLiteral("40m");
        spot.mode = QStringLiteral("CW");
        spot.frequencyHz = 7'030'000;
        spot.timestampUtc = QDateTime::currentDateTimeUtc();
        spot.spotter = QStringLiteral("K1ABC");
        spot.comment = QStringLiteral("CQ TEST");
        spot.source = QStringLiteral("test");
        QVERIFY(QMetaObject::invokeMethod(m_window.get(), "receiveSpot", Q_ARG(logger::Spot, spot)));
    }
    auto *bandmap = m_window->findChild<QTableWidget *>(QStringLiteral("dxBandmap"));
    QTRY_COMPARE(bandmap->rowCount(), 2);
    const auto worked = bandmap->findItems(QStringLiteral("DL1NEW"), Qt::MatchExactly);
    const auto multiplier = bandmap->findItems(QStringLiteral("K2NEW"), Qt::MatchExactly);
    QCOMPARE(worked.size(), 1);
    QCOMPARE(multiplier.size(), 1);
    QCOMPARE(worked.first()->foreground().color(), QColor("#007755"));
    QVERIFY(worked.first()->font().italic());
    QCOMPARE(multiplier.first()->foreground().color(), QColor("#AA2266"));
    auto *cluster = m_window->findChild<QTableWidget *>(QStringLiteral("clusterLog"));
    QCOMPARE(cluster->item(0, 2)->foreground().color(), QColor("#99FF22"));
    cluster->setCurrentCell(0, 2);
    cluster->scrollToItem(cluster->item(0, 2));
    QCoreApplication::processEvents();
    const QRect clusterCell = cluster->visualItemRect(cluster->item(0, 2));
    QImage clusterImage(cluster->viewport()->size(), QImage::Format_ARGB32_Premultiplied);
    clusterImage.fill(Qt::transparent);
    cluster->viewport()->render(&clusterImage);
    QCOMPARE(clusterImage.pixelColor(clusterCell.topLeft() + QPoint(2, 2)), QColor("#333344"));
    // Antialiasing can blend even the most opaque glyph pixels with the background.
    QVERIFY(countColorPixels(clusterImage, QColor("#FFEEDD"), clusterCell, 16) > 0);
    QCOMPARE(countColorPixels(clusterImage, QColor("#99FF22"), clusterCell, 16), 0);
    QVERIFY2(m_window->applyAppearanceOverrides({}, error), qPrintable(error));
    const auto resetInvalid = table()->findItems(QStringLiteral("W1AW"), Qt::MatchExactly);
    QCOMPARE(resetInvalid.size(), 1);
    QVERIFY(resetInvalid.first()->font().strikeOut());
}

void MainWindowUiTest::appearanceEditorPreviewAndCancel_data()
{
    QTest::addColumn<QString>("closeMethod");
    QTest::newRow("cancel") << QStringLiteral("cancel");
    QTest::newRow("escape") << QStringLiteral("escape");
    QTest::newRow("close") << QStringLiteral("close");
    QTest::newRow("main-window") << QStringLiteral("main-window");
}

void MainWindowUiTest::appearanceEditorPreviewAndCancel()
{
    QFETCH(QString, closeMethod);
    const QFont original = callEdit()->font();
    const auto settingsBefore = QSettings().allKeys();
    auto *dialog = appearanceEditor(QStringLiteral("entryA"));
    QVERIFY(dialog != nullptr);
    QVERIFY(!dialog->isModal());
    dialog->findChild<QSpinBox *>(QStringLiteral("appearanceFont_callsign"))->setValue(26);
    dialog->findChild<QLineEdit *>(QStringLiteral("appearanceColor_background"))->setText(QStringLiteral("#19334D"));
    QCOMPARE(callEdit()->font().pointSize(), 26);
    QCOMPARE(m_window->findChild<QLineEdit *>(QStringLiteral("callsignInputB"))->font(), original);
    dialog->selectPanel(QStringLiteral("summary"));
    dialog->findChild<QSpinBox *>(QStringLiteral("appearanceFont_text"))->setValue(18);
    QVERIFY(!QSettings().contains(QStringLiteral("ui/appearance/entryA/callsignPointSize")));
    QVERIFY(!QSettings().contains(QStringLiteral("ui/appearance/summary/fontPointSize")));
    dialog->selectPanel(QStringLiteral("entryA"));
    QCOMPARE(dialog->findChild<QSpinBox *>(QStringLiteral("appearanceFont_callsign"))->value(), 26);
    enterQso(QStringLiteral("DL1NEW"), QStringLiteral("599"), QStringLiteral("12"));
    QCOMPARE(table()->rowCount(), 1);
    QCOMPARE(callEdit()->font().pointSize(), 26);
    QCOMPARE(m_window->findChild<QTableWidget *>(QStringLiteral("summaryTable"))->font().pointSize(), 18);
    callEdit()->setText(QStringLiteral("SP9DRAFT"));
    callEdit()->setCursorPosition(3);
    if (closeMethod == QLatin1String("cancel")) {
        dialog->findChild<QDialogButtonBox *>(QStringLiteral("appearanceButtons"))
            ->button(QDialogButtonBox::Cancel)->click();
    } else if (closeMethod == QLatin1String("escape")) {
        QTest::keyClick(dialog, Qt::Key_Escape);
    } else if (closeMethod == QLatin1String("main-window")) {
        QVERIFY(m_window->close());
    } else {
        QVERIFY(dialog->close());
    }
    QVERIFY(!dialog->isVisible());
    QCOMPARE(callEdit()->font(), original);
    QCOMPARE(callEdit()->text(), QStringLiteral("SP9DRAFT"));
    QCOMPARE(callEdit()->cursorPosition(), 3);
    QCOMPARE(table()->rowCount(), 1);
    QVERIFY(m_window->appearanceOverrides().isEmpty());
    QSettings settings;
    settings.beginGroup(QStringLiteral("ui/appearance"));
    QVERIFY(settings.allKeys().isEmpty());
    for (const QString &key : settingsBefore) {
        QVERIFY(QSettings().contains(key));
    }
}

void MainWindowUiTest::appearanceEditorApplyResetAndAccept()
{
    const QFont original = callEdit()->font();
    auto *dock = m_window->findChild<QDockWidget *>(QStringLiteral("summaryDock"));
    dock->setFloating(true);
    const auto dockArea = m_window->dockWidgetArea(dock);
    auto *dialog = appearanceEditor(QStringLiteral("entryA"));
    QVERIFY(dialog != nullptr);
    dialog->findChild<QSpinBox *>(QStringLiteral("appearanceFont_callsign"))->setValue(24);
    dialog->findChild<QLineEdit *>(QStringLiteral("appearanceColor_background"))->setText(QStringLiteral("#19334D"));
    dialog->selectPanel(QStringLiteral("entryB"));
    dialog->findChild<QSpinBox *>(QStringLiteral("appearanceFont_callsign"))->setValue(20);
    auto *buttons = dialog->findChild<QDialogButtonBox *>(QStringLiteral("appearanceButtons"));
    buttons->button(QDialogButtonBox::Apply)->click();
    QVERIFY(dialog->isVisible());
    QCOMPARE(QSettings().value(QStringLiteral("ui/appearance/entryA/callsignPointSize")).toInt(), 24);
    QCOMPARE(QSettings().value(QStringLiteral("ui/appearance/entryB/callsignPointSize")).toInt(), 20);
    dialog->selectPanel(QStringLiteral("entryA"));
    dialog->findChild<QSpinBox *>(QStringLiteral("appearanceFont_callsign"))->setValue(28);
    dialog->selectPanel(QStringLiteral("summary"));
    dialog->findChild<QSpinBox *>(QStringLiteral("appearanceFont_text"))->setValue(19);
    dialog->findChild<QPushButton *>(QStringLiteral("appearanceResetPanel"))->click();
    QVERIFY(!m_window->appearanceOverrides().contains(QStringLiteral("summary")));
    QCOMPARE(callEdit()->font().pointSize(), 28);
    dialog->findChild<QPushButton *>(QStringLiteral("appearanceResetAll"))->click();
    QCOMPARE(callEdit()->font(), original);
    QVERIFY(dock->isFloating());
    QCOMPARE(QSettings().value(QStringLiteral("ui/appearance/entryA/callsignPointSize")).toInt(), 24);
    buttons->button(QDialogButtonBox::Cancel)->click();
    QCOMPARE(callEdit()->font().pointSize(), 24);
    QCOMPARE(m_window->findChild<QLineEdit *>(QStringLiteral("callsignInputB"))->font().pointSize(), 20);

    dialog = appearanceEditor(QStringLiteral("entryA"));
    dialog->findChild<QPushButton *>(QStringLiteral("appearanceResetFont_callsign"))->click();
    QCOMPARE(callEdit()->font(), original);
    QVERIFY(m_window->appearanceOverrides().value(QStringLiteral("entryA")).colors.contains(QStringLiteral("background")));
    dialog->accept();
    QVERIFY(!dialog->isVisible());
    QVERIFY(!QSettings().contains(QStringLiteral("ui/appearance/entryA/callsignPointSize")));
    QVERIFY(m_window->close());
    m_window.reset();
    m_window = std::make_unique<MainWindow>(*m_repository);
    QCOMPARE(callEdit()->font(), original);
    QCOMPARE(m_window->findChild<QLineEdit *>(QStringLiteral("callsignInputB"))->font().pointSize(), 20);
    QVERIFY(m_window->findChild<QDockWidget *>(QStringLiteral("summaryDock"))->isFloating());
    dialog = appearanceEditor(QStringLiteral("entryA"));
    dialog->findChild<QPushButton *>(QStringLiteral("appearanceResetAll"))->click();
    dialog->accept();
    QSettings settings;
    settings.beginGroup(QStringLiteral("ui/appearance"));
    QVERIFY(settings.allKeys().isEmpty());
    QCOMPARE(m_window->dockWidgetArea(m_window->findChild<QDockWidget *>(QStringLiteral("summaryDock"))), dockArea);
}

void MainWindowUiTest::appearanceEditorValidationAndWriteFailure()
{
    auto *dialog = appearanceEditor(QStringLiteral("summary"));
    QVERIFY(dialog != nullptr);
    auto *buttons = dialog->findChild<QDialogButtonBox *>(QStringLiteral("appearanceButtons"));
    dialog->findChild<QLineEdit *>(QStringLiteral("appearanceColor_background"))->setText(QStringLiteral("#FFFFFF"));
    dialog->findChild<QLineEdit *>(QStringLiteral("appearanceColor_foreground"))->setText(QStringLiteral("#777777"));
    QVERIFY(dialog->findChild<QPlainTextEdit *>(QStringLiteral("appearanceWarnings"))
                ->toPlainText().contains(QStringLiteral("4.48:1")));
    dialog->findChild<QLineEdit *>(QStringLiteral("appearanceColor_background"))->setText(QStringLiteral("invalid background"));
    dialog->findChild<QLineEdit *>(QStringLiteral("appearanceColor_foreground"))->setText(QStringLiteral("invalid text"));
    QVERIFY(!buttons->button(QDialogButtonBox::Apply)->isEnabled());
    QVERIFY(!buttons->button(QDialogButtonBox::Ok)->isEnabled());
    dialog->selectPanel(QStringLiteral("entryA"));
    QCOMPARE(dialog->findChild<QListWidget *>(QStringLiteral("appearancePanelList"))->currentItem()->data(Qt::UserRole).toString(),
             QStringLiteral("summary"));
    dialog->findChild<QPushButton *>(QStringLiteral("appearanceResetColor_background"))->click();
    QCOMPARE(dialog->findChild<QLineEdit *>(QStringLiteral("appearanceColor_foreground"))->text(), QStringLiteral("invalid text"));
    QVERIFY(!buttons->button(QDialogButtonBox::Apply)->isEnabled());
    dialog->findChild<QLineEdit *>(QStringLiteral("appearanceColor_foreground"))->setText(QStringLiteral("#123456"));
    QVERIFY(buttons->button(QDialogButtonBox::Apply)->isEnabled());
    const auto preview = m_window->appearanceOverrides();
    QFile blocker(m_settingsDir.filePath(QStringLiteral("appearance-editor-blocker")));
    QVERIFY(blocker.open(QIODevice::WriteOnly));
    blocker.write("not a directory");
    blocker.close();
    QSettings originalSettings;
    const QStringList originalKeys = originalSettings.allKeys();
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, blocker.fileName());
    const auto restorePath = qScopeGuard([this] {
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDir.path());
    });
    buttons->button(QDialogButtonBox::Ok)->click();
    QVERIFY(dialog->isVisible());
    QVERIFY(dialog->findChild<QLabel *>(QStringLiteral("appearanceError"))->text()
                .contains(QStringLiteral("Unable to save appearance")));
    QVERIFY(m_window->appearanceOverrides() == preview);
    QCOMPARE(originalSettings.allKeys(), originalKeys);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDir.path());
    buttons->button(QDialogButtonBox::Apply)->click();
    QVERIFY(dialog->isVisible());
    QVERIFY(dialog->findChild<QLabel *>(QStringLiteral("appearanceError"))->text().isEmpty());
    QVERIFY(QSettings().contains(QStringLiteral("ui/appearance/summary/foreground")));
    dialog->findChild<QLineEdit *>(QStringLiteral("appearanceColor_foreground"))->setText(QStringLiteral("#654321"));
    dialog->reject();
    QVERIFY(m_window->appearanceOverrides() == preview);
}

void MainWindowUiTest::appearanceEditorContextMenusPreserveActions()
{
    callEdit()->setText(QStringLiteral("DL1TEXT"));
    callEdit()->selectAll();
    QTimer::singleShot(0, this, [this] {
        auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
        QVERIFY(menu != nullptr);
        const auto close = qScopeGuard([menu] { menu->close(); });
        QVERIFY(menu->actions().size() > 3);
        QAction *appearance = menu->findChild<QAction *>(QStringLiteral("panelAppearanceAction"));
        QVERIFY(appearance != nullptr);
        QCOMPARE(appearance->data().toString(), QStringLiteral("entryA"));
        bool copied = false;
        for (auto *action : menu->actions()) {
            if (action->text().contains(QStringLiteral("Copy"))) {
                action->trigger();
                copied = true;
                break;
            }
        }
        QVERIFY(copied);
        QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("DL1TEXT"));
        appearance->trigger();
    });
    QVERIFY(QMetaObject::invokeMethod(callEdit(), "customContextMenuRequested",
                                     Q_ARG(QPoint, QPoint(3, 3))));
    auto *dialog = m_window->findChild<AppearanceDialog *>(QStringLiteral("appearanceDialog"));
    QVERIFY(dialog != nullptr);
    QCOMPARE(dialog->findChild<QListWidget *>(QStringLiteral("appearancePanelList"))->currentItem()->data(Qt::UserRole).toString(),
             QStringLiteral("entryA"));
    enterQso(QStringLiteral("W1AW"), QStringLiteral("599"), QStringLiteral("1"));
    QTimer::singleShot(0, this, [] {
        auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
        QVERIFY(menu != nullptr);
        const auto close = qScopeGuard([menu] { menu->close(); });
        QVERIFY(menu->actions().size() >= 4);
        QCOMPARE(menu->actions().first()->text(), QStringLiteral("Edit QSO..."));
        auto *appearance = menu->findChild<QAction *>(QStringLiteral("panelAppearanceAction"));
        QVERIFY(appearance != nullptr);
        QCOMPARE(appearance->data().toString(), QStringLiteral("recentQsos"));
        appearance->trigger();
    });
    const QPoint cell = table()->visualItemRect(table()->item(0, 0)).center();
    QVERIFY(QMetaObject::invokeMethod(table(), "customContextMenuRequested", Q_ARG(QPoint, cell)));
    QCOMPARE(m_window->findChildren<AppearanceDialog *>().size(), 1);
    QCOMPARE(dialog->findChild<QListWidget *>(QStringLiteral("appearancePanelList"))->currentItem()->data(Qt::UserRole).toString(),
             QStringLiteral("recentQsos"));
    auto *selector = m_window->findChild<QComboBox *>(QStringLiteral("contestSelector"));
    selector->setCurrentIndex(selector->findText(QStringLiteral("CQ WW"), Qt::MatchContains));
    selector->setCurrentIndex(selector->findText(QStringLiteral("Serial Sprint"), Qt::MatchContains));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QTimer::singleShot(0, this, [] {
        auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
        QVERIFY(menu != nullptr);
        const auto close = qScopeGuard([menu] { menu->close(); });
        auto *appearance = menu->findChild<QAction *>(QStringLiteral("panelAppearanceAction"));
        QVERIFY(appearance != nullptr);
        QCOMPARE(appearance->data().toString(), QStringLiteral("entryA"));
        appearance->trigger();
    });
    QVERIFY(QMetaObject::invokeMethod(exchangeEdit(QStringLiteral("serial")), "customContextMenuRequested",
                                     Q_ARG(QPoint, QPoint(3, 3))));
    QCOMPARE(dialog->findChild<QListWidget *>(QStringLiteral("appearancePanelList"))->currentItem()->data(Qt::UserRole).toString(),
             QStringLiteral("entryA"));
    dialog->reject();
}

void MainWindowUiTest::appearanceEditorPickerAndLanguage()
{
    auto *dialog = appearanceEditor(QStringLiteral("entryB"));
    QVERIFY(dialog != nullptr);
    dialog->findChild<QGroupBox *>(QStringLiteral("appearanceAdvanced"))->setChecked(true);
    runWhenModalAppears([this](QDialog *modal) {
        auto *picker = qobject_cast<QColorDialog *>(modal);
        QVERIFY(picker != nullptr);
        QVERIFY(picker->testOption(QColorDialog::ShowAlphaChannel));
        picker->setCurrentColor(QColor(12, 34, 56, 123));
        QCOMPARE(m_window->appearanceOverrides().value(QStringLiteral("entryB"))
                     .colors.value(QStringLiteral("background")), QColor(12, 34, 56, 123));
        picker->accept();
    });
    dialog->findChild<QPushButton *>(QStringLiteral("appearanceChooseColor_background"))->click();
    const auto preview = m_window->appearanceOverrides();
    QCOMPARE(preview.value(QStringLiteral("entryB")).colors.value(QStringLiteral("background")), QColor(12, 34, 56, 123));
    runWhenModalAppears([this](QDialog *modal) {
        auto *picker = qobject_cast<QColorDialog *>(modal);
        QVERIFY(picker != nullptr);
        picker->setCurrentColor(QColor("#ABCDEF"));
        QCOMPARE(m_window->appearanceOverrides().value(QStringLiteral("entryB"))
                     .colors.value(QStringLiteral("background")), QColor("#ABCDEF"));
        picker->reject();
    });
    dialog->findChild<QPushButton *>(QStringLiteral("appearanceChooseColor_background"))->click();
    QVERIFY(m_window->appearanceOverrides() == preview);
    const auto restoreLanguage = qScopeGuard([this] {
        m_window->findChild<QAction *>(QStringLiteral("languageEnglishAction"))->trigger();
    });
    m_window->findChild<QAction *>(QStringLiteral("languagePolishAction"))->trigger();
    QTRY_COMPARE(dialog->windowTitle(), QStringLiteral("Wygląd okien"));
    auto *panels = dialog->findChild<QListWidget *>(QStringLiteral("appearancePanelList"));
    QCOMPARE(panels->currentItem()->data(Qt::UserRole).toString(), QStringLiteral("entryB"));
    QCOMPARE(panels->currentItem()->text(), QStringLiteral("Formularz QSO B"));
    QTRY_COMPARE(dialog->findChild<QDialogButtonBox *>(QStringLiteral("appearanceButtons"))
                 ->button(QDialogButtonBox::Apply)->text(), QStringLiteral("Zastosuj"));
    QVERIFY(dialog->findChild<QGroupBox *>(QStringLiteral("appearanceAdvanced"))->isChecked());
    QVERIFY(m_window->appearanceOverrides() == preview);
    dialog->reject();
}

void MainWindowUiTest::clusterAnnouncementsShowOnlyLiveSpots()
{
    auto *announcements = m_window->findChild<QTableWidget *>(
        QStringLiteral("clusterLog"));
    QVERIFY(announcements != nullptr);
    QCOMPARE(announcements->rowCount(), 0);

    QVERIFY(QObject::connect(
        this, SIGNAL(dxClusterStatusChanged(logger::DxClusterStatus)),
        m_window.get(), SLOT(updateDxClusterStatus(logger::DxClusterStatus)),
        Qt::DirectConnection));
    emit dxClusterStatusChanged(
        {ConnectionState::Connected, QStringLiteral("test"), 0});

    Spot spot;
    spot.callsign = QStringLiteral("K1LIVE");
    spot.frequencyHz = 7'040'000;
    spot.band = QStringLiteral("40m");
    spot.mode = QStringLiteral("CW");
    spot.spotter = QStringLiteral("K1ABC");
    spot.comment = QStringLiteral("CQ TEST");
    spot.timestampUtc = QDateTime::currentDateTimeUtc();
    spot.source = QStringLiteral("test");
    QVERIFY(QMetaObject::invokeMethod(
        m_window.get(), "receiveSpot", Qt::DirectConnection,
        Q_ARG(logger::Spot, spot)));
    QCOMPARE(announcements->rowCount(), 1);

    emit dxClusterStatusChanged(
        {ConnectionState::Disconnected, QStringLiteral("test"), 0});
    QCOMPARE(announcements->rowCount(), 0);
}

void MainWindowUiTest::ctrlWipeClearsCallAndReceivedExchange()
{
    callEdit()->setText(QStringLiteral("SP2ABC"));
    exchangeEdit(QStringLiteral("serial"))->setText(QStringLiteral("123"));
    QTest::keyClick(callEdit(), Qt::Key_W, Qt::ControlModifier);
    QVERIFY(callEdit()->text().isEmpty());
    QVERIFY(exchangeEdit(QStringLiteral("serial"))->text().isEmpty());
    QCOMPARE(sentEdit(QStringLiteral("serial"))->text(), QStringLiteral("001"));
}

void MainWindowUiTest::supportDataDownloadActionsExist()
{
    QVERIFY(m_window->findChild<QAction *>(QStringLiteral("downloadMasterScpAction"))
            != nullptr);
    QVERIFY(m_window->findChild<QAction *>(
            QStringLiteral("restoreSupportDataVersionAction")) != nullptr);
    QVERIFY(m_window->findChild<QAction *>(QStringLiteral("downloadWlCtyAction"))
            != nullptr);
}

void MainWindowUiTest::enterQso(const QString &call, const QString &report,
                                const QString &serial)
{
    callEdit()->setText(call);
    Q_UNUSED(report)
    exchangeEdit(QStringLiteral("serial"))->setText(serial);
    QTest::keyClick(callEdit(), Qt::Key_Return);
    QCoreApplication::processEvents();
}

void MainWindowUiTest::runWhenModalAppears(const std::function<void(QDialog *)> &action)
{
    auto *timer = new QTimer(this);
    timer->setInterval(20);
    connect(timer, &QTimer::timeout, this, [timer, action] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (dialog == nullptr) {
            return;
        }
        timer->stop();
        timer->deleteLater();
        action(dialog);
    });
    timer->start();
}

void MainWindowUiTest::checkPartialUsesLoggedCallsWithoutReplacingInput()
{
    enterQso(QStringLiteral("W1AW"), QStringLiteral("599"), QStringLiteral("1"));
    auto *rateText = m_window->findChild<QLabel *>(QStringLiteral("rateText"));
    QVERIFY(rateText != nullptr);
    QVERIFY(rateText->text().contains(QStringLiteral("By band:")));
    QVERIFY(rateText->text().contains(QStringLiteral("By mode:")));
    QVERIFY(m_window->findChild<QWidget *>(QStringLiteral("ratePaceChart")) != nullptr);
    QLineEdit *edit = callEdit();
    edit->setText(QStringLiteral("W1"));
    auto *partial = m_window->findChild<QListWidget *>(QStringLiteral("checkPartial"));
    QVERIFY(partial != nullptr);
    QCOMPARE(partial->count(), 1);
    QCOMPARE(partial->item(0)->text(), QStringLiteral("W1AW"));
    QCOMPARE(edit->text(), QStringLiteral("W1"));

    edit->setText(QStringLiteral("W1A"));
    QCOMPARE(partial->count(), 1);
    QCOMPARE(partial->item(0)->text(), QStringLiteral("W1AW"));
    QCOMPARE(edit->text(), QStringLiteral("W1A"));

    edit->clear();
    edit->setFocus();
    QTest::keyClicks(edit, QStringLiteral("W1"));
    QCOMPARE(partial->count(), 1);
    QCOMPARE(partial->item(0)->text(), QStringLiteral("W1AW"));
    QCOMPARE(edit->text(), QStringLiteral("W1"));
}

void MainWindowUiTest::automaticBackupSettingsArePersisted()
{
    auto *action = m_window->findChild<QAction *>(
        QStringLiteral("automaticBackupSettingsAction"));
    QVERIFY(action != nullptr);
    runWhenModalAppears([](QDialog *dialog) {
        auto *enabled = dialog->findChild<QCheckBox *>(
            QStringLiteral("automaticBackupsEnabled"));
        auto *interval = dialog->findChild<QSpinBox *>(
            QStringLiteral("automaticBackupIntervalDays"));
        auto *retention = dialog->findChild<QSpinBox *>(
            QStringLiteral("automaticBackupRetentionCount"));
        QVERIFY(enabled && interval && retention);
        enabled->setChecked(false);
        interval->setValue(7);
        retention->setValue(14);
        dialog->accept();
    });
    action->trigger();
    const QSettings settings;
    QVERIFY(!settings.value(QStringLiteral("backups/automaticEnabled")).toBool());
    QCOMPARE(settings.value(QStringLiteral("backups/automaticIntervalDays")).toInt(), 7);
    QCOMPARE(settings.value(QStringLiteral("backups/automaticRetentionCount")).toInt(), 14);
}

void MainWindowUiTest::logSearchAndFiltersPreserveChronologicalResults()
{
    enterQso(QStringLiteral("K1ABC"), QStringLiteral("599"), QStringLiteral("1"));
    auto *bandSelector = m_window->findChild<QComboBox *>(
        QStringLiteral("bandSelectorA"));
    QVERIFY(bandSelector != nullptr);
    bandSelector->setCurrentText(QStringLiteral("20m"));
    enterQso(QStringLiteral("W1XYZ"), QStringLiteral("599"), QStringLiteral("2"));
    QCOMPARE(table()->rowCount(), 2);

    auto *search = m_window->findChild<QLineEdit *>(
        QStringLiteral("logSearchInput"));
    auto *bandFilter = m_window->findChild<QComboBox *>(
        QStringLiteral("logBandFilter"));
    auto *validityFilter = m_window->findChild<QComboBox *>(
        QStringLiteral("logValidityFilter"));
    QVERIFY(search && bandFilter && validityFilter);

    search->setText(QStringLiteral("1AB"));
    QTRY_COMPARE(table()->rowCount(), 1);
    QCOMPARE(table()->item(0, 5)->text(), QStringLiteral("K1ABC"));
    QCOMPARE(table()->item(0, 0)->text(), QStringLiteral("1"));

    search->clear();
    auto *modeFilter = m_window->findChild<QComboBox *>(
        QStringLiteral("logModeFilter"));
    QVERIFY(modeFilter != nullptr);
    QCOMPARE(modeFilter->currentData().toString(), QStringLiteral("all"));
    modeFilter->setCurrentIndex(modeFilter->findData(QStringLiteral("CW")));
    QCOMPARE(table()->rowCount(), 2);
    modeFilter->setCurrentIndex(modeFilter->findData(QStringLiteral("all")));
    bandFilter->setCurrentIndex(bandFilter->findData(QStringLiteral("20m")));
    QCOMPARE(table()->rowCount(), 1);
    QCOMPARE(table()->item(0, 5)->text(), QStringLiteral("W1XYZ"));

    runWhenModalAppears([](QDialog *dialog) {
        auto *confirmation = qobject_cast<QMessageBox *>(dialog);
        QVERIFY(confirmation != nullptr);
        confirmation->button(QMessageBox::Yes)->click();
    });
    QVERIFY(QMetaObject::invokeMethod(m_window.get(), "setSelectedQsoInvalid", Qt::DirectConnection,
                                      Q_ARG(int, 0), Q_ARG(bool, true)));
    validityFilter->setCurrentIndex(
        validityFilter->findData(QStringLiteral("invalid")));
    QTRY_COMPARE(table()->rowCount(), 1);
    QCOMPARE(table()->item(0, 5)->text(), QStringLiteral("W1XYZ"));
    QVERIFY(table()->item(0, 0)->font().strikeOut());
    validityFilter->setCurrentIndex(validityFilter->findData(QStringLiteral("valid")));
    QCOMPARE(table()->rowCount(), 0);
}

void MainWindowUiTest::enterLogsQsoAndRefreshesTable()
{
    QCOMPARE(table()->rowCount(), 0);
    QCOMPARE(sentEdit(QStringLiteral("serial"))->text(), QStringLiteral("001"));
    enterQso(QStringLiteral("dl1abc"), QStringLiteral("599"), QStringLiteral("12"));
    QVERIFY2(table()->rowCount() == 1, qPrintable(message()));
    QCOMPARE(table()->item(0, 5)->text(), QStringLiteral("DL1ABC"));
    QCOMPARE(table()->item(0, 8)->text(), QStringLiteral("1"));
    QVERIFY(callEdit()->text().isEmpty());
    QCOMPARE(sentEdit(QStringLiteral("serial"))->text(), QStringLiteral("002"));

    enterQso(QStringLiteral("DL1XYZ"), QStringLiteral("599"), QStringLiteral("3"));
    QCOMPARE(table()->rowCount(), 2);
    QVERIFY(table()->item(1, 8)->text().isEmpty());
}

void MainWindowUiTest::invalidExchangeIsRejectedWithMessage()
{
    enterQso(QStringLiteral("OK1AA"), QString(), QStringLiteral("x"));
    QCOMPARE(table()->rowCount(), 0);
    QVERIFY2(message().contains(QStringLiteral("Not logged")), qPrintable(message()));
    QVERIFY(message().contains(QStringLiteral("serial")));
    QCOMPARE(callEdit()->text(), QStringLiteral("OK1AA"));

    enterQso(QStringLiteral("##"), QStringLiteral("599"), QStringLiteral("1"));
    QCOMPARE(table()->rowCount(), 0);
    QVERIFY(message().contains(QStringLiteral("callsign")));
}

void MainWindowUiTest::duplicateIsRejected()
{
    enterQso(QStringLiteral("G4AAA"), QStringLiteral("599"), QStringLiteral("1"));
    QCOMPARE(table()->rowCount(), 1);
    callEdit()->setText(QStringLiteral("G4AAA"));
    QCoreApplication::processEvents();
    auto *badge = panelA()->findChild<QLabel *>(QStringLiteral("dupeBadge"));
    QVERIFY(badge != nullptr);
    QCOMPARE(badge->text(), QStringLiteral("DUPE"));
    enterQso(QStringLiteral("G4AAA"), QStringLiteral("599"), QStringLiteral("2"));
    QCOMPARE(table()->rowCount(), 1);
    QVERIFY2(message().contains(QStringLiteral("DUPE")), qPrintable(message()));
}

void MainWindowUiTest::duplicateCanBeLoggedWhenEnabled()
{
    auto *allowDupes = m_window->findChild<QAction *>(
        QStringLiteral("allowDupeLoggingAction"));
    QVERIFY(allowDupes != nullptr);
    allowDupes->setChecked(true);

    enterQso(QStringLiteral("G4AAA"), QStringLiteral("599"), QStringLiteral("1"));
    enterQso(QStringLiteral("G4AAA"), QStringLiteral("599"), QStringLiteral("2"));

    QCOMPARE(table()->rowCount(), 2);
    QCOMPARE(QSettings().value(QStringLiteral("operating/allowDupeLogging")).toBool(), true);
    QString error;
    const qint64 contestId = m_window->findChild<QComboBox *>(
        QStringLiteral("contestSelector"))->currentData().toLongLong();
    const QVector<Qso> logged = m_repository->qsosForContest(contestId, 0, &error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(logged.size(), 2);
    QVERIFY((logged.at(0).points == 0 && logged.at(1).points > 0)
            || (logged.at(1).points == 0 && logged.at(0).points > 0));
    QVERIFY(message().contains(QStringLiteral("DUPE logged")));
}

void MainWindowUiTest::duplicateCanBeCreatedByEditingWhenEnabled()
{
    auto *allowDupes = m_window->findChild<QAction *>(
        QStringLiteral("allowDupeLoggingAction"));
    QVERIFY(allowDupes != nullptr);
    allowDupes->setChecked(true);
    enterQso(QStringLiteral("G4AAA"), QStringLiteral("599"), QStringLiteral("1"));
    enterQso(QStringLiteral("G4BBB"), QStringLiteral("599"), QStringLiteral("2"));

    const qint64 selectedId = table()->item(0, 0)->data(Qt::UserRole).toLongLong();
    QString error;
    const auto selected = m_repository->qsoById(selectedId, &error);
    QVERIFY2(selected.has_value(), qPrintable(error));
    const QString otherCall = selected->callsign == QStringLiteral("G4AAA")
        ? QStringLiteral("G4BBB") : QStringLiteral("G4AAA");

    runWhenModalAppears([&otherCall](QDialog *dialog) {
        dialog->findChild<QLineEdit *>(QStringLiteral("editCallsign"))
            ->setText(otherCall);
        dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
    });
    QVERIFY(QMetaObject::invokeMethod(m_window.get(), "editSelectedQso",
                                      Q_ARG(int, 0), Q_ARG(int, 0)));
    const qint64 contestId = m_window->findChild<QComboBox *>(
        QStringLiteral("contestSelector"))->currentData().toLongLong();
    const QVector<Qso> logged = m_repository->qsosForContest(contestId, 0, &error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(logged.size(), 2);
    QVERIFY(std::any_of(logged.cbegin(), logged.cend(), [](const Qso &qso) {
        return qso.points == 0;
    }));
    QVERIFY(message().contains(QStringLiteral("updated")));
}

void MainWindowUiTest::editDialogValidatesAndSaves()
{
    enterQso(QStringLiteral("SP5AA"), QStringLiteral("599"), QStringLiteral("7"));
    enterQso(QStringLiteral("SP6BB"), QStringLiteral("599"), QStringLiteral("8"));
    QCOMPARE(table()->rowCount(), 2);

    bool sawError = false;
    runWhenModalAppears([&sawError, this](QDialog *dialog) {
        QCOMPARE(dialog->objectName(), QStringLiteral("editQsoDialog"));
        auto *call = dialog->findChild<QLineEdit *>(QStringLiteral("editCallsign"));
        auto *serial = dialog->findChild<QLineEdit *>(QStringLiteral("editRcvd_serial"));
        auto *errors = dialog->findChild<QLabel *>(QStringLiteral("editErrors"));
        auto *buttons = dialog->findChild<QDialogButtonBox *>();
        QVERIFY(call && serial && errors && buttons);
        // Changing SP5AA into SP6BB on the same band/mode must be refused as a dupe.
        call->setText(QStringLiteral("SP6BB"));
        buttons->button(QDialogButtonBox::Save)->click();
        QCoreApplication::processEvents();
        sawError = dialog->isVisible() && !errors->text().isEmpty();
        call->setText(QStringLiteral("SP5ZZ"));
        serial->setText(QStringLiteral("42"));
        buttons->button(QDialogButtonBox::Save)->click();
    });
    QMetaObject::invokeMethod(m_window.get(), "editSelectedQso", Q_ARG(int, 0), Q_ARG(int, 0));
    QVERIFY(sawError);
    QCOMPARE(table()->item(0, 5)->text(), QStringLiteral("SP5ZZ"));
    QVERIFY(table()->item(0, 7)->text().contains(QStringLiteral("42")));
    QVERIFY(message().contains(QStringLiteral("updated")));
}

void MainWindowUiTest::editDialogKeepsTimeInUtc()
{
    enterQso(QStringLiteral("W1AW"), QStringLiteral("599"), QStringLiteral("1"));
    QCOMPARE(table()->rowCount(), 1);
    const qint64 qsoId = table()->item(0, 0)->data(Qt::UserRole).toLongLong();
    QString error;
    const auto original = m_repository->qsoById(qsoId, &error);
    QVERIFY2(original.has_value(), qPrintable(error));
    const QDateTime changed = QDateTime::fromString(QStringLiteral("2026-01-15T12:34:56Z"),
                                                    Qt::ISODate);

    runWhenModalAppears([&](QDialog *dialog) {
        auto *timeEdit = dialog->findChild<QDateTimeEdit *>(QStringLiteral("editTime"));
        QVERIFY(timeEdit != nullptr);
        QCOMPARE(timeEdit->dateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")),
                 original->timestampUtc.toUTC().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")));
        QCOMPARE(timeEdit->dateTime().offsetFromUtc(), 0);
        timeEdit->setDate(changed.date());
        timeEdit->setTime(changed.time());
        dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
    });
    QVERIFY(QMetaObject::invokeMethod(m_window.get(), "editSelectedQso",
                                      Q_ARG(int, 0), Q_ARG(int, 0)));
    const auto edited = m_repository->qsoById(qsoId, &error);
    QVERIFY2(edited.has_value(), qPrintable(error));
    QCOMPARE(edited->timestampUtc, changed);
}

void MainWindowUiTest::deleteQsoUsesConfirmedTombstone()
{
    enterQso(QStringLiteral("W1AW"), QStringLiteral("599"), QStringLiteral("1"));
    QCOMPARE(table()->rowCount(), 1);
    const qint64 qsoId = table()->item(0, 0)->data(Qt::UserRole).toLongLong();

    runWhenModalAppears([](QDialog *dialog) {
        auto *confirmation = qobject_cast<QMessageBox *>(dialog);
        QVERIFY(confirmation != nullptr);
        confirmation->button(QMessageBox::Yes)->click();
    });
    QVERIFY(QMetaObject::invokeMethod(m_window.get(), "deleteSelectedQso",
                                      Q_ARG(int, 0)));
    QCOMPARE(table()->rowCount(), 0);
    QString error;
    QVERIFY(!m_repository->qsoById(qsoId, &error).has_value());
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(message().contains(QStringLiteral("deleted")));
}

void MainWindowUiTest::editStaysOpenWhenOutboxWriteFails()
{
    enterQso(QStringLiteral("W1AW"), QStringLiteral("599"), QStringLiteral("1"));
    const qint64 qsoId = table()->item(0, 0)->data(Qt::UserRole).toLongLong();
    QString error;
    const QVector<Contest> contests = m_repository->contests(&error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    const auto selectedLog = std::find_if(
        contests.cbegin(), contests.cend(), [this](const Contest &contest) {
            return contest.id == m_window->findChild<QComboBox *>(
                QStringLiteral("contestSelector"))->currentData().toLongLong();
        });
    QVERIFY(selectedLog != contests.cend());
    QVERIFY2(m_repository->setSynchronizationEnabled(selectedLog->logUuid, true, &error),
             qPrintable(error));
    QSqlQuery trigger(QSqlDatabase::database(m_connectionName));
    QVERIFY2(trigger.exec(QStringLiteral(
        "CREATE TRIGGER fail_sync_outbox BEFORE INSERT ON sync_outbox "
        "WHEN NEW.callsign = 'W2XYZ' BEGIN SELECT RAISE(ABORT, 'import test failure'); END")),
        qPrintable(trigger.lastError().text()));

    bool stayedOpenWithError = false;
    runWhenModalAppears([&stayedOpenWithError](QDialog *dialog) {
        auto *call = dialog->findChild<QLineEdit *>(QStringLiteral("editCallsign"));
        auto *errors = dialog->findChild<QLabel *>(QStringLiteral("editErrors"));
        auto *buttons = dialog->findChild<QDialogButtonBox *>();
        QVERIFY(call && errors && buttons);
        call->setText(QStringLiteral("K2NEW"));
        buttons->button(QDialogButtonBox::Save)->click();
        QCoreApplication::processEvents();
        stayedOpenWithError = dialog->isVisible() && !errors->text().isEmpty();
        buttons->button(QDialogButtonBox::Cancel)->click();
    });
    QVERIFY(QMetaObject::invokeMethod(m_window.get(), "editSelectedQso", Q_ARG(int, 0), Q_ARG(int, 0)));
    QVERIFY(stayedOpenWithError);
    QCOMPARE(table()->item(0, 5)->text(), QStringLiteral("W1AW"));
    const auto unchanged = m_repository->qsoById(qsoId, &error);
    QVERIFY2(unchanged.has_value(), qPrintable(error));
    QCOMPARE(unchanged->callsign, QStringLiteral("W1AW"));
}

void MainWindowUiTest::undoLastQsoChangeActionRestoresAuditState()
{
    auto *selector = m_window->findChild<QComboBox *>(
        QStringLiteral("contestSelector"));
    QVERIFY(selector != nullptr);
    Qso qso;
    qso.contestId = selector->currentData().toLongLong();
    qso.callsign = QStringLiteral("W1AW");
    qso.stationCallsign = QStringLiteral("SP9TEST");
    qso.band = QStringLiteral("20m");
    qso.timestampUtc = QDateTime::currentDateTimeUtc();
    qso.frequencyHz = 14'025'000;
    qso.mode = QStringLiteral("CW");
    qso.sentExchange = QStringLiteral("599 001");
    qso.receivedExchange = QStringLiteral("599 027");
    qso.points = 2;
    QString error;
    QVERIFY2(m_repository->saveQso(qso, &error), qPrintable(error));

    QAction *undo = m_window->findChild<QAction *>(
        QStringLiteral("undoLastQsoChangeAction"));
    QVERIFY(undo != nullptr);
    undo->trigger();

    QVERIFY2(m_repository->qsosForContest(qso.contestId, 0, &error).isEmpty(),
             qPrintable(error));
    QVERIFY(error.isEmpty());
    QVERIFY(message().contains(QStringLiteral("undone")));
}

void MainWindowUiTest::rescoreContestUpdatesStoredPoints()
{
    const qint64 contestId = m_window->findChild<QComboBox *>(
        QStringLiteral("contestSelector"))->currentData().toLongLong();
    Qso qso;
    qso.contestId = contestId;
    qso.callsign = QStringLiteral("W1AW");
    qso.stationCallsign = QStringLiteral("SP9TEST");
    qso.band = QStringLiteral("20m");
    qso.mode = QStringLiteral("CW");
    qso.frequencyHz = 14025000;
    qso.timestampUtc = QDateTime::currentDateTimeUtc();
    qso.sentExchange = QStringLiteral("599 001");
    qso.receivedExchange = QStringLiteral("599 027");
    qso.points = 9;
    QString error;
    QVERIFY2(m_repository->saveQso(qso, &error), qPrintable(error));
    Qso duplicate = qso;
    duplicate.id = 0;
    duplicate.qsoUuid.clear();
    duplicate.timestampUtc = qso.timestampUtc.addSecs(1);
    QVERIFY2(m_repository->saveQso(duplicate, &error), qPrintable(error));

    auto *action = m_window->findChild<QAction *>(QStringLiteral("rescoreContestAction"));
    QVERIFY(action != nullptr);
    runWhenModalAppears([](QDialog *dialog) {
        auto *confirmation = qobject_cast<QMessageBox *>(dialog);
        QVERIFY(confirmation != nullptr);
        confirmation->button(QMessageBox::Yes)->click();
    });
    action->trigger();
    const auto rescored = m_repository->qsosForContest(contestId, 0, &error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(rescored.size(), 2);
    QCOMPARE(m_repository->qsoById(qso.id)->points, 2);
    QCOMPARE(m_repository->qsoById(duplicate.id)->points, 0);
    QVERIFY(message().contains(QStringLiteral("rescored")));
}

void MainWindowUiTest::rescoreContestRequiresCtyAndUsesIt()
{
    auto *selector = m_window->findChild<QComboBox *>(QStringLiteral("contestSelector"));
    const int index = selector->findText(QStringLiteral("CQ WW DX Contest"), Qt::MatchContains);
    QVERIFY(index >= 0);
    selector->setCurrentIndex(index);
    const qint64 contestId = selector->currentData().toLongLong();
    Qso qso;
    qso.contestId = contestId;
    qso.callsign = QStringLiteral("W1AW");
    qso.stationCallsign = QStringLiteral("SP9TEST");
    qso.band = QStringLiteral("20m");
    qso.mode = QStringLiteral("CW");
    qso.frequencyHz = 14025000;
    qso.timestampUtc = QDateTime::currentDateTimeUtc();
    qso.sentExchange = QStringLiteral("599 15");
    qso.receivedExchange = QStringLiteral("599 05");
    qso.points = 9;
    QString error;
    QVERIFY2(m_repository->saveQso(qso, &error), qPrintable(error));

    auto *action = m_window->findChild<QAction *>(QStringLiteral("rescoreContestAction"));
    runWhenModalAppears([](QDialog *dialog) {
        auto *warning = qobject_cast<QMessageBox *>(dialog);
        QVERIFY(warning != nullptr);
        QVERIFY(warning->text().contains(QStringLiteral("wl_cty.dat")));
        warning->accept();
    });
    action->trigger();
    QCOMPARE(m_repository->qsoById(qso.id)->points, 9);

    const QString path = m_dataDir.filePath(QStringLiteral("rescore-cty.dat"));
    QFile cty(path);
    QVERIFY(cty.open(QIODevice::WriteOnly));
    cty.write("Poland: 15: 28: EU: 52: -18: -1: SP:\n SP;\n"
              "United States: 5: 8: NA: 40: 75: 5: K:\n K,W;\n");
    cty.close();
    QSettings().setValue(QStringLiteral("supportData/ctyDat"), path);
    m_window.reset();
    m_window = std::make_unique<MainWindow>(*m_repository);
    m_window->show();
    selector = m_window->findChild<QComboBox *>(QStringLiteral("contestSelector"));
    selector->setCurrentIndex(selector->findData(contestId));
    action = m_window->findChild<QAction *>(QStringLiteral("rescoreContestAction"));
    runWhenModalAppears([](QDialog *dialog) {
        auto *confirmation = qobject_cast<QMessageBox *>(dialog);
        QVERIFY(confirmation != nullptr);
        confirmation->button(QMessageBox::Yes)->click();
    });
    action->trigger();
    QCOMPARE(m_repository->qsoById(qso.id)->points, 3);
}

void MainWindowUiTest::rescoreContestRollsBackOnFailure()
{
    const qint64 contestId = m_window->findChild<QComboBox *>(
        QStringLiteral("contestSelector"))->currentData().toLongLong();
    Qso qso;
    qso.contestId = contestId;
    qso.callsign = QStringLiteral("W1AW");
    qso.stationCallsign = QStringLiteral("SP9TEST");
    qso.band = QStringLiteral("20m");
    qso.mode = QStringLiteral("CW");
    qso.frequencyHz = 14025000;
    qso.timestampUtc = QDateTime::currentDateTimeUtc();
    qso.sentExchange = QStringLiteral("599 001");
    qso.receivedExchange = QStringLiteral("599 027");
    qso.points = 9;
    QString error;
    QVERIFY2(m_repository->saveQso(qso, &error), qPrintable(error));
    Qso second = qso;
    second.id = 0;
    second.qsoUuid.clear();
    second.callsign = QStringLiteral("W2XYZ");
    second.timestampUtc = qso.timestampUtc.addSecs(1);
    QVERIFY2(m_repository->saveQso(second, &error), qPrintable(error));
    QSqlQuery query(QSqlDatabase::database(m_connectionName));
    QVERIFY2(query.exec(QStringLiteral(
        "CREATE TRIGGER fail_rescore BEFORE UPDATE ON qsos "
        "WHEN NEW.callsign = 'W2XYZ' BEGIN SELECT RAISE(ABORT, 'rescore failure'); END")),
        qPrintable(query.lastError().text()));
    runWhenModalAppears([this](QDialog *dialog) {
        auto *confirmation = qobject_cast<QMessageBox *>(dialog);
        QVERIFY(confirmation != nullptr);
        runWhenModalAppears([](QDialog *failure) {
            auto *messageBox = qobject_cast<QMessageBox *>(failure);
            QVERIFY(messageBox != nullptr);
            messageBox->accept();
        });
        confirmation->button(QMessageBox::Yes)->click();
    });
    m_window->findChild<QAction *>(QStringLiteral("rescoreContestAction"))->trigger();
    QCOMPARE(m_repository->qsoById(qso.id)->points, 9);
    QCOMPARE(m_repository->qsoById(second.id)->points, 9);
}

void MainWindowUiTest::serialFollowsStoredMaximum()
{
    enterQso(QStringLiteral("F5AA"), QStringLiteral("599"), QStringLiteral("1"));
    enterQso(QStringLiteral("F5BB"), QStringLiteral("599"), QStringLiteral("2"));
    QCOMPARE(sentEdit(QStringLiteral("serial"))->text(), QStringLiteral("003"));

    runWhenModalAppears([](QDialog *dialog) {
        auto *serial = dialog->findChild<QLineEdit *>(QStringLiteral("editSent_serial"));
        QVERIFY(serial != nullptr);
        serial->setText(QStringLiteral("10"));
        dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
    });
    QMetaObject::invokeMethod(m_window.get(), "editSelectedQso", Q_ARG(int, 1), Q_ARG(int, 0));
    QCOMPARE(sentEdit(QStringLiteral("serial"))->text(), QStringLiteral("011"));
}

void MainWindowUiTest::serverSerialReservationRequiresConnectionAndReservation()
{
    const QString yaml = QStringLiteral(R"(
schema_version: 1
id: ui-server-serial
name: UI server serial test
description: Server-allocated serial exchange for UI testing.
bands: [20m]
modes: [CW]
exchange:
  sent:
    - name: serial
      label: Serial
      type: serial
      generated: true
      width: 3
  received:
    - name: serial
      label: Serial
      type: integer
      min: 1
      max: 999
scoring:
  qso_points: 1
  serial_start: 1
  serial_server_required: true
dupe_key: [callsign, band, mode]
)");
    ContestDefinition definition;
    QString error;
    QVERIFY2(ContestDefinitionLoader().loadText(
                 yaml, QStringLiteral("ui-server-serial"), definition, &error),
             qPrintable(error));
    QVERIFY2(m_repository->saveContestDefinition(definition, yaml, &error),
             qPrintable(error));
    const qint64 logId = m_repository->createContestLog(
        definition, yaml, QStringLiteral("UI server serial test"), &error);
    QVERIFY2(logId > 0, qPrintable(error));

    m_window.reset();
    m_window = std::make_unique<MainWindow>(*m_repository);
    m_window->show();
    auto *selector = m_window->findChild<QComboBox *>(QStringLiteral("contestSelector"));
    QVERIFY(selector != nullptr);
    const int index = selector->findData(logId);
    QVERIFY(index >= 0);
    selector->setCurrentIndex(index);
    QCoreApplication::processEvents();

    auto *reserve = m_window->findChild<QPushButton *>(
        QStringLiteral("reserveSerialButtonV0"));
    auto *cancel = m_window->findChild<QPushButton *>(
        QStringLiteral("cancelSerialButtonV0"));
    QVERIFY(reserve != nullptr);
    QVERIFY(cancel != nullptr);
    QVERIFY(!cancel->isEnabled());
    QCOMPARE(sentEdit(QStringLiteral("serial"))->text(), QString());
    QTest::mouseClick(reserve, Qt::LeftButton);
    QVERIFY(message().contains(QStringLiteral("central server")));

    callEdit()->setText(QStringLiteral("W1AW"));
    QVERIFY(QMetaObject::invokeMethod(m_window.get(), "logQso",
                                      Qt::DirectConnection));
    QVERIFY(message().contains(QStringLiteral("central connection")));
    QCOMPARE(table()->rowCount(), 0);
    QCOMPARE(callEdit()->text(), QStringLiteral("W1AW"));

    QTcpServer portProbe;
    QVERIFY(portProbe.listen(QHostAddress::LocalHost, 0));
    const quint16 port = portProbe.serverPort();
    portProbe.close();
    runWhenModalAppears([port](QDialog *dialog) {
        dialog->findChild<QLineEdit *>(QStringLiteral("hostBindAddress"))
            ->setText(QStringLiteral("127.0.0.1"));
        dialog->findChild<QSpinBox *>(QStringLiteral("hostBindPort"))->setValue(port);
        dialog->accept();
    });
    m_window->findChild<QAction *>(QStringLiteral("configureHostModeAction"))->trigger();
    QTest::mouseClick(reserve, Qt::LeftButton);
    QCOMPARE(sentEdit(QStringLiteral("serial"))->text(), QStringLiteral("001"));
    QVERIFY(cancel->isEnabled());
    runWhenModalAppears([](QDialog *dialog) {
        auto *confirmation = qobject_cast<QMessageBox *>(dialog);
        QVERIFY(confirmation != nullptr);
        confirmation->button(QMessageBox::Yes)->click();
    });
    QTest::mouseClick(cancel, Qt::LeftButton);
    QCOMPARE(sentEdit(QStringLiteral("serial"))->text(), QString());
    QTest::mouseClick(reserve, Qt::LeftButton);
    QCOMPARE(sentEdit(QStringLiteral("serial"))->text(), QStringLiteral("002"));
    exchangeEdit(QStringLiteral("serial"))->setText(QStringLiteral("7"));
    QVERIFY(QMetaObject::invokeMethod(m_window.get(), "logQso", Qt::DirectConnection));
    QCOMPARE(table()->rowCount(), 1);
    const auto qsos = m_repository->qsosForContest(logId, 0, &error);
    QCOMPARE(qsos.size(), 1);
    QCOMPARE(qsos.first().sentExchangeFields.value(QStringLiteral("serial")),
             QStringLiteral("002"));
    const auto logs = m_repository->contests();
    CentralRepository attached;
    QVERIFY2(attached.attach(*m_repository, &error), qPrintable(error));
    const auto savedLog = std::find_if(logs.cbegin(), logs.cend(),
        [logId](const Contest &log) { return log.id == logId; });
    QVERIFY(savedLog != logs.cend());
    QCOMPARE(attached.currentRevision(savedLog->logUuid, &error), qint64(1));
}

void MainWindowUiTest::newLogDialogRequiresCallsignAndContest()
{
    NewLogContestOption option;
    option.definition.id = QStringLiteral("zone-test");
    option.definition.name = QStringLiteral("Zone Test");
    option.definition.bands = {QStringLiteral("20m"), QStringLiteral("40m")};
    option.definition.modes = {QStringLiteral("CW"), QStringLiteral("SSB")};
    option.definition.sentExchange = {
        {QStringLiteral("report"), QStringLiteral("RST"), ExchangeFieldType::Rst,
         true, false, QStringLiteral("599")},
        {QStringLiteral("zone"), QStringLiteral("Zone"), ExchangeFieldType::Integer,
         true, false, {}, {}, 0, 1, 40}};
    option.source = QStringLiteral("test");
    Station station;
    NewLogDialog dialog({option}, station, {});
    auto *callsign = dialog.findChild<QLineEdit *>(QStringLiteral("newLogCallsign"));
    auto *name = dialog.findChild<QLineEdit *>(QStringLiteral("newLogName"));
    auto *ok = dialog.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
    auto *startDate = dialog.findChild<QDateEdit *>(QStringLiteral("newLogStartDate"));
    QVERIFY(callsign != nullptr && name != nullptr && startDate != nullptr);
    QVERIFY(dialog.selectedOption() != nullptr);
    QVERIFY(!ok->isEnabled());
    QVERIFY(dialog.findChild<QLineEdit *>(QStringLiteral("newLogSent_report")) == nullptr);
    QVERIFY(dialog.findChild<QLineEdit *>(QStringLiteral("newLogSent_zone")) != nullptr);
    auto *mode = dialog.findChild<QComboBox *>(QStringLiteral("newLogCategoryMode"));
    QCOMPARE(mode->itemText(0), QStringLiteral("MIXED"));
    auto *transmitter =
        dialog.findChild<QComboBox *>(QStringLiteral("newLogCategoryTransmitter"));
    QVERIFY(!transmitter->isEnabled());

    startDate->setDate(QDate(2026, 3, 1));
    callsign->setText(QStringLiteral("SP9ABC"));
    QVERIFY(ok->isEnabled());
    QCOMPARE(name->text(), QStringLiteral("SP9ABC Zone Test"));
    startDate->setDate(QDate(2025, 3, 1));
    QCOMPARE(name->text(), QStringLiteral("SP9ABC Zone Test"));
    startDate->setDate(QDate(2026, 3, 1));
    dialog.findChild<QComboBox *>(QStringLiteral("newLogCategoryOperator"))
        ->setCurrentText(QStringLiteral("MULTI-OP"));
    QVERIFY(transmitter->isEnabled());
    dialog.findChild<QLineEdit *>(QStringLiteral("newLogSent_zone"))
        ->setText(QStringLiteral("15"));
    const Contest log = dialog.log();
    QCOMPARE(log.stationCallsign, QStringLiteral("SP9ABC"));
    QCOMPARE(log.properties.value(QStringLiteral("CATEGORY-OPERATOR")),
             QStringLiteral("MULTI-OP"));
    QCOMPARE(log.startsAtUtc->date(), QDate(2026, 3, 1));
    QCOMPARE(dialog.sentExchange().value(QStringLiteral("zone")), QStringLiteral("15"));
}

void MainWindowUiTest::newLogConditionalExchangeValidation()
{
    QFile source(QStringLiteral(LNXLOG_TEST_SOURCE_DIR "/contests/examples/arrl-rtty-roundup.yaml"));
    QVERIFY(source.open(QIODevice::ReadOnly));
    NewLogContestOption option;
    QString error;
    QVERIFY2(ContestDefinitionLoader().loadText(QString::fromUtf8(source.readAll()),
                                                source.fileName(), option.definition, &error),
             qPrintable(error));
    Station station;
    station.callsign = QStringLiteral("W1TEST");
    const ContestEngine::MultiplierResolver resolver = [](const Qso &qso) {
        return QMap<QString, QString>{
            {QStringLiteral("station.station_class"),
             qso.stationCallsign.startsWith(QLatin1String("W"))
                 ? QStringLiteral("state") : QStringLiteral("dx")}};
    };
    NewLogDialog dialog({option}, station, {}, resolver);
    auto *state = dialog.findChild<QLineEdit *>(QStringLiteral("newLogSent_state"));
    QVERIFY(state);
    state->setText(QStringLiteral("INVALID"));
    QString warning;
    runWhenModalAppears([&warning](QDialog *modal) {
        auto *message = qobject_cast<QMessageBox *>(modal);
        if (message) {
            warning = message->text();
        }
        modal->accept();
    });
    dialog.accept();
    QVERIFY(warning.contains(QStringLiteral("state")));
    QCOMPARE(dialog.result(), int(QDialog::Rejected));
    dialog.findChild<QLineEdit *>(QStringLiteral("newLogCallsign"))
        ->setText(QStringLiteral("SP9TEST"));
    dialog.accept();
    QCOMPARE(dialog.result(), int(QDialog::Accepted));

    NewLogDialog missingCty({option}, station, {});
    warning.clear();
    runWhenModalAppears([&warning](QDialog *modal) {
        auto *message = qobject_cast<QMessageBox *>(modal);
        if (message) {
            warning = message->text();
        }
        modal->accept();
    });
    missingCty.accept();
    QVERIFY(warning.contains(QStringLiteral("CTY")));
    QCOMPARE(missingCty.result(), int(QDialog::Rejected));
}

void MainWindowUiTest::newLogConditionalExchangeUsesLoadedCty()
{
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, true);
    const QString ctyPath = m_dataDir.filePath(m_connectionName + QStringLiteral("-cty.dat"));
    QFile cty(ctyPath);
    QVERIFY(cty.open(QIODevice::WriteOnly));
    cty.write("Poland: 15: 28: EU: 52: -18: -1: SP:\n SP;\n"
              "United States: 5: 8: NA: 40: 75: 5: K:\n K,W;\n");
    cty.close();
    QSettings().setValue(QStringLiteral("supportData/ctyDat"), ctyPath);
    QFile source(QStringLiteral(LNXLOG_TEST_SOURCE_DIR "/contests/examples/arrl-rtty-roundup.yaml"));
    QVERIFY(source.open(QIODevice::ReadOnly));
    const QString yaml = QString::fromUtf8(source.readAll());
    ContestDefinition definition;
    QString error;
    QVERIFY2(ContestDefinitionLoader().loadText(yaml, source.fileName(), definition, &error),
             qPrintable(error));
    QVERIFY2(m_repository->saveContestDefinition(definition, yaml, &error), qPrintable(error));
    m_window.reset();
    m_window = std::make_unique<MainWindow>(*m_repository);
    m_window->show();

    const QString filePath = m_dataDir.filePath(m_connectionName + QStringLiteral("-roundup.lcl"));
    QString unexpectedWarning;
    runWhenModalAppears([this, &unexpectedWarning, filePath](QDialog *modal) {
        auto *dialog = qobject_cast<NewLogDialog *>(modal);
        QVERIFY(dialog);
        QVERIFY(dialog->selectContest(QStringLiteral("arrl-rtty-roundup")));
        dialog->findChild<QLineEdit *>(QStringLiteral("newLogCallsign"))
            ->setText(QStringLiteral("SP9TEST"));
        dialog->findChild<QLineEdit *>(QStringLiteral("newLogLocation"))
            ->setText(QStringLiteral("DX"));
        runWhenModalAppears([dialog, &unexpectedWarning, filePath](QDialog *next) {
            if (auto *picker = qobject_cast<QFileDialog *>(next)) {
                picker->findChild<QLineEdit *>(QStringLiteral("fileNameEdit"))
                    ->setText(filePath);
                QMetaObject::invokeMethod(picker, "accept", Qt::DirectConnection);
            } else {
                if (auto *message = qobject_cast<QMessageBox *>(next)) {
                    unexpectedWarning = message->text();
                }
                next->accept();
                QTimer::singleShot(0, dialog, &QDialog::reject);
            }
        });
        dialog->accept();
    });
    m_window->findChild<QAction *>(QStringLiteral("newLogAction"))->trigger();
    QVERIFY2(unexpectedWarning.isEmpty(), qPrintable(unexpectedWarning));
    QCOMPARE(m_repository->databasePath(), filePath);
    QCOMPARE(m_repository->contests().first().stationCallsign, QStringLiteral("SP9TEST"));
    QVERIFY(m_repository->logAssets().contains(QStringLiteral("support/cty")));
}

void MainWindowUiTest::importsAdifToCurrentOrNewLog_data()
{
    QTest::addColumn<bool>("newLog");
    QTest::addColumn<QString>("scenario");
    QTest::addColumn<bool>("cabrillo");
    QTest::newRow("current") << false << QStringLiteral("success") << false;
    QTest::newRow("new") << true << QStringLiteral("success") << false;
    QTest::newRow("current-cabrillo") << false << QStringLiteral("success") << true;
    QTest::newRow("new-cabrillo") << true << QStringLiteral("success") << true;
    QTest::newRow("cancel-new") << true << QStringLiteral("cancel") << false;
    QTest::newRow("invalid-record") << false << QStringLiteral("invalid") << false;
    QTest::newRow("rollback-current") << false << QStringLiteral("database-error") << false;
    QTest::newRow("existing-file-new") << true << QStringLiteral("file-error") << false;
}

void MainWindowUiTest::importsAdifToCurrentOrNewLog()
{
    QFETCH(bool, newLog);
    QFETCH(QString, scenario);
    QFETCH(bool, cabrillo);
    const QString path = m_dataDir.filePath(
        cabrillo ? QStringLiteral("import.log") : QStringLiteral("import.adi"));
    QByteArray first("<QSO_DATE:8>20261020<TIME_ON:6>101100<CALL:4>W1AW"
        "<BAND:3>40m<MODE:2>CW<RST_SENT:3>599<STX:1>7"
        "<RST_RCVD:3>599<SRX:2>12<EOR>\n");
    QByteArray second = first;
    second.replace("<CALL:4>W1AW", "<CALL:5>W2XYZ");
    second.replace("101100", "101200");
    if (scenario == QLatin1String("invalid")) {
        second.replace("<SRX:2>12", "<SRX:2>XX");
    }
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QByteArray contents = QByteArray("<CONTEST_ID:13>serial-sprint<EOH>\n")
        + first + first + second;
    if (cabrillo) {
        const QByteArray row("QSO: 7025 CW 2026-10-20 1011 SP9TEST 599 007 W1AW 599 12\n");
        contents = QByteArray("START-OF-LOG: 3.0\nCONTEST: SERIAL-SPRINT\nCALLSIGN: SP9TEST\n")
            + row + row
            + QByteArray("QSO: 7025 CW 2026-10-20 1012 SP9TEST 599 008 W2XYZ 599 12\nEND-OF-LOG:\n");
    }
    QCOMPARE(file.write(contents), contents.size());
    file.close();
    const int originalLogs = m_repository->contests().size();
    auto *selector = m_window->findChild<QComboBox *>(QStringLiteral("contestSelector"));
    const qint64 originalId = selector->currentData().toLongLong();
    QString error;
    if (scenario == QLatin1String("database-error")) {
        QSqlQuery query(QSqlDatabase::database(m_connectionName));
        QVERIFY(query.exec(QStringLiteral(
            "CREATE TRIGGER fail_import BEFORE INSERT ON qsos "
            "WHEN NEW.callsign = 'W2XYZ' BEGIN SELECT RAISE(ABORT, 'import test failure'); END")));
    } else if (!newLog) {
        const auto contests = m_repository->contests();
        const auto current = std::find_if(contests.cbegin(), contests.cend(),
            [originalId](const Contest &contest) { return contest.id == originalId; });
        QVERIFY(current != contests.cend());
        QVERIFY(m_repository->setSynchronizationEnabled(current->logUuid, true, &error));
    }

    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, true);
    bool destinationSeen = false;
    bool propertiesSeen = false;
    bool confirmationSeen = false;
    QString failure;
    QTimer driver;
    driver.setInterval(20);
    connect(&driver, &QTimer::timeout, this, [&] {
        auto *modal = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (modal == nullptr) {
            return;
        }
        if (auto *picker = qobject_cast<QFileDialog *>(modal)) {
            if (!picker->property("importTestSelected").toBool()) {
                picker->setProperty("importTestSelected", true);
                picker->setDirectory(QFileInfo(path).absolutePath());
                const QString selectedPath = picker->objectName() == QLatin1String("newLogFileDialog")
                    ? (scenario == QLatin1String("file-error")
                        ? QSqlDatabase::database(m_connectionName).databaseName()
                        : m_dataDir.filePath(m_connectionName + QStringLiteral("-import.sqlite")))
                    : path;
                QTimer::singleShot(150, picker, [picker, selectedPath] {
                    picker->findChild<QLineEdit *>(QStringLiteral("fileNameEdit"))->setText(selectedPath);
                    QMetaObject::invokeMethod(picker, "accept", Qt::DirectConnection);
                });
            }
        } else if (modal->objectName() == QLatin1String("logImportDestinationDialog")) {
            destinationSeen = true;
            auto *choice = modal->findChild<QComboBox *>(QStringLiteral("logImportDestination"));
            choice->setCurrentIndex(choice->findData(newLog));
            modal->accept();
        } else if (auto *properties = qobject_cast<NewLogDialog *>(modal)) {
            propertiesSeen = true;
            properties->selectContest(QStringLiteral("serial-sprint"));
            properties->findChild<QLineEdit *>(QStringLiteral("newLogName"))
                ->setText(QStringLiteral("Imported test log"));
            properties->accept();
        } else if (auto *box = qobject_cast<QMessageBox *>(modal)) {
            if (box->windowTitle() == QLatin1String("Confirm log import")) {
                confirmationSeen = true;
                box->button(scenario == QLatin1String("cancel") ? QMessageBox::No
                                                              : QMessageBox::Yes)->click();
            } else {
                failure = box->text();
                box->accept();
            }
        } else {
            failure = QStringLiteral("Unexpected modal dialog");
            modal->reject();
        }
    });
    driver.start();
    auto *action = m_window->findChild<QAction *>(QStringLiteral("importLogAction"));
    QVERIFY(action != nullptr);
    action->trigger();
    driver.stop();
    QVERIFY(destinationSeen);
    QCOMPARE(propertiesSeen, newLog);
    if (scenario == QLatin1String("success")) {
        QVERIFY2(failure.isEmpty(), qPrintable(failure));
        QVERIFY(confirmationSeen);
        const qint64 targetId = selector->currentData().toLongLong();
        if (newLog) {
            QCOMPARE(m_repository->contests().size(), 1);
            QVERIFY(m_repository->isStandaloneLog());
        } else {
            QCOMPARE(targetId, originalId);
        }
        const auto qsos = m_repository->qsosForContest(targetId, 0, &error);
        QCOMPARE(qsos.size(), 2);
        QCOMPARE(table()->rowCount(), 2);
        QVERIFY(message().contains(QStringLiteral("skipped 1")));
        QVERIFY(qsos.first().timestampUtc.date() == QDate(2026, 10, 20));
        if (!newLog) {
            QCOMPARE(m_repository->syncOutbox(qsos.first().logUuid, false, &error).size(), 2);
        }
        // A second import must not add the same records again.
        newLog = false;
        failure.clear();
        driver.start();
        action->trigger();
        driver.stop();
        QVERIFY(failure.contains(QStringLiteral("already exist")));
        QCOMPARE(m_repository->qsosForContest(targetId).size(), 2);
    } else {
        QCOMPARE(selector->currentData().toLongLong(), originalId);
        QCOMPARE(m_repository->contests().size(), originalLogs);
        QVERIFY(m_repository->qsosForContest(originalId).isEmpty());
        if (scenario == QLatin1String("database-error")) {
            QVERIFY2(failure.contains(QStringLiteral("import test failure")), qPrintable(failure));
        } else if (scenario == QLatin1String("file-error")) {
            QVERIFY2(failure.contains(QStringLiteral("new log file")), qPrintable(failure));
        } else if (scenario == QLatin1String("invalid")) {
            QVERIFY(!failure.isEmpty());
            QVERIFY(!confirmationSeen);
        } else {
            QVERIFY(failure.isEmpty());
            QVERIFY(confirmationSeen);
        }
    }
}

void MainWindowUiTest::newLogActionCreatesLogWithStationCallsign()
{
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, true);
    AppearanceOverrides appearance;
    appearance[QStringLiteral("entryA")].fontPointSizes.insert(QStringLiteral("callsign"), 24);
    appearance[QStringLiteral("entryA")].colors.insert(QStringLiteral("background"), QColor("#17293B"));
    QString appearanceError;
    QVERIFY(m_window->applyAppearanceOverrides(appearance, appearanceError));
    QSettings localSettings;
    QVERIFY2(saveAppearanceSettings(localSettings, m_window->appearancePanels(), appearance, appearanceError),
             qPrintable(appearanceError));
    const QString scpPath = m_dataDir.filePath(m_connectionName + QStringLiteral("-master.scp"));
    {
        QFile scp(scpPath);
        QVERIFY(scp.open(QIODevice::WriteOnly));
        scp.write("SP9PORTABLE\nW1AW\n");
    }
    QSettings().setValue(QStringLiteral("supportData/masterCpyFiles"), QStringList{scpPath});
    auto *action = m_window->findChild<QAction *>(QStringLiteral("newLogAction"));
    QVERIFY(action != nullptr);
    bool dialogSeen = false;
    const QString fileName = QStringLiteral("SN9X CQ WW DX Contest");
    const QString filePath = m_dataDir.filePath(m_connectionName + QLatin1Char('-') + fileName
                                               + QStringLiteral(".lcl"));
    runWhenModalAppears([this, &dialogSeen, filePath](QDialog *dialog) {
        auto *newLog = qobject_cast<NewLogDialog *>(dialog);
        if (newLog == nullptr) {
            dialog->reject();
            return;
        }
        dialogSeen = true;
        auto *callsign = dialog->findChild<QLineEdit *>(QStringLiteral("newLogCallsign"));
        QCOMPARE(callsign->text(), QStringLiteral("SP9TEST"));
        auto *filter = dialog->findChild<QLineEdit *>(QStringLiteral("newLogContestFilter"));
        filter->setText(QStringLiteral("CQ WW"));
        auto *list = dialog->findChild<QListWidget *>(QStringLiteral("newLogContestList"));
        QVERIFY(list->count() >= 2);
        QVERIFY(newLog->selectContest(QStringLiteral("cqww-cw")));
        callsign->setText(QStringLiteral("SN9X"));
        dialog->findChild<QLineEdit *>(QStringLiteral("newLogSent_zone"))
            ->setText(QStringLiteral("15"));
        dialog->findChild<QComboBox *>(QStringLiteral("newLogCategoryPower"))
            ->setCurrentText(QStringLiteral("LOW"));
        runWhenModalAppears([filePath](QDialog *picker) {
            auto *fileDialog = qobject_cast<QFileDialog *>(picker);
            QVERIFY(fileDialog != nullptr);
            QCOMPARE(fileDialog->objectName(), QStringLiteral("newLogFileDialog"));
            QCOMPARE(fileDialog->defaultSuffix(), QStringLiteral("lcl"));
            QVERIFY(fileDialog->selectedFiles().first().endsWith(QStringLiteral(".lcl")));
            fileDialog->findChild<QLineEdit *>(QStringLiteral("fileNameEdit"))
                ->setText(filePath.left(filePath.size() - 4));
            QMetaObject::invokeMethod(fileDialog, "accept", Qt::DirectConnection);
        });
        dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
    });
    action->trigger();
    QVERIFY(dialogSeen);

    auto *selector = m_window->findChild<QComboBox *>(QStringLiteral("contestSelector"));
    QCOMPARE(selector->currentText(), QFileInfo(filePath).completeBaseName());
    QCOMPARE(m_repository->databasePath(), filePath);
    QFile logFile(filePath);
    QVERIFY(logFile.open(QIODevice::ReadOnly));
    QCOMPARE(logFile.read(16), QByteArray("SQLite format 3\0", 16));
    QVERIFY(m_repository->isStandaloneLog());
    QCOMPARE(m_repository->contests().size(), 1);
    QCOMPARE(m_repository->contests().first().stationCallsign, QStringLiteral("SN9X"));
    QCOMPARE(m_repository->contests().first().properties.value(QStringLiteral("CATEGORY-POWER")),
             QStringLiteral("LOW"));
    QCOMPARE(sentEdit(QStringLiteral("zone"))->text(), QStringLiteral("15"));
    QVERIFY(m_window->appearanceOverrides() == appearance);
    QCOMPARE(callEdit()->font().pointSize(), 24);
    QCOMPARE(panelA()->palette().color(QPalette::Window), QColor("#17293B"));
    for (const QString &key : m_repository->logSettings().keys()) {
        QVERIFY2(!key.startsWith(QLatin1String("ui/appearance/")), qPrintable(key));
    }
}

void MainWindowUiTest::openLogActionOpensIndependentFile()
{
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, true);
    auto *selector = m_window->findChild<QComboBox *>(QStringLiteral("contestSelector"));

    QVERIFY(selector != nullptr);
    QVERIFY(!selector->isVisible());
    auto *action = m_window->findChild<QAction *>(QStringLiteral("openLogAction"));
    QVERIFY(action != nullptr);
    QFile source(QStringLiteral(":/contests/serial-sprint.yaml"));
    QVERIFY(source.open(QIODevice::ReadOnly));
    const QString yaml = QString::fromUtf8(source.readAll());
    ContestDefinition definition;
    QString error;
    QVERIFY2(ContestDefinitionLoader().loadText(yaml, {}, definition, &error),
             qPrintable(error));
    const QString filePath = m_dataDir.filePath(m_connectionName + QStringLiteral("-opened.lcl"));
    {
        SqliteRepository candidate{QSqlDatabase()};
        Contest log;
        log.stationCallsign = QStringLiteral("SN9FILE");
        const QVariantMap settings{
            {QStringLiteral("station/operatorCallsign"), QStringLiteral("SP9OP")},
            {QStringLiteral("cw/functionKeys/F1/label"), QStringLiteral("Portable CQ")},
            {QStringLiteral("cw/functionKeys/F1/text"), QStringLiteral("CQ {OPERATOR}")}};
        const QMap<QString, QByteArray> assets{
            {QStringLiteral("support/master/test"), QByteArray("W1AW\nSP9SCP\n")},
            {QStringLiteral("support/cty"), QByteArray("Poland: 15: 28: EU: 52: -18: -1: SP:\n SP;\n")}};
        QVERIFY2(candidate.createLogFile(filePath, definition, yaml, log, settings, assets,
                                          {}, &error), qPrintable(error));
    }
    bool dialogSeen = false;
    runWhenModalAppears([&](QDialog *dialog) {
        QCOMPARE(dialog->objectName(), QStringLiteral("openLogFileDialog"));
        dialogSeen = true;
        auto *picker = qobject_cast<QFileDialog *>(dialog);
        QVERIFY(picker != nullptr);
        QVERIFY(picker->nameFilters().first().contains(QStringLiteral("*.lcl")));
        QVERIFY(picker->nameFilters().first().contains(QStringLiteral("*.sqlite")));
        picker->findChild<QLineEdit *>(QStringLiteral("fileNameEdit"))->setText(filePath);
        QMetaObject::invokeMethod(picker, "accept", Qt::DirectConnection);
    });
    action->trigger();
    QVERIFY(dialogSeen);
    QCOMPARE(m_repository->databasePath(), filePath);
    QCOMPARE(m_repository->contests().size(), 1);
    QCOMPARE(selector->currentData().toLongLong(), qint64(1));
    QCOMPARE(QSettings().value(QStringLiteral("session/logFile")).toString(), filePath);
    auto *label = m_window->findChild<QLabel *>(QStringLiteral("openLogLabel"));
    QVERIFY(label != nullptr);
    QCOMPARE(label->text(), QFileInfo(filePath).completeBaseName());
    QVERIFY(m_window->findChild<QLabel *>(QStringLiteral("topStatus"))->text()
                .contains(QStringLiteral("SN9FILE (SP9OP)")));
    auto *functionKey = m_window->findChild<QPushButton *>(QStringLiteral("functionKey1"));
    QVERIFY(functionKey != nullptr);
    QVERIFY(functionKey->text().contains(QStringLiteral("Portable CQ")));
    QCOMPARE(m_repository->logAssets().value(QStringLiteral("support/master/test")),
             QByteArray("W1AW\nSP9SCP\n"));
    auto *allowDupes = m_window->findChild<QAction *>(QStringLiteral("allowDupeLoggingAction"));
    allowDupes->setChecked(true);
    QVERIFY(m_repository->logSettings().value(QStringLiteral("operating/allowDupeLogging")).toBool());
    QVERIFY(!QSettings().value(QStringLiteral("operating/allowDupeLogging"), false).toBool());
    m_window->close();
    m_window.reset();
    QSettings().remove(QStringLiteral("supportData"));
    m_window = std::make_unique<MainWindow>(*m_repository);
    m_window->show();
    QVERIFY(m_window->findChild<QAction *>(QStringLiteral("allowDupeLoggingAction"))->isChecked());
       QVERIFY(m_window->findChild<QLabel *>(QStringLiteral("topStatus"))->text()
                .contains(QStringLiteral("SN9FILE (SP9OP)")));
    callEdit()->setText(QStringLiteral("SP9"));
    QCoreApplication::processEvents();
    auto *partial = m_window->findChild<QListWidget *>(QStringLiteral("checkPartial"));
    QVERIFY(partial != nullptr);
    QCOMPARE(partial->count(), 1);
    QCOMPARE(partial->item(0)->text(), QStringLiteral("SP9SCP"));
}

void MainWindowUiTest::cancellingFileDialogsPreservesOpenLog()
{
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, true);
    const QString originalPath = m_repository->databasePath();
    const auto originalLogs = m_repository->contests();
    auto *newAction = m_window->findChild<QAction *>(QStringLiteral("newLogAction"));
    runWhenModalAppears([this](QDialog *dialog) {
        auto *properties = qobject_cast<NewLogDialog *>(dialog);
        QVERIFY(properties != nullptr);
        QVERIFY(properties->selectContest(QStringLiteral("serial-sprint")));
        runWhenModalAppears([](QDialog *picker) {
            QCOMPARE(picker->objectName(), QStringLiteral("newLogFileDialog"));
            picker->reject();
        });
        properties->accept();
    });
    newAction->trigger();
    QCOMPARE(m_repository->databasePath(), originalPath);
    QCOMPARE(m_repository->contests().size(), originalLogs.size());
    auto *openAction = m_window->findChild<QAction *>(QStringLiteral("openLogAction"));
    runWhenModalAppears([](QDialog *picker) { picker->reject(); });
    openAction->trigger();
    QCOMPARE(m_repository->databasePath(), originalPath);
    const QString invalidPath = m_dataDir.filePath(m_connectionName + QStringLiteral("-invalid.sqlite"));
    {
        QFile invalid(invalidPath);
        QVERIFY(invalid.open(QIODevice::WriteOnly));
        invalid.write("not a database");
    }
    bool errorShown = false;
    runWhenModalAppears([this, invalidPath, &errorShown](QDialog *dialog) {
        auto *picker = qobject_cast<QFileDialog *>(dialog);
        QVERIFY(picker != nullptr);
        picker->findChild<QLineEdit *>(QStringLiteral("fileNameEdit"))->setText(invalidPath);
        runWhenModalAppears([&errorShown](QDialog *message) {
            auto *box = qobject_cast<QMessageBox *>(message);
            QVERIFY(box != nullptr);
            QCOMPARE(box->windowTitle(), QStringLiteral("Unable to open log"));
            errorShown = true;
            box->accept();
        });
        QMetaObject::invokeMethod(picker, "accept", Qt::DirectConnection);
    });
    openAction->trigger();
    QVERIFY(errorShown);
    QCOMPARE(m_repository->databasePath(), originalPath);
    QCOMPARE(m_repository->contests().size(), originalLogs.size());
}

void MainWindowUiTest::startsWithoutImplicitLog()
{
    m_window.reset();
    QSqlQuery query(QSqlDatabase::database(m_connectionName));
    QVERIFY(query.exec(QStringLiteral("DELETE FROM contests")));
    m_window = std::make_unique<MainWindow>(*m_repository);
    m_window->show();
    QVERIFY(m_repository->contests().isEmpty());
    auto *selector = m_window->findChild<QComboBox *>(QStringLiteral("contestSelector"));
    QCOMPARE(selector->count(), 0);
    QCOMPARE(selector->currentIndex(), -1);
    QVERIFY(m_window->findChild<QAction *>(QStringLiteral("newLogAction"))->isEnabled());
    QVERIFY(m_window->findChild<QAction *>(QStringLiteral("openLogAction"))->isEnabled());
}

QTEST_MAIN(MainWindowUiTest)
#include "test_main_window_ui.moc"

void MainWindowUiTest::appearanceOperatingModesKeepIndependentPanels_data()
{
    QTest::addColumn<int>("mode");
    QTest::addColumn<bool>("dark");
    for (int mode = 0; mode < 3; ++mode) {
        for (bool dark : {false, true}) {
            const QByteArray name = QByteArray::number(mode) + (dark ? "-dark-32pt" : "-light-8pt");
            QTest::newRow(name.constData()) << mode << dark;
        }
    }
}

void MainWindowUiTest::appearanceOperatingModesKeepIndependentPanels()
{
    QFETCH(int, mode);
    QFETCH(bool, dark);
    QMap<QString, QWidget *> roots;
    for (const auto &panel : m_window->appearancePanels()) {
        roots.insert(panel.id, panel.widget);
    }
    auto *callB = m_window->findChild<QLineEdit *>(QStringLiteral("callsignInputB"));
    const QFont originalA = callEdit()->font();
    const QFont originalB = callB->font();
    for (int radio = 0; radio < 2; ++radio) {
        RadioSnapshot snapshot;
        snapshot.state = ConnectionState::Connected;
        snapshot.frequencyHz = radio == 0 ? 14'025'000 : 7'025'000;
        snapshot.mode = QStringLiteral("CW");
        snapshot.dualVfoSupported = true;
        snapshot.dualReceiveSupported = true;
        snapshot.vfos = {
            {QStringLiteral("A"), 0, snapshot.frequencyHz, QStringLiteral("CW"), ConnectionState::Connected},
            {QStringLiteral("B"), 1, 7'025'000, QStringLiteral("CW"), ConnectionState::Connected}};
        QVERIFY(QMetaObject::invokeMethod(m_window.get(), "updateRadioSnapshotForRadio",
                                         Q_ARG(int, radio), Q_ARG(logger::RadioSnapshot, snapshot)));
    }
    auto *so2v = m_window->findChild<QCheckBox *>(QStringLiteral("so2vToggle"));
    auto *so2r = m_window->findChild<QCheckBox *>(QStringLiteral("so2rToggle"));
    if (mode == 1) {
        so2v->setChecked(true);
    } else if (mode == 2) {
        so2r->setChecked(true);
    }
    QCOMPARE(roots.value(QStringLiteral("entryB"))->isVisible(), mode != 0);
    for (int band = 0; band < 2; ++band) {
        Spot spot;
        spot.callsign = band == 0 ? QStringLiteral("DL1SPOT") : QStringLiteral("K1SPOT");
        spot.band = band == 0 ? QStringLiteral("40m") : QStringLiteral("20m");
        spot.frequencyHz = band == 0 ? 7'025'000 : 14'025'000;
        spot.mode = QStringLiteral("CW");
        spot.spotter = QStringLiteral("SP9TEST");
        spot.comment = QStringLiteral("CQ TEST");
        spot.source = QStringLiteral("test");
        spot.timestampUtc = QDateTime::currentDateTimeUtc();
        QVERIFY(QMetaObject::invokeMethod(m_window.get(), "receiveSpot", Q_ARG(logger::Spot, spot)));
    }
    auto *mainMap = m_window->findChild<QTableWidget *>(QStringLiteral("dxBandmap"));
    auto *radioMap = m_window->findChild<QTableWidget *>(QStringLiteral("dxBandmapRadioA"));
    QTRY_VERIFY(mainMap->rowCount() > 0);
    if (mode != 0) {
        QTRY_VERIFY(radioMap->rowCount() > 0);
    }
    auto *summaryDock = m_window->findChild<QDockWidget *>(QStringLiteral("summaryDock"));
    auto *clusterDock = m_window->findChild<QDockWidget *>(QStringLiteral("dxClusterDock"));
    QVERIFY(clusterDock != nullptr);
    summaryDock->setFloating(true);
    clusterDock->hide();
    const auto dockArea = m_window->dockWidgetArea(summaryDock);
    QVERIFY(QMetaObject::invokeMethod(m_window.get(), "showCwInput"));
    auto *cw = m_window->findChild<QLineEdit *>(QStringLiteral("cwMessageInput"));
    cw->setText(QStringLiteral("CQ TEST"));
    cw->setSelection(3, 4);
    QTRY_VERIFY(cw->hasFocus());
    const int cursor = cw->cursorPosition();
    const int sizeA = dark ? 32 : 8;
    const int sizeB = dark ? 8 : 32;
    const QColor backgroundA = dark ? QColor("#17293B") : QColor("#F0E8D0");
    const QColor backgroundB = dark ? QColor("#F0E8D0") : QColor("#17293B");
    const QColor foregroundA = dark ? Qt::white : Qt::black;
    const QColor foregroundB = dark ? Qt::black : Qt::white;
    AppearanceOverrides overrides;
    overrides[QStringLiteral("entryA")].colors = {
        {QStringLiteral("background"), backgroundA},
        {QStringLiteral("inputBackground"), backgroundA},
        {QStringLiteral("inputForeground"), foregroundA}};
    overrides[QStringLiteral("entryB")].colors = {
        {QStringLiteral("background"), backgroundB},
        {QStringLiteral("inputBackground"), backgroundB},
        {QStringLiteral("inputForeground"), foregroundB}};
    overrides[QStringLiteral("entryA")].fontPointSizes.insert(QStringLiteral("callsign"), sizeA);
    overrides[QStringLiteral("entryB")].fontPointSizes.insert(QStringLiteral("callsign"), sizeB);
    for (const QString &id : {QStringLiteral("bandmapA"), QStringLiteral("bandmapB")}) {
        const bool a = id.endsWith(QLatin1Char('A'));
        overrides[id].colors = {
            {QStringLiteral("background"), a ? backgroundA : backgroundB},
            {QStringLiteral("foreground"), a ? foregroundA : foregroundB},
            {QStringLiteral("multiplierForeground"), a ? foregroundA : foregroundB}};
        overrides[id].fontPointSizes.insert(QStringLiteral("text"), a ? sizeA : sizeB);
    }
    overrides[QStringLiteral("cwInput")].fontPointSizes.insert(QStringLiteral("text"), sizeA);
    QString error;
    QVERIFY2(m_window->applyAppearanceOverrides(overrides, error), qPrintable(error));
    QCoreApplication::processEvents();
    QCOMPARE(callEdit()->font().pointSize(), sizeA);
    QCOMPARE(callB->font().pointSize(), sizeB);
    QCOMPARE(callEdit()->palette().color(QPalette::Base), backgroundA);
    QCOMPARE(callB->palette().color(QPalette::Base), backgroundB);
    QCOMPARE(mainMap->palette().color(QPalette::Base), backgroundB);
    QCOMPARE(radioMap->palette().color(QPalette::Base), backgroundA);
    QCOMPARE(mainMap->item(0, 1)->foreground().color(), foregroundB);
    if (mode != 0) {
        QCOMPARE(radioMap->item(0, 1)->foreground().color(), foregroundA);
    }
    QCOMPARE(cw->text(), QStringLiteral("CQ TEST"));
    QCOMPARE(cw->selectedText(), QStringLiteral("TEST"));
    QCOMPARE(cw->cursorPosition(), cursor);
    QVERIFY(cw->hasFocus());
    QSettings settings;
    QVERIFY2(saveAppearanceSettings(settings, m_window->appearancePanels(), overrides, error), qPrintable(error));
    auto *dialog = appearanceEditor(QStringLiteral("entryA"));
    dialog->findChild<QPushButton *>(QStringLiteral("appearanceResetPanel"))->click();
    QCOMPARE(callEdit()->font(), originalA);
    QCOMPARE(callB->font().pointSize(), sizeB);
    dialog->findChild<QPushButton *>(QStringLiteral("appearanceResetAll"))->click();
    QCOMPARE(callB->font(), originalB);
    QVERIFY(m_window->appearanceOverrides().isEmpty());
    QVERIFY(summaryDock->isFloating());
    QCOMPARE(m_window->dockWidgetArea(summaryDock), dockArea);
    QVERIFY(clusterDock->isHidden());
    QCOMPARE(roots.value(QStringLiteral("entryB"))->isVisible(), mode != 0);
    QCOMPARE(cw->text(), QStringLiteral("CQ TEST"));
    QCOMPARE(cw->selectedText(), QStringLiteral("TEST"));
    dialog->reject();
    QVERIFY(m_window->appearanceOverrides() == overrides);
    QCOMPARE(callEdit()->font().pointSize(), sizeA);
    QCOMPARE(callB->font().pointSize(), sizeB);
    if (mode == 2) {
        so2r->setChecked(false);
        so2r->setChecked(true);
    } else {
        so2v->setChecked(mode == 0);
        so2v->setChecked(mode == 1);
    }
    QCOMPARE(roots.value(QStringLiteral("entryB"))->isVisible(), mode != 0);
    QCOMPARE(callEdit()->font().pointSize(), sizeA);
    QCOMPARE(callB->font().pointSize(), sizeB);
    QVERIFY(summaryDock->isFloating());
    QVERIFY(clusterDock->isHidden());
}

void MainWindowUiTest::appearanceSurvivesLogFileChanges()
{
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, true);
    QString error;
    QStringList paths;
    const QStringList definitions{QStringLiteral("serial-sprint"), QStringLiteral("cqww-cw")};
    const QStringList calls{QStringLiteral("W1ONE"), QStringLiteral("DL1TWO")};
    for (int index = 0; index < definitions.size(); ++index) {
        QFile source(QStringLiteral(":/contests/%1.yaml").arg(definitions.at(index)));
        QVERIFY(source.open(QIODevice::ReadOnly));
        const QString yaml = QString::fromUtf8(source.readAll());
        ContestDefinition definition;
        QVERIFY2(ContestDefinitionLoader().loadText(yaml, {}, definition, &error), qPrintable(error));
        const QString path = m_dataDir.filePath(
            m_connectionName + QLatin1Char('-') + definitions.at(index) + QStringLiteral(".sqlite"));
        Qso qso;
        qso.contestId = 1;
        qso.stationCallsign = QStringLiteral("SP9TEST");
        qso.callsign = calls.at(index);
        qso.band = QStringLiteral("40m");
        qso.mode = QStringLiteral("CW");
        qso.frequencyHz = 7'025'000;
        qso.timestampUtc = QDateTime::currentDateTimeUtc();
        qso.points = 2;
        qso.sentExchange = index == 0 ? QStringLiteral("1") : QStringLiteral("599 15");
        qso.receivedExchange = index == 0 ? QStringLiteral("1") : QStringLiteral("599 14");
        Contest log;
        log.stationCallsign = QStringLiteral("SP9TEST");
        SqliteRepository candidate{QSqlDatabase()};
        QVERIFY2(candidate.createLogFile(path, definition, yaml, log, {}, {}, {qso}, &error),
                 qPrintable(error));
        paths.append(path);
    }
    AppearanceOverrides committed;
    committed[QStringLiteral("entryA")].fontPointSizes = {
        {QStringLiteral("callsign"), 24}, {QStringLiteral("receivedExchange"), 22}};
    committed[QStringLiteral("entryB")].fontPointSizes.insert(QStringLiteral("callsign"), 20);
    committed[QStringLiteral("summary")].fontPointSizes = {
        {QStringLiteral("text"), 32}, {QStringLiteral("header"), 32}};
    committed[QStringLiteral("summary")].colors = {
        {QStringLiteral("background"), QColor("#17293B")}, {QStringLiteral("foreground"), Qt::white}};
    QVERIFY(m_window->applyAppearanceOverrides(committed, error));
    QSettings settings;
    QVERIFY2(saveAppearanceSettings(settings, m_window->appearancePanels(), committed, error), qPrintable(error));
    auto *dialog = appearanceEditor(QStringLiteral("entryA"));
    dialog->findChild<QSpinBox *>(QStringLiteral("appearanceFont_callsign"))->setValue(28);
    const auto draft = m_window->appearanceOverrides();
    for (int index = 0; index < paths.size(); ++index) {
        runWhenModalAppears([path = paths.at(index)](QDialog *modal) {
            auto *picker = qobject_cast<QFileDialog *>(modal);
            QVERIFY(picker != nullptr);
            QCOMPARE(picker->objectName(), QStringLiteral("openLogFileDialog"));
            picker->findChild<QLineEdit *>(QStringLiteral("fileNameEdit"))->setText(path);
            QVERIFY(QMetaObject::invokeMethod(picker, "accept", Qt::DirectConnection));
        });
        m_window->findChild<QAction *>(QStringLiteral("openLogAction"))->trigger();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCOMPARE(m_repository->databasePath(), paths.at(index));
        QCOMPARE(table()->rowCount(), 1);
        QCOMPARE(table()->item(0, 5)->text(), calls.at(index));
        QVERIFY(m_window->appearanceOverrides() == draft);
        QCOMPARE(m_window->findChild<AppearanceDialog *>(), dialog);
        QCOMPARE(callEdit()->font().pointSize(), 28);
        QCOMPARE(m_window->findChild<QLineEdit *>(QStringLiteral("callsignInputB"))->font().pointSize(), 20);
        QCOMPARE(exchangeEdit(index == 0 ? QStringLiteral("serial") : QStringLiteral("zone"))->font().pointSize(), 22);
        auto *summary = m_window->findChild<QTableWidget *>(QStringLiteral("summaryTable"));
        QCOMPARE(summary->font().pointSize(), 32);
        QCOMPARE(summary->palette().color(QPalette::Base), QColor("#17293B"));
        for (const QString &key : m_repository->logSettings().keys()) {
            QVERIFY2(!key.startsWith(QLatin1String("ui/appearance/")), qPrintable(key));
        }
        QCOMPARE(QSettings().value(QStringLiteral("ui/appearance/entryA/callsignPointSize")).toInt(), 24);
    }
    dialog->reject();
    QVERIFY(m_window->appearanceOverrides() == committed);
    QCOMPARE(callEdit()->font().pointSize(), 24);
    QVERIFY(m_window->close());
    m_window.reset();
    m_window = std::make_unique<MainWindow>(*m_repository);
    m_window->show();
    QVERIFY(m_window->appearanceOverrides() == committed);
    QCOMPARE(callEdit()->font().pointSize(), 24);
    QCOMPARE(table()->item(0, 5)->text(), calls.last());
    QCoreApplication::processEvents();
    auto *summaryDock = m_window->findChild<QDockWidget *>(QStringLiteral("summaryDock"));
    auto *clusterDock = m_window->findChild<QDockWidget *>(QStringLiteral("dxClusterDock"));
    QVERIFY(summaryDock != nullptr);
    QVERIFY(clusterDock != nullptr);
    summaryDock->setFloating(true);
    clusterDock->hide();
    m_window->findChild<QAction *>(QStringLiteral("resetLayoutAction"))->trigger();
    QVERIFY(!summaryDock->isFloating());
    QVERIFY(clusterDock->isVisible());
    QVERIFY(m_window->appearanceOverrides() == committed);
    QCOMPARE(callEdit()->font().pointSize(), 24);
    QCOMPARE(m_window->findChild<QTableWidget *>(QStringLiteral("summaryTable"))->font().pointSize(), 32);
}

void MainWindowUiTest::appearanceGeometryAtFontLimits_data()
{
    QTest::addColumn<int>("pointSize");
    QTest::newRow("8pt") << 8;
    QTest::newRow("32pt") << 32;
}

void MainWindowUiTest::appearanceGeometryAtFontLimits()
{
    QFETCH(int, pointSize);
    enterQso(QStringLiteral("W1AW"), QStringLiteral("599"), QStringLiteral("1"));
    auto *summaryDock = m_window->findChild<QDockWidget *>(QStringLiteral("summaryDock"));
    QVERIFY(summaryDock != nullptr);
    summaryDock->setFloating(true);
    AppearanceOverrides overrides;
    for (const auto &panel : m_window->appearancePanels()) {
        for (auto font = panel.defaultFonts.cbegin(); font != panel.defaultFonts.cend(); ++font) {
            overrides[panel.id].fontPointSizes.insert(font.key(), pointSize);
        }
    }
    callEdit()->setText(QStringLiteral("SP9DRAFT"));
    callEdit()->setSelection(2, 4);
    const int cursor = callEdit()->cursorPosition();
    QString error;
    QVERIFY2(m_window->applyAppearanceOverrides(overrides, error), qPrintable(error));
    summaryDock->resize(340, 220);
    auto *cw = m_window->findChild<QWidget *>(QStringLiteral("cwInputWindow"));
    cw->show();
    cw->resize(320, 130);
    QCoreApplication::processEvents();
    QCOMPARE(callEdit()->text(), QStringLiteral("SP9DRAFT"));
    QCOMPARE(callEdit()->cursorPosition(), cursor);
    QCOMPARE(callEdit()->selectedText(), QStringLiteral("9DRA"));
    QVERIFY(summaryDock->isFloating());
    QVERIFY(m_window->findChild<QLineEdit *>(QStringLiteral("callsignInputB"))->isHidden()
            || !m_window->findChild<QLineEdit *>(QStringLiteral("callsignInputB"))->isVisible());
    for (const char *name : {"recentQsos", "summaryTable", "dxBandmap", "neededSummary"}) {
        auto *view = m_window->findChild<QTableWidget *>(QString::fromLatin1(name));
        QVERIFY2(view != nullptr, name);
        QCOMPARE(view->font().pointSize(), pointSize);
        QVERIFY(view->verticalHeader()->defaultSectionSize() >= view->fontMetrics().height() + 2);
        QVERIFY(view->horizontalHeader()->height() >= view->horizontalHeader()->fontMetrics().height());
    }
    for (QLineEdit *edit : {sentEdit(QStringLiteral("serial")), exchangeEdit(QStringLiteral("serial"))}) {
        QVERIFY(edit != nullptr);
        QVERIFY(edit->width() >= edit->fontMetrics().horizontalAdvance(QLatin1Char('W'))
                                     * edit->property("appearanceCharacters").toInt() + 4);
    }
    auto *band = m_window->findChild<QComboBox *>(QStringLiteral("bandSelectorA"));
    QVERIFY(band->width() >= band->fontMetrics().horizontalAdvance(QStringLiteral("40m")) + 16);
    auto *info = panelA()->findChild<QLabel *>(QStringLiteral("callInfoA"));
    QVERIFY(info->height() >= info->fontMetrics().height());
    if (pointSize == 32) {
        auto *summary = m_window->findChild<QTableWidget *>(QStringLiteral("summaryTable"));
        QTRY_VERIFY(summary->horizontalScrollBar()->maximum() > 0);
        QVERIFY(summary->horizontalScrollBar()->isVisible());
        auto *cwScroll = cw->findChild<QScrollArea *>(QStringLiteral("appearanceScrollArea"));
        QVERIFY(cwScroll != nullptr);
        QTRY_VERIFY(cwScroll->horizontalScrollBar()->maximum() > 0
                    || cwScroll->verticalScrollBar()->maximum() > 0);
        auto *entryScroll = panelA()->findChild<QScrollArea *>(QStringLiteral("appearanceScrollArea"));
        QVERIFY(entryScroll != nullptr);
        QTRY_VERIFY(entryScroll->horizontalScrollBar()->maximum() > 0);
        entryScroll->horizontalScrollBar()->setValue(entryScroll->horizontalScrollBar()->maximum());
        QCoreApplication::processEvents();
        auto *logButton = panelA()->findChild<QPushButton *>(QStringLiteral("logQsoA"));
        QVERIFY(entryScroll->viewport()->rect().intersects(
            QRect(logButton->mapTo(entryScroll->viewport(), QPoint()), logButton->size())));
    }
    overrides[QStringLiteral("recentQsos")].fontPointSizes = {
        {QStringLiteral("text"), 8}, {QStringLiteral("header"), 32}, {QStringLiteral("invalid"), 32}};
    QVERIFY(m_window->applyAppearanceOverrides(overrides, error));
    runWhenModalAppears([](QDialog *dialog) {
        auto *question = qobject_cast<QMessageBox *>(dialog);
        QVERIFY(question != nullptr);
        question->button(QMessageBox::Yes)->click();
    });
    QVERIFY(QMetaObject::invokeMethod(m_window.get(), "setSelectedQsoInvalid",
                                     Q_ARG(int, 0), Q_ARG(bool, true)));
    QCoreApplication::processEvents();
    QCOMPARE(table()->font().pointSize(), 8);
    QCOMPARE(table()->item(0, 5)->font().pointSize(), 32);
    QVERIFY(table()->verticalHeader()->defaultSectionSize()
            >= QFontMetrics(table()->item(0, 5)->font()).height() + 2);
    QVERIFY(table()->horizontalHeader()->height() >= table()->horizontalHeader()->fontMetrics().height());
    if (pointSize == 32) {
        QSettings settings;
        QVERIFY2(saveAppearanceSettings(settings, m_window->appearancePanels(), overrides, error), qPrintable(error));
        m_window.reset();
        m_window = std::make_unique<MainWindow>(*m_repository);
        m_window->show();
        auto *contest = m_window->findChild<QComboBox *>(QStringLiteral("contestSelector"));
        contest->setCurrentIndex(contest->findText(QStringLiteral("CQ WW"), Qt::MatchContains));
        QCoreApplication::processEvents();
        auto *summary = m_window->findChild<QTableWidget *>(QStringLiteral("summaryTable"));
        QCOMPARE(summary->horizontalHeader()->font().pointSize(), 32);
        for (int column = 0; column < summary->columnCount(); ++column) {
            QVERIFY(summary->columnWidth(column) >= summary->horizontalHeader()->fontMetrics()
                    .horizontalAdvance(summary->horizontalHeaderItem(column)->text()) + 8);
        }
    }
}

void MainWindowUiTest::appearancePainterGeometryAndHitTesting_data()
{
    appearanceGeometryAtFontLimits_data();
}

void MainWindowUiTest::appearancePainterGeometryAndHitTesting()
{
    QFETCH(int, pointSize);
    enterQso(QStringLiteral("SP9LOG"), QStringLiteral("599"), QStringLiteral("1"));
    for (const char *call : {"DL1LONG/P", "W1CLOSE"}) {
        Spot spot;
        spot.callsign = QString::fromLatin1(call);
        spot.frequencyHz = 7'150'000;
        spot.band = QStringLiteral("40m");
        spot.mode = QStringLiteral("CW");
        spot.spotter = QStringLiteral("K1ABC");
        spot.comment = QStringLiteral("CQ TEST");
        spot.timestampUtc = QDateTime::currentDateTimeUtc();
        spot.source = QStringLiteral("test");
        QVERIFY(QMetaObject::invokeMethod(m_window.get(), "receiveSpot", Q_ARG(logger::Spot, spot)));
    }
    auto *bandmap = m_window->findChild<QTableWidget *>(QStringLiteral("dxBandmap"));
    QTRY_COMPARE(bandmap->rowCount(), 2);
    auto *dock = m_window->findChild<QDockWidget *>(QStringLiteral("dxBandmapDock"));
    dock->setFloating(true);
    m_window->findChild<QCheckBox *>(QStringLiteral("bandmapViewSelector"))->setChecked(true);
    auto *axis = m_window->findChild<QWidget *>(QStringLiteral("dxBandmapFrequencyAxis"));
    AppearanceOverrides overrides;
    const QColor normal("#DDAAFF"), selected("#55FFAA"), bar("#FF1188"), caption("#3388FF");
    overrides[QStringLiteral("bandmapB")].fontPointSizes.insert(QStringLiteral("axis"), pointSize);
    overrides[QStringLiteral("bandmapB")].colors = {
        {QStringLiteral("axisSpotForeground"), normal}, {QStringLiteral("multiplierForeground"), normal},
        {QStringLiteral("axisSelectedForeground"), selected}};
    overrides[QStringLiteral("rate")].fontPointSizes.insert(QStringLiteral("chart"), pointSize);
    overrides[QStringLiteral("rate")].colors = {
        {QStringLiteral("chartBar"), bar}, {QStringLiteral("chartForeground"), caption}};
    QString error;
    QVERIFY2(m_window->applyAppearanceOverrides(overrides, error), qPrintable(error));
    dock->resize(2 * axis->minimumWidth(), 600);
    QCoreApplication::processEvents();
    const QRectF plot = axis->contentsRect();
    QTest::mouseClick(axis, Qt::LeftButton, Qt::NoModifier,
                      QPoint(qRound(plot.left()), qRound(plot.center().y())));
    const QString first = axis->property("selectedKey").toString().section(QLatin1Char('|'), 0, 0);
    QVERIFY(!first.isEmpty());
    const QString other = first == QLatin1String("DL1LONG/P")
        ? QStringLiteral("W1CLOSE") : QStringLiteral("DL1LONG/P");
    const auto textPixel = [axis](const QColor &color) {
        QImage image(axis->size() * 2, QImage::Format_ARGB32_Premultiplied);
        image.setDevicePixelRatio(2);
        image.fill(Qt::transparent);
        axis->render(&image);
        for (int x = image.width() - 1; x > 2 * (axis->contentsRect().left() + 26); --x) {
            for (int y = 2 * axis->contentsRect().top(); y < 2 * axis->contentsRect().bottom(); ++y) {
                if (image.pixelColor(x, y) == color) {
                    return QPoint(x / 2, y / 2);
                }
            }
        }
        return QPoint(-1, -1);
    };
    const QPoint otherText = textPixel(normal);
    QVERIFY(otherText.x() >= 0);
    QTest::mouseClick(axis, Qt::LeftButton, Qt::NoModifier, otherText);
    QCOMPARE(axis->property("selectedKey").toString().section(QLatin1Char('|'), 0, 0), other);
    const QPoint selectedText = textPixel(selected);
    QVERIFY(selectedText.x() >= 0);
    QTest::mouseDClick(axis, Qt::LeftButton, Qt::NoModifier, selectedText);
    QCOMPARE(callEdit()->text(), other);
    const QPointF zoomPoint = QRectF(axis->contentsRect()).center();
    QWheelEvent wheel(zoomPoint, axis->mapToGlobal(zoomPoint.toPoint()), QPoint(), QPoint(0, 120),
                      Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(axis, &wheel);
    const auto lower = axis->property("viewLowerFrequencyHz");
    const auto upper = axis->property("viewUpperFrequencyHz");
    QCOMPARE(upper.toLongLong() - lower.toLongLong(), qint64(240'000));
    overrides[QStringLiteral("bandmapB")].fontPointSizes[QStringLiteral("axis")] = pointSize == 8 ? 32 : 8;
    QVERIFY(m_window->applyAppearanceOverrides(overrides, error));
    QCoreApplication::processEvents();
    QCOMPARE(axis->property("viewLowerFrequencyHz"), lower);
    QCOMPARE(axis->property("viewUpperFrequencyHz"), upper);
    QCOMPARE(axis->property("selectedKey").toString().section(QLatin1Char('|'), 0, 0), other);
    const QPoint resizedText = textPixel(selected);
    QVERIFY(resizedText.x() >= 0);
    callEdit()->clear();
    QTest::mouseDClick(axis, Qt::LeftButton, Qt::NoModifier, resizedText);
    QCOMPARE(callEdit()->text(), other);

    auto *rateDock = m_window->findChild<QDockWidget *>(QStringLiteral("rateDock"));
    rateDock->setFloating(true);
    rateDock->resize(300, 240);
    QCoreApplication::processEvents();
    auto *chart = m_window->findChild<QWidget *>(QStringLiteral("ratePaceChart"));
    QImage image(chart->size() * 2, QImage::Format_ARGB32_Premultiplied);
    image.setDevicePixelRatio(2);
    image.fill(Qt::transparent);
    chart->render(&image);
    const QRect bars(chart->contentsRect().topLeft() * 2, chart->contentsRect().size() * 2);
    const QRect text(0, bars.bottom() + 1, image.width(), image.height() - bars.bottom() - 1);
    QVERIFY(countColorPixels(image, bar, bars) > 0);
    QCOMPARE(countColorPixels(image, bar, text), 0);
    QCOMPARE(countColorPixels(image, caption, bars), 0);
    QVERIFY(countColorPixels(image, caption, text) > 0);
    const int captionHeight = chart->fontMetrics().boundingRect(
        QRect(0, 0, chart->width() - 8, 10000), Qt::TextWordWrap,
        QStringLiteral("QSO per 5 min — last hour")).height();
    QVERIFY(text.height() >= captionHeight * 2);
    QVERIFY(bars.height() >= 64);
}

void MainWindowUiTest::loggingStaysFastWithTwoThousandQsos()
{
    const auto call = [](int i) {
        return QStringLiteral("SP%1%2%3").arg(i % 10).arg(QChar('A' + (i / 10) % 26))
            .arg(QChar('A' + (i / 260) % 26));
    };
    auto *selector = m_window->findChild<QComboBox *>(QStringLiteral("contestSelector"));
    const qint64 contestId = selector->currentData().toLongLong();
    QString error;
    // Serial Sprint limits serials to three digits, so the bulk of the log is seeded directly.
    constexpr int seeded = 1900;
    QDateTime when = QDateTime::currentDateTimeUtc().addSecs(-4 * 3600);
    QVERIFY(QSqlDatabase::database(m_connectionName).transaction());
    for (int i = 0; i < seeded; ++i) {
        Qso qso;
        qso.contestId = contestId;
        qso.callsign = call(i + 100);
        qso.stationCallsign = QStringLiteral("SP9TEST");
        qso.band = QStringLiteral("40m");
        qso.mode = QStringLiteral("CW");
        qso.timestampUtc = when.addSecs(i);
        qso.frequencyHz = 7010000;
        qso.sentExchangeFields.insert(QStringLiteral("serial"),
                                      QString::number(i % 800 + 1));
        qso.receivedExchangeFields.insert(QStringLiteral("serial"),
                                          QString::number(i % 999 + 1));
        qso.sentExchange = qso.sentExchangeFields.value(QStringLiteral("serial"));
        qso.receivedExchange = qso.receivedExchangeFields.value(QStringLiteral("serial"));
        qso.points = 1;
        QVERIFY2(m_repository->saveQso(qso, &error), qPrintable(error));
    }
    QVERIFY(QSqlDatabase::database(m_connectionName).commit());
    QElapsedTimer refresh;
    refresh.start();
    selector->setCurrentIndex(0);
    selector->setCurrentIndex(selector->findText(QStringLiteral("Serial Sprint"),
                                                Qt::MatchContains));
    QCoreApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    panelA()->findChildren<QComboBox *>().first()->setCurrentText(QStringLiteral("40m"));
    qInfo() << "PERF reselect log with" << seeded << "QSOs:" << refresh.elapsed() << "ms";

    qint64 worst = 0, sum = 0;
    const int added = qMax(100, qEnvironmentVariableIntValue("PERF_ADD"));
    for (int i = 0; i < added; ++i) {
        QElapsedTimer t;
        t.start();
        enterQso(call(i), QString(), QString::number(900 + i % 99));
        const qint64 ms = t.elapsed();
        worst = qMax(worst, ms);
        sum += ms;
    }
    qInfo() << "PERF add with ~2000 QSOs: avg" << sum / double(added) << "ms, worst"
            << worst << "ms, rows" << table()->rowCount() << message();
    const auto stored = m_repository->qsosForContest(contestId, 0, &error);
    QCOMPARE(stored.size(), seeded + added);
#if defined(__SANITIZE_ADDRESS__) || defined(LOGGER_UI_ADDRESS_SANITIZER)
    // Instrumentation substantially increases UI and rendering costs.
    constexpr double maxAverageMs = 1500.0;
    constexpr qint64 maxPreviewMs = 15000;
#else
    constexpr double maxAverageMs = 500.0;
    constexpr qint64 maxPreviewMs = 5000;
#endif
    const double averageMs = sum / double(added);
    QVERIFY2(averageMs < maxAverageMs,
             qPrintable(QStringLiteral("average %1 ms exceeds limit %2 ms")
                            .arg(averageMs).arg(maxAverageMs)));

    table()->setCurrentCell(250, 5);
    table()->scrollToItem(table()->item(250, 5), QAbstractItemView::PositionAtTop);
    callEdit()->setText(QStringLiteral("SP9DRAFT"));
    callEdit()->setSelection(2, 4);
    m_window->activateWindow();
    callEdit()->setFocus();
    QCoreApplication::processEvents();
    QTRY_VERIFY(callEdit()->hasFocus());
    auto *item = table()->currentItem();
    const int scroll = table()->verticalScrollBar()->value();
    const int cursor = callEdit()->cursorPosition();
    const QString score = m_window->findChild<QLabel *>(QStringLiteral("finalScore"))->text();
    QList<int> widths;
    for (int column = 0; column < table()->columnCount(); ++column) {
        widths.append(table()->columnWidth(column));
    }
    QSqlQuery changes(QSqlDatabase::database(m_connectionName));
    QVERIFY(changes.exec(QStringLiteral("SELECT total_changes()")));
    QVERIFY(changes.next());
    const auto writes = changes.value(0);
    QSignalSpy resetSpy(table()->model(), &QAbstractItemModel::modelReset);
    QSignalSpy dataSpy(table()->model(), &QAbstractItemModel::dataChanged);
    AppearanceOverrides overrides;
    QElapsedTimer preview;
    preview.start();
    for (int index = 0; index < 32; ++index) {
        overrides[QStringLiteral("recentQsos")].colors[QStringLiteral("selectionBackground")] =
            QColor(20 + index, 40, 60);
        QVERIFY2(m_window->applyAppearanceOverrides(overrides, error), qPrintable(error));
    }
    QCOMPARE(dataSpy.count(), 0);
    for (int column = 0; column < widths.size(); ++column) {
        QCOMPARE(table()->columnWidth(column), widths.at(column));
    }
    const QString style = table()->styleSheet();
    for (int index = 0; index < 6; ++index) {
        const int size = index % 2 == 0 ? 8 : 32;
        overrides[QStringLiteral("recentQsos")].fontPointSizes = {
            {QStringLiteral("text"), size}, {QStringLiteral("header"), size}};
        overrides[QStringLiteral("entryA")].fontPointSizes[QStringLiteral("callsign")] = size;
        QVERIFY2(m_window->applyAppearanceOverrides(overrides, error), qPrintable(error));
        QCoreApplication::processEvents();
        QCOMPARE(table()->styleSheet(), style);
        QCOMPARE(table()->currentItem(), item);
        QCOMPARE(table()->verticalScrollBar()->value(), scroll);
        QCOMPARE(callEdit()->text(), QStringLiteral("SP9DRAFT"));
        QCOMPARE(callEdit()->cursorPosition(), cursor);
        QCOMPARE(callEdit()->selectionStart(), 2);
        QCOMPARE(callEdit()->selectedText(), QStringLiteral("9DRA"));
        QVERIFY(callEdit()->hasFocus());
    }
    const qint64 previewMs = preview.elapsed();
    qInfo() << "PERF 32 color + 6 font previews with ~2000 QSOs:" << previewMs << "ms";
    QVERIFY2(previewMs < maxPreviewMs,
             qPrintable(QStringLiteral("appearance previews took %1 ms; limit %2 ms")
                            .arg(previewMs).arg(maxPreviewMs)));
    QCOMPARE(resetSpy.count(), 0);
    QVERIFY(changes.exec(QStringLiteral("SELECT total_changes()")));
    QVERIFY(changes.next());
    QCOMPARE(changes.value(0), writes);
    QCOMPARE(m_window->findChild<QLabel *>(QStringLiteral("finalScore"))->text(), score);
    QCOMPARE(table()->item(250, 5), item);

    table()->scrollToBottom();
    for (int size : {8, 32}) {
        overrides[QStringLiteral("recentQsos")].fontPointSizes[QStringLiteral("text")] = size;
        overrides[QStringLiteral("entryA")].fontPointSizes[QStringLiteral("callsign")] = size;
        QVERIFY(m_window->applyAppearanceOverrides(overrides, error));
        QCoreApplication::processEvents();
        QCOMPARE(table()->verticalScrollBar()->value(), table()->verticalScrollBar()->maximum());
    }

    callEdit()->setText(QStringLiteral("SP"));
    auto *partial = m_window->findChild<QListWidget *>(QStringLiteral("checkPartial"));
    QVERIFY(partial->count() >= 200);
    auto *partialDock = m_window->findChild<QDockWidget *>(QStringLiteral("checkPartialDock"));
    partialDock->setFloating(true);
    partialDock->resize(300, 140);
    QCoreApplication::processEvents();
    auto *selected = partial->item(150);
    partial->setCurrentItem(selected);
    partial->scrollToItem(selected, QAbstractItemView::PositionAtTop);
    QCoreApplication::processEvents();
    QListWidgetItem *anchor = nullptr;
    for (int row = 0; row < partial->count(); ++row) {
        if (partial->visualItemRect(partial->item(row)).intersects(partial->viewport()->rect())) {
            anchor = partial->item(row);
            break;
        }
    }
    QVERIFY(anchor != nullptr);
    overrides[QStringLiteral("checkPartial")].fontPointSizes = {
        {QStringLiteral("text"), 8}, {QStringLiteral("item"), 32}};
    QVERIFY(m_window->applyAppearanceOverrides(overrides, error));
    QCoreApplication::processEvents();
    QCOMPARE(partial->currentItem(), selected);
    QVERIFY(partial->visualItemRect(anchor).intersects(partial->viewport()->rect()));
    QVERIFY(partial->visualItemRect(anchor).height() >= QFontMetrics(anchor->font()).height());
}
