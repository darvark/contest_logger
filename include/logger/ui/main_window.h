// SPDX-License-Identifier: GPL-3.0-only
/*
 * Copyright (C) 2026 Marcin SP6MI.
 */

#pragma once

#include "logger/cluster/dx_cluster_service.h"
#include "logger/contest/contest_definition_loader.h"
#include "logger/contest/contest_engine.h"
#include "logger/cw/cw_keyer_service.h"
#include "logger/data/central_repository.h"
#include "logger/data/log_exporter.h"
#include "logger/data/sqlite_repository.h"
#include "logger/data/support_data_parser.h"
#include "logger/domain/types.h"
#include "logger/network/sync_client.h"
#include "logger/network/sync_server.h"
#include "logger/network/n1mm_udp_broadcaster.h"
#include "logger/radio/otrsp_service.h"
#include "logger/radio/radio_service.h"
#include "logger/ui/appearance_panel.h"
#include "logger/ui/appearance_settings.h"

#include <QByteArray>
#include <QDateTime>
#include <QHash>
#include <QMainWindow>
#include <QMap>
#include <QSet>
#include <QVector>

#include <memory>
#include <functional>

class QAction;
class QMenu;
class QComboBox;
class QLabel;
class QLineEdit;
class QTableWidget;
class QHBoxLayout;
class QCheckBox;
class QComboBox;
class QTimer;
class QSpinBox;
class QFrame;
class QPushButton;
class QListWidget;
class QEvent;
class QDockWidget;
class QCloseEvent;
class QResizeEvent;
class QWidget;
class QNetworkAccessManager;

namespace logger {

struct NewLogContestOption;
class OnlineScorePublisher;
class GttyClient;
class AppearanceDialog;
class OtrspConfigDialog;

class MainWindow final : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(SqliteRepository &repository, QWidget *parent = nullptr,
                        QNetworkAccessManager *onlineScoreNetwork = nullptr);

    const QVector<AppearancePanel> &appearancePanels() const;
    bool applyAppearanceOverrides(const AppearanceOverrides &overrides, QString &error);
    QStringList appearanceWarnings() const;
    const AppearanceOverrides &appearanceOverrides() const;

protected:
    void closeEvent(QCloseEvent *event) override;
    void changeEvent(QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private slots:
    void configureOperator();
    void configureAppearance(const QString &panelId = {});
    void configureOperatorCallsign();
    void configureFunctionKeys();
    void configureEsmMessages();
    void configureRadio();
    void configureRadioB();
    void configureOtrsp();
    void exportCabrillo();
    void exportAdif();
    void importLog();
    void backupDatabase();
    void configureAutomaticBackups();
    void configureDxCluster();
    void configureNetworkConnection();
    void configureClientConnection(bool automatic = false);
    void completeRemoteLogMerge();
    void configureHostMode();
    void configureN1mmBroadcast();
    void configureOnlineScoreboard();
    void broadcastFullLogToN1mm();
    void manageQtc();
    void receiveQtc();
    void sendQtc();
    void importLocalLogToHost();
    void disconnectNetworkConnection();
    void showNetworkStatus();
    void disconnectDxClusters();
    void sendDxClusterCommand();
    void configureCwKeyer();
    void configureGtty();
    void selectContest(int index);
    void createNewLog();
    void openLog();
    void editLogProperties();
    void importContestDefinition();
    void restoreContestDefinitionVersion();
    void importCallHistory();
    void importMasterCpy();
    void importCtyDat();
    void restoreSupportDataVersion();
    void updateCallLookup(int vfo);
    void updateSentReportForMode(int vfo);
    void resetWindowLayout();
    void logQso();
    void editSelectedQso(int row, int column);
    void deleteSelectedQso(int row);
    void undoLastQsoChange();
    void rescoreContest();
    void setSelectedQsoInvalid(int row, bool invalid);
    void updateDupeIndicator();
    void updateDxClusterStatus(const logger::DxClusterStatus &status);
    void updateDxClusterStatus(logger::DxClusterController *controller,
                               const logger::DxClusterStatus &status);
    void receiveSpot(const logger::Spot &spot);
    void refreshBandmap();
    void rememberBandmapSelection(QTableWidget *bandmap, int row);
    void activateSpot(int row, int column);
    void activateSpotId(qint64 spotId, int radio = -1, int context = -1);
    void showCwInput();
    void abortCwTransmission();
    void handleEntryEnter(int vfo, bool callsignField);
    void setRunMode(int mode);
    void setAutoCqEnabled(bool enabled);
    void stopAutoCq();
    void setCwWpm(int wpm);
    void updateCwStatus(const logger::CwKeyerStatus &status);
    void setSo2vEnabled(bool enabled);
    void setSo2rEnabled(bool enabled);
    void focusVfo(int vfo);
    void logQsoForVfo(int vfo);
    void reserveSerialForVfo(int vfo);
    void cancelSerialForVfo(int vfo);
    void updateDupeIndicatorForVfo(int vfo);
    void refreshWorkedBandAppearance(int vfo);
    void updateRadioSnapshotForRadio(int radio, const logger::RadioSnapshot &snapshot);

private:
    void manageQtcForDirection(std::optional<logger::QtcDirection> direction);
    void configureHostModeStart();
    void recordNetworkContact();
    void autoStartNetworkClient();
    void autoStartHostServer();
    void updateNetworkOperatingState();
    void refreshNetworkStations();
    void showNetworkStations(const QJsonArray &stations);
    void loadBuiltInDefinitions();
    void loadOperator();
    void loadContests();
    void refreshDxClusterStatus();
    bool connectDxCluster(const DxClusterConfig &config, bool persist = true);
    bool saveDxClusterConfigs();
    const Contest *activeContest() const;
    void applyActiveLogStation();
    QString operatorIdentity() const;
    void updateSentExchangeVisibility(int vfo);
    QStringList logNames(qint64 excludedId = 0) const;
    void saveSentExchangeValues(qint64 contestId,
                                const QMap<QString, QString> &values);
    void updateStationLabel();
    void rebuildQsoForm();
    void rebuildQsoForm(int vfo);
    void refreshRecentQsos();
    void refreshRecentQsoTable();
    void populateRecentQsoRow(int row, qsizetype index);
    bool appendLoggedQso(qint64 id);
    void rebuildCallIndex();
    const QVector<int> &callIndices(const QString &upperCallsign) const;
    void exportCurrentLog(LogExportFormat format);
    bool newLogOptions(QVector<NewLogContestOption> *options, QString *error) const;
    QString chooseNewLogPath(const QString &name);
    bool createLogFile(Contest log, const NewLogContestOption &option,
                       const QMap<QString, QString> &sentValues,
                       const QVector<Qso> &qsos = {});
    void activateLogFile(SqliteRepository &candidate);
    bool supportDataAssets(QMap<QString, QByteArray> *assets, QString *error) const;
    bool storeSupportAsset(const QString &key, const QByteArray &contents);
    void configureRadioContext(int radio);
    void autoConnectRadios();
    void autoConnectOtrsp();
    OtrspConfig otrspConfigFromSettings() const;
    void saveOtrspConfig(const OtrspConfig &config);
    void syncOtrspState();
    void sendOtrspRadioInformation(int radio,
                                   const logger::RadioSnapshot &snapshot);
    bool ensureOtrspTransmitFocus(int radio, QString *problem);
    void updateOtrspStatus(const logger::OtrspStatus &status);
    void updateSerialFields();
    ContestEngine::MultiplierResolver multiplierResolver() const;
    bool radioCatStale(int radio) const;
    void saveRadioConfig(int radio, const RadioConfig &config);
    RadioConfig radioConfigFromSettings(int radio = 0) const;
    void loadSupportData();
    void rebuildCheckPartialIndex();
    bool eventFilter(QObject *watched, QEvent *event) override;
    void createWindowMenu();
    void applyDefaultDockLayout();
    void restoreWindowLayout();
    void saveWindowLayout();
    void registerAppearancePanels();
    void loadWindowAppearance();
    void addAppearanceAction(QMenu *menu, const QString &panelId);
    void bindAppearanceContextMenu(QWidget *widget, const QString &panelId);
    void applyPanelAppearance(const AppearancePanel &panel,
                              const ResolvedPanelAppearance *previous = nullptr);
    const ResolvedPanelAppearance &panelAppearance(const char *id) const;
    QDockWidget *createPaneDock(const QString &title, const QString &objectName,
                                QWidget *content);
    int currentEntryContext() const;
    void setActiveEntryContext(int context);
    void refreshCheckWindows();
    void refreshNeededSummary();
    void refreshScoreSummary();
    QStringList scoreMultiplierLabels() const;
    void publishOnlineScore();
    void sendOnlineScoreSnapshot();
    void setOnlineScoreStatus(const QString &message, int retrySeconds = 0);
    void refreshRate();
    void updateTopStatus();
    void updateEntryHeaders();
    void showOperatorMessage(const QString &message, bool alert = false);
    bool tuneFrequencyFromCallsign(int context);
    bool sendCwTemplate(QString message, int context, QString *problem,
                        QString callsignOverride = {});
    QString expandMessageTemplate(QString message, int context,
                                  const QString &callsignOverride = {},
                                  QString *problem = nullptr) const;
    int cwRadioForContext(int context) const;
    bool prepareCwTransmission(int context, QString *problem);
    bool acquireCwPermission(const QString &band, QString *problem);
    void invalidateCwPermission();
    void releaseCwPermission();
    bool sendEsmSequence(const QString &sequence, int context,
                         QString callsignOverride = {});
    QString esmSequenceForContest(const QString &stage,
                                  int fallbackFunctionKey) const;
    bool sendFunctionKeyForContext(int index, int context);
    void startGtty();
    void pollGtty();
    void pollGttyStep(int step);
    bool applyGttyClicks(const QString &response);
    bool sendGttyMacro(int index, int context);
    bool beginGttyTransmission(const QString &message, int context, int key);
    void sendGttyStep(int step);
    void pumpGttyLive();
    void finishGttyLive();
    void clearGttyUncertainty();
    void abortGtty();
    bool markGttyUncertain();
    bool gttyContextValid() const;
    bool gttyBlocksCatChange(int radio) const;
    void sendFunctionKey(int index);
    void editFunctionKey(int index);
    void updateFunctionKeyButtons();
    void wipeEntry(int context);
    QString exchangeDisplay(const QMap<QString, QString> &fields,
                            const QString &fallback, bool sent) const;
    const ContestDefinition *activeDefinition() const;

    void updateBandmapColumnWidths(QTableWidget *changed = nullptr);

    SqliteRepository &m_repository;
    QVector<AppearancePanel> m_appearancePanels;
    AppearanceOverrides m_appearanceOverrides;
    QPointer<AppearanceDialog> m_appearanceDialog;
    QMap<QString, ResolvedPanelAppearance> m_resolvedAppearance;
    std::function<void()> m_retranslateUi;
    N1mmUdpBroadcaster m_n1mmBroadcaster;
    OnlineScorePublisher *m_onlineScorePublisher = nullptr;
    GttyClient *m_gtty = nullptr;
    QTimer *m_gttyTimer = nullptr;
    QLabel *m_gttyStatus = nullptr;
    QStringList m_gttySnapshot;
    QString m_gttySession;
    quint64 m_gttySequence = 0;
    bool m_gttyCursorSet = false;
    bool m_gttyIdentified = false;
    bool m_gttySending = false;
    bool m_gttyAbortPending = false;
    bool m_gttyAborting = false;
    int m_gttyKey = 0;
    qint64 m_gttyContest = 0;
    QString m_gttyBand;
    QString m_gttyCall;
    QString m_gttyMessage;
    QString m_gttyCatMode;
    QString m_gttyLiveQueue;
    qint64 m_gttyFrequency = 0;
    int m_gttyVfo = 0;
    quint64 m_gttyModeCommand = 0;
    quint64 m_gttyPendingCatResolution = 0;
    bool m_gttyLive = false;
    bool m_gttyLiveStarted = false;
    bool m_gttyLiveFinish = false;
    bool m_gttyAwaitRx = false;
    bool m_gttyCatReady = false;
    bool m_gttyUncertain = false;
    QTimer *m_onlineScoreTimer = nullptr;
    QLabel *m_onlineScoreStatus = nullptr;
    QString m_onlineScoreUsername;
    QString m_onlineScorePassword;
    bool m_onlineScoreEnabled = false;
    bool m_onlineScoreAwaitingSync = false;
    qint64 m_onlineScoreSyncLogId = 0;
    RadioController m_radioControllers[2];
    OtrspController m_otrspController;
    OtrspStatus m_otrspStatus;
    QVector<DxClusterController *> m_dxClusterControllers;
    QVector<DxClusterConfig> m_dxClusterConfigs;
    QHash<DxClusterController *, DxClusterStatus> m_dxClusterStatuses;
    std::unique_ptr<SyncClient> m_syncClient;
    std::unique_ptr<CentralRepository> m_hostRepository;
    std::unique_ptr<SyncServer> m_hostServer;
    qint64 m_networkLogId = 0;
    Contest m_pendingRemoteContest;
    QString m_pendingRemoteDefinitionYaml;
    QString m_pendingSerialHistoryRequestId;
    QString m_pendingAdminSerialRequestId;
    QString m_pendingSerialAdjustmentRequestId;
    bool m_joiningRemoteLog = false;
    bool m_creatingRemoteLog = false;
    bool m_mergingRemoteLog = false;
    QAction *m_hostModeAction = nullptr;
    QAction *m_hostImportAction = nullptr;
    CwKeyerController m_cwKeyerController;
    QTimer *m_txLeaseTimer = nullptr;
    QString m_txLeaseBand;
    QSet<int> m_txLeaseContexts;
    bool m_txRequestInProgress = false;
    // Global station settings; m_station is the effective station of the active log.
    Station m_defaultStation;
    QHash<QString, QString> m_builtInCabrilloContests;
    Station m_station;
    QString m_operatorCallsign;
    QVector<Contest> m_contests;
    QHash<qint64, ContestDefinition> m_definitions;
    // Hidden model of open-able logs; users switch logs through File > Open log.
    QComboBox *m_contestSelector = nullptr;
    QLabel *m_openLogLabel = nullptr;
    QCheckBox *m_so2vToggle = nullptr;
    QCheckBox *m_so2rToggle = nullptr;
    QComboBox *m_activeRadioSelector = nullptr;
    QComboBox *m_runModeSelector = nullptr;
    QLabel *m_stationLabel = nullptr;
    QLabel *m_activeContestLabel = nullptr;
    QLabel *m_radioLabel = nullptr;
    QLabel *m_otrspLabel = nullptr;
    QLabel *m_dupeLabels[2]{};
    QLineEdit *m_callsignEdits[2]{};
    QLabel *m_callInfoLabels[2]{};
    QLabel *m_workedBandLabels[2]{};
    QLabel *m_entryHeaders[2]{};
    QComboBox *m_bandSelectors[2]{};
    QComboBox *m_modeSelectors[2]{};
    QHBoxLayout *m_exchangeLayouts[2]{};
    QMap<QString, QLineEdit *> m_exchangeEdits[2];
    QHBoxLayout *m_sentExchangeLayouts[2]{};
    QMap<QString, QLineEdit *> m_sentExchangeEdits[2];
    QPushButton *m_reserveSerialButtons[2]{};
    QPushButton *m_cancelSerialButtons[2]{};
    QString m_serialReservationUuids[2];
    QString m_serialReservationBands[2];
    QString m_serialReservationModes[2];
    QString m_serialReservationSerials[2];
    QHash<QString, int> m_serialReservationContexts;
    QHash<QString, QString> m_serialRequestReservationUuids;
    QHash<QString, QString> m_serialReservationPendingBands;
    QHash<QString, QString> m_serialReservationPendingModes;
    QHash<QString, int> m_serialCancelContexts;
    QHash<QString, QString> m_serialCancelRequestReservationUuids;
    QDateTime m_networkLastContactUtc;
    bool m_networkReadOnly = false;
    QFrame *m_entryGroups[2]{};
    QPushButton *m_focusButtons[2]{};
    int m_activeEntryContext = 0;
    QLabel *m_topStatus = nullptr;
    QLabel *m_messageLine = nullptr;
    QPushButton *m_functionKeyButtons[8]{};
    QTimer *m_clockTimer = nullptr;
    QTimer *m_messageTimer = nullptr;
    QTimer *m_autoCqTimer = nullptr;
    QAction *m_functionKeyActions[8]{};
    QAction *m_esmAction = nullptr;
    QAction *m_autoCqAction = nullptr;
    CwKeyerStatus m_cwStatus;
    bool m_autoCqEnabled = false;
    qint64 m_scoreTotal = 0;
    QTableWidget *m_recentQsos = nullptr;
    QLineEdit *m_logSearchEdit = nullptr;
    QComboBox *m_logBandFilter = nullptr;
    QComboBox *m_logModeFilter = nullptr;
    QComboBox *m_logValidityFilter = nullptr;
    QLabel *m_logFilterResultLabel = nullptr;
    QTimer *m_logFilterTimer = nullptr;
    bool m_logTableNeedsColumnResize = true;
    QVector<Qso> m_logQsos;
    ContestScoreState m_scoreState;
    QHash<QString, QVector<int>> m_callIndex;
    ContestScore m_score;
    mutable QHash<QString, QMap<QString, QString>> m_ctyCache;
    QHash<QString, int> m_bandmapAzimuths;
    QString m_bandmapAzimuthGrid;
    int m_scorePoints = 0;
    int m_scoreMultipliers = 0;
    QTableWidget *m_bandmap = nullptr;
    QTableWidget *m_radioABandmap = nullptr;
    QWidget *m_bandmapAxis = nullptr;
    QWidget *m_radioABandmapAxis = nullptr;
    QString m_bandmapSelectedSpotKeys[2];
    QTableWidget *m_clusterLog = nullptr;
    bool m_dxClusterConnected = false;
    bool m_spotRefreshPending = false;
    QTimer *m_spotTuneTimer = nullptr;
    int m_pendingSpotTuneRadio = -1;
    int m_pendingSpotTuneVfo = -1;
    qint64 m_pendingSpotTuneFrequencyHz = 0;
    QString m_pendingSpotTuneCallsign;
    QComboBox *m_bandmapBandFilter = nullptr;
    QComboBox *m_bandmapModeFilter = nullptr;
    QComboBox *m_bandmapContinentFilter = nullptr;
    QCheckBox *m_bandmapViewSelector = nullptr;
    QComboBox *m_clusterConnectionSelector = nullptr;
    QLineEdit *m_clusterCommandInput = nullptr;
    QCheckBox *m_hideWorkedSpots = nullptr;
    QCheckBox *m_onlyNewMultiplierSpots = nullptr;
    QLabel *m_clusterLabel = nullptr;
    QTimer *m_spotExpiryTimer = nullptr;
    QListWidget *m_checkPartial = nullptr;
    QTableWidget *m_checkCallGrid = nullptr;
    QTableWidget *m_neededSummary = nullptr;
    QLabel *m_checkCallTitle = nullptr;
    QLabel *m_rateLabel = nullptr;
    QWidget *m_rateChart = nullptr;
    QTableWidget *m_summaryTable = nullptr;
    QLabel *m_finalScoreLabel = nullptr;
    QHash<qint64, Spot> m_spots;
    QHash<QString, CallHistoryEntry> m_callHistory;
    QStringList m_masterCallsigns;
    QStringList m_checkCallsigns;
    QVector<CtyPrefixEntry> m_ctyPrefixes;
    RadioSnapshot m_radioSnapshots[2];
    QMap<int, qint64> m_runFrequencies[2];
    QDateTime m_radioSnapshotTimes[2];
    QString m_lastRadioModes[2];
    QTimer *m_catStaleTimer = nullptr;
    int m_cwConfiguredRadio = 0;
    QLineEdit *m_cwMessageEdit = nullptr;
    QWidget *m_cwInputWindow = nullptr;
    QString m_cwTypedText;
    quint64 m_cwEnqueuedRequests = 0;
    int m_cwWpm = 25;
    QLabel *m_cwStatusLabel = nullptr;
    QByteArray m_defaultDockState;
    QDockWidget *m_bandmapDock = nullptr;
    QDockWidget *m_radioABandmapDock = nullptr;
    QDockWidget *m_contestInfoDock = nullptr;
    QDockWidget *m_clusterDock = nullptr;
    QDockWidget *m_checkPartialDock = nullptr;
    QDockWidget *m_checkCallDock = nullptr;
    QDockWidget *m_neededSummaryDock = nullptr;
    QDockWidget *m_rateDock = nullptr;
    QDockWidget *m_summaryDock = nullptr;
    QDockWidget *m_greylineDock = nullptr;
    QWidget *m_greylineWidget = nullptr;
    QDockWidget *m_networkStationsDock = nullptr;
    QTableWidget *m_networkStationsTable = nullptr;
    QLabel *m_networkStationsStatus = nullptr;
    QTimer *m_networkStationsTimer = nullptr;
    QString m_networkStationsRequestId;
};

} // namespace logger
