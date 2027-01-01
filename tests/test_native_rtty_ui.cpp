// SPDX-License-Identifier: GPL-3.0-only
#include "logger/ui/native_rtty_panels.h"
#include "logger/ui/native_rtty_dialog.h"
#include "logger/ui/native_rtty_settings.h"
#include "logger/ui/native_rtty_tx_dialog.h"
#include "logger/rtty/rtty_tx_session.h"
#include "core/baudot.h"
#include "core/modem/rtty_modulator.h"

#include <QAction>
#include <QCheckBox>
#include <QDockWidget>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <memory>
#include <thread>
#include <vector>

namespace {
struct InputState {
    std::vector<float> samples;
    std::atomic<int> opens{0};
    std::atomic<int> closes{0};
    std::atomic<int> channel{-2};
    std::atomic<bool> failOpen{false};
    std::atomic<bool> retryableOpen{true};
    std::atomic<bool> failRead{false};
    std::atomic<bool> failClose{false};
    std::atomic<bool> blockClose{false};
    std::atomic<bool> enteredClose{false};
};

class TestInput final : public logger::RttyAudioInput {
public:
    explicit TestInput(std::shared_ptr<InputState> state) : m_state(std::move(state)) {}
    bool open(const logger::RttyAudioInputConfig &config, double &rate, std::string &error) override
    {
        m_state->channel = config.channel;
        ++m_state->opens;
        if (m_state->failOpen) {
            error = "test input unavailable";
            return false;
        }
        m_position = 0;
        rate = 12000;
        return true;
    }
    bool openFailureMayBeRetried() const override { return m_state->retryableOpen; }
    logger::RttyAudioReadResult read(float *output, std::size_t capacity) override
    {
        if (m_state->failRead) return {0, 0, 0, "test read failed"};
        const auto count = std::min({capacity, std::size_t{377},
                                     m_state->samples.size() - m_position});
        if (count) std::copy_n(m_state->samples.data() + m_position, count, output);
        m_position += count;
        return {count, 0, 0, {}};
    }
    std::string close() override
    {
        m_state->enteredClose = true;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        while (m_state->blockClose && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        ++m_state->closes;
        return m_state->failClose ? "test close failed" : "";
    }
private:
    std::shared_ptr<InputState> m_state;
    std::size_t m_position = 0;
};

class TestOutput final : public logger::RttyAudioOutput {
public:
    bool open(const logger::RttyAudioOutputConfig &, double &latency, std::string &) override
    {
        latency = 0;
        return true;
    }
    bool start(std::string &) override { return true; }
    bool write(const float *, std::size_t, std::string &) override { return true; }
    std::string drain() override { return {}; }
    std::string abort() override { return {}; }
    std::string close() override { return {}; }
};

std::vector<float> signal(double baud = 45.45)
{
    gtty::RttyParams params;
    params.baud = baud;
    gtty::RttyModulator modulator(12000, params);
    modulator.setIdleMode(gtty::RttyModulator::Idle::Silence);
    gtty::BaudotEncoder encoder;
    for (int i = 0; i < 3; ++i) modulator.queueCode(gtty::baudot::LTRS);
    for (auto code : encoder.encode("CQ TEST")) modulator.queueCode(code);
    modulator.queueCode(gtty::baudot::LTRS);
    std::vector<float> samples(3600, 0.0f);
    std::vector<float> block(512);
    while (modulator.pending() || modulator.busy()) {
        modulator.generate(block.data(), block.size());
        samples.insert(samples.end(), block.begin(), block.end());
    }
    return samples;
}
}

class NativeRttyUiTest final : public QObject {
    Q_OBJECT
private slots:
    void showsDecodedTextAndScope();
    void showsIndependentDecoderWindows();
    void showsSessionOutputProgressWithoutClaimingRf();
    void preservesPanelVisibilityAndLayout();
    void appliesIndividualDecoderProfile();
    void reportsInputErrorAndRetries();
    void restoresExplicitInputAfterInterruption();
    void stopsRetriesOnUnsafeCleanupAndDeactivation();
    void waitsForCleanupWithoutBlockingModeChanges();
    void showsCloseErrorsBeforeRestarting();
    void settingsRoundTripAndValidation();
    void configuresIndividualDecoder();
    void txSettingsRoundTripAndValidation();
    void fskSettingsRoundTripAndValidation();
    void fskDialogValidatesConfiguration();
    void txDialogValidatesDevicesAndConfiguration();
    void txDialogHandlesEnumerationFailureAndClosure();
    void selectsDeviceAndValidatesDialog();
    void restartsWithLatestConfiguration();
    void decodesWithSelectedBaud();
    void rejectsUnavailableSavedDevice();
    void closesDialogDuringEnumeration();
    void showsUnavailableBackend();
};

void NativeRttyUiTest::showsSessionOutputProgressWithoutClaimingRf()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QMainWindow window;
    logger::NativeRttyPanels panels(window, std::make_unique<TestInput>(std::make_shared<InputState>()));
    logger::RttyAudioReceiverConfig receiver;
    receiver.additionalEngines = {logger::RttyDecoderEngine::Correlator};
    panels.setConfiguration(receiver);
    window.show();
    panels.setActive(true);

    logger::RadioController radio;
    logger::RadioConfig config;
    config.backend = logger::RadioBackendType::Mock;
    config.enableCatPtt = true;
    config.pollIntervalMs = 100;
    radio.connectRadio(config);
    QTRY_VERIFY_WITH_TIMEOUT(radio.snapshot().state == logger::ConnectionState::Connected, 2000);
    auto safety = std::make_unique<logger::RttyTxSafetyGuard>(directory.path());
    QString error;
    QVERIFY2(safety->acknowledgePhysicalSafety(error), qPrintable(error));
    {
        logger::RttyTxSession session(radio, std::move(safety), std::make_unique<TestOutput>());
        panels.setTxSession(&session);
        auto *mainTx = window.findChild<QPlainTextEdit *>(QStringLiteral("nativeRttyTxText"));
        auto *extraTx = window.findChild<QPlainTextEdit *>(
            QStringLiteral("nativeRttyTxText-gtty-correlator"));
        QVERIFY(mainTx && extraTx);
        logger::RttyAfskSessionConfig sessionConfig;
        sessionConfig.leadMs = 0;
        sessionConfig.tailMs = 0;
        QVERIFY2(session.begin(sessionConfig, "CQ TEST", error), qPrintable(error));
        QTRY_COMPARE_WITH_TIMEOUT(session.snapshot().state, logger::RttyTxSessionState::Finished, 4000);
        QTRY_VERIFY_WITH_TIMEOUT(mainTx->toPlainText().contains(QStringLiteral("CQ TEST")), 2000);
        QCOMPARE(extraTx->toPlainText(), mainTx->toPlainText());
        bool warningFound = false;
        for (auto *label : panels.textDock()->findChildren<QLabel *>())
            warningFound |= label->text().contains(QStringLiteral("not confirmation of RF"));
        QVERIFY(warningFound);
        panels.setTxSession(nullptr);
    }
    panels.setActive(false);
}

void NativeRttyUiTest::preservesPanelVisibilityAndLayout()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("layout.ini")), QSettings::IniFormat);
    logger::RttyAudioReceiverConfig config;
    config.additionalEngines = {logger::RttyDecoderEngine::Correlator};
    {
        QMainWindow window;
        logger::NativeRttyPanels panels(window, std::make_unique<TestInput>(std::make_shared<InputState>()));
        panels.setConfiguration(config);
        window.show();
        panels.setActive(true);
        auto *extra = window.findChild<QDockWidget *>(QStringLiteral("nativeRttyTextDock-gtty-correlator"));
        QVERIFY(extra);
        window.addDockWidget(Qt::LeftDockWidgetArea, extra);
        panels.scopeDock()->hide();
        extra->hide();
        panels.setActive(false);
        panels.saveVisibility(settings);
        settings.setValue(QStringLiteral("state"), window.saveState(2));
        panels.setActive(true);
        QVERIFY(panels.scopeDock()->isHidden());
        QVERIFY(!panels.textDock()->isHidden());
        QVERIFY(extra->isHidden());
        auto disabled = config;
        disabled.additionalEngines.clear();
        panels.setConfiguration(disabled);
        panels.setConfiguration(config);
        QVERIFY(extra->isHidden());
        panels.setActive(false);
    }
    {
        QMainWindow window;
        logger::NativeRttyPanels panels(window, std::make_unique<TestInput>(std::make_shared<InputState>()));
        panels.setConfiguration(config);
        QVERIFY(window.restoreState(settings.value(QStringLiteral("state")).toByteArray(), 2));
        panels.loadVisibility(settings);
        window.show();
        panels.setActive(true);
        auto *extra = window.findChild<QDockWidget *>(QStringLiteral("nativeRttyTextDock-gtty-correlator"));
        QVERIFY(extra);
        QCOMPARE(window.dockWidgetArea(extra), Qt::LeftDockWidgetArea);
        QVERIFY(panels.scopeDock()->isHidden());
        QVERIFY(!panels.textDock()->isHidden());
        QVERIFY(extra->isHidden());
        extra->toggleViewAction()->trigger();
        QVERIFY(!extra->isHidden());
        panels.resetVisibility();
        QVERIFY(!panels.scopeDock()->isHidden());
        QVERIFY(!panels.textDock()->isHidden());
        QVERIFY(!extra->isHidden());
        panels.setActive(false);
        panels.saveVisibility(settings);
    }
    QVERIFY(settings.value(QStringLiteral("ui/nativeRtty/visibleScope")).toBool());
    QVERIFY(settings.value(QStringLiteral("ui/nativeRtty/visible-gtty-correlator")).toBool());
}

void NativeRttyUiTest::showsIndependentDecoderWindows()
{
    auto state = std::make_shared<InputState>();
    state->samples = signal();
    state->samples.insert(state->samples.end(), 12000, 0.0f);
    QMainWindow window;
    logger::NativeRttyPanels panels(window, std::make_unique<TestInput>(state));
    logger::RttyAudioReceiverConfig config;
    config.additionalEngines = {logger::RttyDecoderEngine::MatchedNormal,
                                logger::RttyDecoderEngine::Correlator,
                                logger::RttyDecoderEngine::Ml};
    if (logger::rttyDecoderEngineAvailable(logger::RttyDecoderEngine::Codec2))
        config.additionalEngines.push_back(logger::RttyDecoderEngine::Codec2);
    panels.setConfiguration(config);
    window.show();
    panels.setActive(true);
    auto *primary = window.findChild<QPlainTextEdit *>(QStringLiteral("nativeRttyText"));
    QVERIFY(primary);
    QTRY_VERIFY_WITH_TIMEOUT(primary->toPlainText().contains(QStringLiteral("CQ TEST")), 12000);
    for (const auto engine : config.additionalEngines) {
        const auto id = logger::additionalRttyEngineId(engine);
        auto *dock = window.findChild<QDockWidget *>(QStringLiteral("nativeRttyTextDock-") + id);
        auto *text = window.findChild<QPlainTextEdit *>(QStringLiteral("nativeRttyText-") + id);
        QVERIFY(dock && text);
        QVERIFY(dock->isVisible());
        QTRY_VERIFY_WITH_TIMEOUT(text->toPlainText().contains(QStringLiteral("CQ TEST")), 12000);
        dock->hide();
        dock->toggleViewAction()->trigger();
        QVERIFY(dock->isVisible());
    }
    auto *ml = window.findChild<QPlainTextEdit *>(QStringLiteral("nativeRttyText-gtty-ml"));
    auto *mlDock = window.findChild<QDockWidget *>(QStringLiteral("nativeRttyTextDock-gtty-ml"));
    QVERIFY(ml && mlDock);
    mlDock->hide();
    panels.setConfiguration(config);
    QVERIFY(!mlDock->isVisible());
    mlDock->toggleViewAction()->trigger();
    QVERIFY(mlDock->isVisible());
    mlDock->findChild<QPushButton *>()->click();
    QVERIFY(ml->toPlainText().isEmpty());
    QVERIFY(!primary->toPlainText().isEmpty());
    panels.setActive(false);
    QVERIFY(!mlDock->isVisible());
}

void NativeRttyUiTest::appliesIndividualDecoderProfile()
{
    auto state = std::make_shared<InputState>();
    state->samples = signal(75);
    state->samples.insert(state->samples.end(), 12000, 0.0f);
    QMainWindow window;
    logger::NativeRttyPanels panels(window, std::make_unique<TestInput>(state));
    logger::RttyAudioReceiverConfig config;
    config.additionalEngines = {logger::RttyDecoderEngine::Correlator};
    logger::RttyDecoderConfig profile;
    profile.engine = logger::RttyDecoderEngine::Correlator;
    profile.baud = 75;
    config.additionalDecoderConfigs.push_back(profile);
    panels.setConfiguration(config);
    window.show();
    panels.setActive(true);
    auto *text = window.findChild<QPlainTextEdit *>(QStringLiteral("nativeRttyText-gtty-correlator"));
    QVERIFY(text);
    QTRY_VERIFY_WITH_TIMEOUT(text->toPlainText().contains(QStringLiteral("CQ TEST")), 12000);
    panels.setActive(false);
}

void NativeRttyUiTest::showsDecodedTextAndScope()
{
    auto state = std::make_shared<InputState>();
    state->samples = signal();
    QMainWindow window;
    logger::NativeRttyPanels panels(window, std::make_unique<TestInput>(state));
    window.resize(800, 600);
    window.show();
    panels.setActive(true);
    QVERIFY(panels.scopeDock()->isVisible());
    QVERIFY(panels.textDock()->isVisible());
    auto *text = window.findChild<QPlainTextEdit *>(QStringLiteral("nativeRttyText"));
    QVERIFY(text);
    QTRY_VERIFY_WITH_TIMEOUT(text->toPlainText().contains(QStringLiteral("CQ TEST")), 3000);
    auto *scope = window.findChild<QWidget *>(QStringLiteral("nativeRttyScope"));
    QVERIFY(scope);
    const QImage image = scope->grab().toImage();
    int green = 0;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const QColor pixel = image.pixelColor(x, y);
            if (pixel.green() > 200 && pixel.red() < 80) ++green;
        }
    }
    QVERIFY(green > 0);
    panels.textDock()->hide();
    panels.textDock()->toggleViewAction()->trigger();
    QVERIFY(panels.textDock()->isVisible());
    panels.setActive(false);
    QVERIFY(!panels.scopeDock()->isVisible());
    QVERIFY(!panels.textDock()->isVisible());
    QTRY_COMPARE(state->closes.load(), 1);
    panels.setActive(true);
    QTRY_COMPARE(state->opens.load(), 2);
    QTRY_VERIFY_WITH_TIMEOUT(text->toPlainText().count(QStringLiteral("CQ TEST")) == 2, 3000);
    window.findChild<QPushButton *>(QStringLiteral("nativeRttyClear"))->click();
    QVERIFY(text->toPlainText().isEmpty());
    panels.setActive(false);
}

void NativeRttyUiTest::reportsInputErrorAndRetries()
{
    auto state = std::make_shared<InputState>();
    state->failOpen = true;
    QMainWindow window;
    logger::NativeRttyPanels panels(window, std::make_unique<TestInput>(state));
    window.show();
    panels.setActive(true);
    auto *status = window.findChild<QLabel *>(QStringLiteral("nativeRttyStatus"));
    QVERIFY(status);
    QTRY_VERIFY(status->text().contains(QStringLiteral("test input unavailable")));
    QCOMPARE(state->opens.load(), 1);
    panels.setActive(false);
    state->failOpen = false;
    panels.setActive(true);
    QTRY_COMPARE(state->opens.load(), 2);
    QTRY_VERIFY(status->text().contains(QStringLiteral("active")));
    panels.setActive(false);
}

void NativeRttyUiTest::restoresExplicitInputAfterInterruption()
{
    auto state = std::make_shared<InputState>();
    state->samples = signal();
    QMainWindow window;
    logger::NativeRttyPanels panels(window, std::make_unique<TestInput>(state));
    logger::RttyAudioReceiverConfig config;
    config.input.deviceIndex = 3;
    config.input.deviceName = "Test input";
    config.input.hostApi = "Test API";
    panels.setConfiguration(config);
    window.show();
    panels.setActive(true);
    auto *status = window.findChild<QLabel *>(QStringLiteral("nativeRttyStatus"));
    auto *text = window.findChild<QPlainTextEdit *>(QStringLiteral("nativeRttyText"));
    QVERIFY(status && text);
    QTRY_VERIFY_WITH_TIMEOUT(text->toPlainText().contains(QStringLiteral("CQ TEST")), 3000);
    state->failRead = true;
    state->failOpen = true;
    QTRY_VERIFY(status->text().contains(QStringLiteral("test read failed"))
                && status->text().contains(QStringLiteral("retrying")));
    state->failRead = false;
    QTRY_VERIFY_WITH_TIMEOUT(state->opens.load() >= 2, 4000);
    QTRY_VERIFY(status->text().contains(QStringLiteral("test input unavailable")));
    state->failOpen = false;
    QTRY_VERIFY_WITH_TIMEOUT(state->opens.load() >= 3, 4000);
    QTRY_VERIFY_WITH_TIMEOUT(status->text().contains(QStringLiteral("active"))
                             && status->text().contains(QStringLiteral("text may be missing")), 3000);
    QTRY_VERIFY_WITH_TIMEOUT(text->toPlainText().count(QStringLiteral("CQ TEST")) >= 2, 3000);
    panels.setActive(false);
}

void NativeRttyUiTest::stopsRetriesOnUnsafeCleanupAndDeactivation()
{
    auto state = std::make_shared<InputState>();
    state->failRead = true;
    state->failClose = true;
    auto defaultState = std::make_shared<InputState>();
    defaultState->failRead = true;
    QMainWindow defaultWindow;
    logger::NativeRttyPanels defaultPanels(defaultWindow, std::make_unique<TestInput>(defaultState));
    defaultWindow.show();
    defaultPanels.setActive(true);
    auto permanentState = std::make_shared<InputState>();
    permanentState->failOpen = true;
    permanentState->retryableOpen = false;
    QMainWindow permanentWindow;
    logger::NativeRttyPanels permanentPanels(permanentWindow, std::make_unique<TestInput>(permanentState));
    QMainWindow window;
    logger::NativeRttyPanels panels(window, std::make_unique<TestInput>(state));
    logger::RttyAudioReceiverConfig config;
    config.input.deviceIndex = 3;
    config.input.deviceName = "Test input";
    config.input.hostApi = "Test API";
    panels.setConfiguration(config);
    permanentPanels.setConfiguration(config);
    permanentWindow.show();
    permanentPanels.setActive(true);
    window.show();
    panels.setActive(true);
    auto *status = window.findChild<QLabel *>(QStringLiteral("nativeRttyStatus"));
    QVERIFY(status);
    QTRY_VERIFY(status->text().contains(QStringLiteral("test close failed")));
    auto *defaultStatus = defaultWindow.findChild<QLabel *>(QStringLiteral("nativeRttyStatus"));
    auto *permanentStatus = permanentWindow.findChild<QLabel *>(QStringLiteral("nativeRttyStatus"));
    QVERIFY(defaultStatus && permanentStatus);
    QTRY_VERIFY(defaultStatus->text().contains(QStringLiteral("test read failed")));
    QTRY_VERIFY(permanentStatus->text().contains(QStringLiteral("test input unavailable")));
    QTest::qWait(2200);
    QCOMPARE(state->opens.load(), 1);
    QCOMPARE(defaultState->opens.load(), 1);
    QCOMPARE(permanentState->opens.load(), 1);
    defaultPanels.setActive(false);
    permanentPanels.setActive(false);
    panels.setActive(false);
    state->failClose = false;
    panels.setActive(true);
    QTRY_VERIFY(status->text().contains(QStringLiteral("retrying")));
    const int opens = state->opens.load();
    auto changedState = std::make_shared<InputState>();
    changedState->failRead = true;
    QMainWindow changedWindow;
    logger::NativeRttyPanels changedPanels(changedWindow, std::make_unique<TestInput>(changedState));
    changedPanels.setConfiguration(config);
    changedWindow.show();
    changedPanels.setActive(true);
    auto *changedStatus = changedWindow.findChild<QLabel *>(QStringLiteral("nativeRttyStatus"));
    QVERIFY(changedStatus);
    QTRY_VERIFY(changedStatus->text().contains(QStringLiteral("retrying")));
    const int changedOpens = changedState->opens.load();
    changedPanels.setConfiguration(config, QStringLiteral("invalid settings"));
    panels.setActive(false);
    QTest::qWait(2200);
    QCOMPARE(state->opens.load(), opens);
    QCOMPARE(changedState->opens.load(), changedOpens);
    QVERIFY(changedStatus->text().contains(QStringLiteral("invalid settings")));
    changedState->failRead = false;
    config.input.channel = 1;
    changedPanels.setConfiguration(config);
    QTRY_VERIFY(changedState->opens.load() > changedOpens);
    QCOMPARE(changedState->channel.load(), 1);
    changedPanels.setActive(false);
}

void NativeRttyUiTest::waitsForCleanupWithoutBlockingModeChanges()
{
    auto state = std::make_shared<InputState>();
    state->failRead = true;
    state->blockClose = true;
    QMainWindow window;
    logger::NativeRttyPanels panels(window, std::make_unique<TestInput>(state));
    window.show();
    panels.setActive(true);
    QTRY_VERIFY(state->enteredClose.load());
    QElapsedTimer elapsed;
    elapsed.start();
    panels.setActive(false);
    panels.setActive(true);
    QVERIFY(elapsed.elapsed() < 500);
    QCOMPARE(state->opens.load(), 1);
    state->failRead = false;
    state->blockClose = false;
    auto *status = window.findChild<QLabel *>(QStringLiteral("nativeRttyStatus"));
    QVERIFY(status);
    QTRY_VERIFY(status->text().contains(QStringLiteral("test read failed")));
    QCOMPARE(state->opens.load(), 1);
    panels.setActive(false);
    panels.setActive(true);
    QTRY_COMPARE(state->opens.load(), 2);
    panels.setActive(false);
}

void NativeRttyUiTest::showsCloseErrorsBeforeRestarting()
{
    auto state = std::make_shared<InputState>();
    state->failClose = true;
    QMainWindow window;
    logger::NativeRttyPanels panels(window, std::make_unique<TestInput>(state));
    window.show();
    panels.setActive(true);
    QTRY_COMPARE(state->opens.load(), 1);
    panels.setActive(false);
    QTRY_COMPARE(state->closes.load(), 1);
    panels.setActive(true);
    auto *status = window.findChild<QLabel *>(QStringLiteral("nativeRttyStatus"));
    QVERIFY(status);
    QTRY_VERIFY(status->text().contains(QStringLiteral("test close failed")));
    QCOMPARE(state->opens.load(), 1);
    panels.setActive(false);
    state->failClose = false;
    panels.setActive(true);
    QTRY_COMPARE(state->opens.load(), 2);
    panels.setActive(false);
}

void NativeRttyUiTest::settingsRoundTripAndValidation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString file = directory.filePath(QStringLiteral("rtty.ini"));
    logger::NativeRttySettings config;
    config.receiver.input.deviceIndex = 5;
    config.receiver.input.deviceName = "USB interface";
    config.receiver.input.hostApi = "ALSA";
    config.receiver.input.channel = 1;
    config.receiver.input.sampleRate = 48000;
    config.receiver.decoder.baud = 75;
    config.receiver.decoder.reverse = true;
    config.receiver.decoder.afc = false;
    config.receiver.additionalEngines = {logger::RttyDecoderEngine::MatchedNormal,
                                         logger::RttyDecoderEngine::Correlator};
    logger::RttyDecoderConfig profile;
    profile.engine = logger::RttyDecoderEngine::Correlator;
    profile.baud = 50;
    profile.markHz = 2100;
    profile.afc = false;
    config.receiver.additionalDecoderConfigs.push_back(profile);
    QString error;
    {
        QSettings settings(file, QSettings::IniFormat);
        QVERIFY2(logger::saveNativeRttySettings(settings, config, error), qPrintable(error));
    }
    QSettings settings(file, QSettings::IniFormat);
    logger::NativeRttySettings loaded;
    QVERIFY2(logger::loadNativeRttySettings(settings, loaded, error), qPrintable(error));
    QCOMPARE(loaded.engine, QStringLiteral("gtty-matched"));
    QCOMPARE(loaded.receiver.input.deviceName, std::string("USB interface"));
    QCOMPARE(loaded.receiver.input.hostApi, std::string("ALSA"));
    QCOMPARE(loaded.receiver.input.deviceIndex, 5);
    QCOMPARE(loaded.receiver.input.channel, 1);
    QCOMPARE(loaded.receiver.input.sampleRate, 48000.0);
    QCOMPARE(loaded.receiver.decoder.baud, 75.0);
    QVERIFY(loaded.receiver.decoder.reverse);
    QVERIFY(!loaded.receiver.decoder.afc);
    QVERIFY(loaded.receiver.additionalEngines == config.receiver.additionalEngines);
    QCOMPARE(loaded.receiver.additionalDecoderConfigs.size(), std::size_t{1});
    QCOMPARE(loaded.receiver.additionalDecoderConfigs.front().engine, logger::RttyDecoderEngine::Correlator);
    QCOMPARE(loaded.receiver.additionalDecoderConfigs.front().baud, 50.0);
    QCOMPARE(loaded.receiver.additionalDecoderConfigs.front().markHz, 2100.0);
    QVERIFY(!loaded.receiver.additionalDecoderConfigs.front().afc);

    auto map = settings.value(QStringLiteral("rtty/nativeRxConfig")).toMap();
    const auto originalMap = map;
    config.receiver.additionalEngines.clear();
    QVERIFY2(logger::saveNativeRttySettings(settings, config, error), qPrintable(error));
    QVERIFY2(logger::loadNativeRttySettings(settings, loaded, error), qPrintable(error));
    QVERIFY(loaded.receiver.additionalEngines.empty());
    QCOMPARE(loaded.receiver.additionalDecoderConfigs.size(), std::size_t{1});
    config.receiver.additionalDecoderConfigs.push_back(profile);
    QVERIFY(!logger::saveNativeRttySettings(settings, config, error));
    config.receiver.additionalDecoderConfigs.pop_back();
    config.receiver.additionalEngines = {logger::RttyDecoderEngine::Correlator};
    config.receiver.additionalDecoderConfigs.front().markHz = 23900;
    QVERIFY(!logger::saveNativeRttySettings(settings, config, error));
    QVERIFY(error.contains(QStringLiteral("Correlator")));
    config.receiver.additionalDecoderConfigs.front().markHz = 2100;
    settings.setValue(QStringLiteral("rtty/nativeRxConfig"), originalMap);
    map.remove(QStringLiteral("decoderProfiles"));
    settings.setValue(QStringLiteral("rtty/nativeRxConfig"), map);
    QVERIFY2(logger::loadNativeRttySettings(settings, loaded, error), qPrintable(error));
    QVERIFY(loaded.receiver.additionalDecoderConfigs.empty());
    map = originalMap;
    auto profiles = map.value(QStringLiteral("decoderProfiles")).toMap();
    profiles.insert(QStringLiteral("unknown"), QVariantMap{});
    map.insert(QStringLiteral("decoderProfiles"), profiles);
    settings.setValue(QStringLiteral("rtty/nativeRxConfig"), map);
    QVERIFY(!logger::loadNativeRttySettings(settings, loaded, error));
    profiles = originalMap.value(QStringLiteral("decoderProfiles")).toMap();
    auto badProfile = profiles.value(QStringLiteral("gtty-correlator")).toMap();
    badProfile.remove(QStringLiteral("baud"));
    profiles.insert(QStringLiteral("gtty-correlator"), badProfile);
    map.insert(QStringLiteral("decoderProfiles"), profiles);
    settings.setValue(QStringLiteral("rtty/nativeRxConfig"), map);
    QVERIFY(!logger::loadNativeRttySettings(settings, loaded, error));
    map = originalMap;
    map.remove(QStringLiteral("additionalEngines"));
    settings.setValue(QStringLiteral("rtty/nativeRxConfig"), map);
    QVERIFY2(logger::loadNativeRttySettings(settings, loaded, error), qPrintable(error));
    QVERIFY(loaded.receiver.additionalEngines.empty());
    map = originalMap;
    map.insert(QStringLiteral("additionalEngines"), QStringList{QStringLiteral("unknown")});
    settings.setValue(QStringLiteral("rtty/nativeRxConfig"), map);
    QVERIFY(!logger::loadNativeRttySettings(settings, loaded, error));
    QVERIFY(error.contains(QStringLiteral("Unsupported")));
    map.insert(QStringLiteral("additionalEngines"),
               QStringList{QStringLiteral("gtty-ml"), QStringLiteral("gtty-ml")});
    settings.setValue(QStringLiteral("rtty/nativeRxConfig"), map);
    QVERIFY(!logger::loadNativeRttySettings(settings, loaded, error));
    QVERIFY(error.contains(QStringLiteral("duplicate")));
    if (!logger::rttyDecoderEngineAvailable(logger::RttyDecoderEngine::Codec2)) {
        map.insert(QStringLiteral("additionalEngines"), QStringList{QStringLiteral("gtty-codec2")});
        settings.setValue(QStringLiteral("rtty/nativeRxConfig"), map);
        QVERIFY(!logger::loadNativeRttySettings(settings, loaded, error));
        QVERIFY(error.contains(QStringLiteral("Unsupported")));
    }
    map = originalMap;
    map.insert(QStringLiteral("engine"), QStringLiteral("other-engine"));
    settings.setValue(QStringLiteral("rtty/nativeRxConfig"), map);
    QVERIFY(!logger::loadNativeRttySettings(settings, loaded, error));
    QVERIFY(error.contains(QStringLiteral("Unsupported")));
    map.remove(QStringLiteral("baud"));
    settings.setValue(QStringLiteral("rtty/nativeRxConfig"), map);
    QVERIFY(!logger::loadNativeRttySettings(settings, loaded, error));
    QVERIFY(!error.isEmpty());
    config.receiver.input.sampleRate = 4000;
    QVERIFY(!logger::saveNativeRttySettings(settings, config, error));
}

void NativeRttyUiTest::configuresIndividualDecoder()
{
    logger::NativeRttySettings initial;
    logger::NativeRttyDialog dialog(initial, {}, nullptr, [](std::string &) {
        return std::vector<logger::RttyInputDevice>{{3, "Input", "ALSA", 2, 12000, true}};
    });
    dialog.show();
    auto *device = dialog.findChild<QComboBox *>(QStringLiteral("rttyInputDevice"));
    auto *selected = dialog.findChild<QCheckBox *>(QStringLiteral("rttyEngine-gtty-correlator"));
    auto *configure = dialog.findChild<QPushButton *>(QStringLiteral("rttyEngineSettings-gtty-correlator"));
    QVERIFY(device && selected && configure);
    QTRY_VERIFY(device->isEnabled());
    selected->setChecked(true);
    QTimer::singleShot(0, [&] {
        auto *profile = dialog.findChild<QDialog *>(QStringLiteral("rttyDecoderProfileDialog"));
        QVERIFY(profile);
        auto *shared = profile->findChild<QCheckBox *>(QStringLiteral("rttyProfileShared"));
        auto *baud = profile->findChild<QDoubleSpinBox *>(QStringLiteral("rttyProfileBaud"));
        QVERIFY(shared && baud && shared->isChecked());
        shared->setChecked(false);
        baud->setValue(75);
        profile->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
    });
    configure->click();
    dialog.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
    QCOMPARE(dialog.result(), int(QDialog::Accepted));
    const auto config = dialog.config();
    QCOMPARE(config.receiver.decoder.baud, 45.45);
    QCOMPARE(config.receiver.additionalDecoderConfigs.size(), std::size_t{1});
    QCOMPARE(config.receiver.additionalDecoderConfigs.front().engine, logger::RttyDecoderEngine::Correlator);
    QCOMPARE(config.receiver.additionalDecoderConfigs.front().baud, 75.0);

    logger::NativeRttyDialog reopened(config, {}, nullptr, [](std::string &) {
        return std::vector<logger::RttyInputDevice>{{3, "Input", "ALSA", 2, 12000, true}};
    });
    reopened.show();
    auto *reopenedDevice = reopened.findChild<QComboBox *>(QStringLiteral("rttyInputDevice"));
    QTRY_VERIFY(reopenedDevice->isEnabled());
    QTimer::singleShot(0, [&] {
        auto *profile = reopened.findChild<QDialog *>(QStringLiteral("rttyDecoderProfileDialog"));
        QVERIFY(profile);
        auto *shared = profile->findChild<QCheckBox *>(QStringLiteral("rttyProfileShared"));
        auto *baud = profile->findChild<QDoubleSpinBox *>(QStringLiteral("rttyProfileBaud"));
        QVERIFY(shared && baud);
        QVERIFY(!shared->isChecked());
        QCOMPARE(baud->value(), 75.0);
        shared->setChecked(true);
        profile->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
    });
    reopened.findChild<QPushButton *>(QStringLiteral("rttyEngineSettings-gtty-correlator"))->click();
    reopened.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
    QCOMPARE(reopened.result(), int(QDialog::Accepted));
    QVERIFY(reopened.config().receiver.additionalDecoderConfigs.empty());
}

void NativeRttyUiTest::txSettingsRoundTripAndValidation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto file = directory.filePath(QStringLiteral("tx.ini"));
    logger::NativeRttyTxSettings config;
    auto &session = config.session;
    session.audio.output = {3, "USB output", "ALSA", 1, 48000};
    auto &waveform = session.audio.waveform;
    waveform.sampleRate = 48000;
    waveform.baud = 75;
    waveform.markHz = 2125;
    waveform.shiftHz = 170;
    waveform.stopBits = 2;
    waveform.finalMarkBits = 3.5;
    waveform.amplitude = 0.4f;
    waveform.preambleLetters = 4;
    waveform.reverse = true;
    waveform.unshiftOnSpace = false;
    waveform.variant = logger::RttyBaudotVariant::UsTty;
    session.mode = logger::RadioMode::PacketLsb;
    session.leadMs = 220;
    session.tailMs = 130;
    session.commandTimeoutMs = 3000;
    session.maxPttMs = 90000;
    QString error;
    {
        QSettings settings(file, QSettings::IniFormat);
        QVERIFY2(logger::saveNativeRttyTxSettings(settings, config, error), qPrintable(error));
    }
    QSettings settings(file, QSettings::IniFormat);
    logger::NativeRttyTxSettings loaded;
    QVERIFY2(logger::loadNativeRttyTxSettings(settings, loaded, error), qPrintable(error));
    const auto &actual = loaded.session;
    QCOMPARE(actual.audio.output.deviceIndex, 3);
    QCOMPARE(actual.audio.output.deviceName, std::string("USB output"));
    QCOMPARE(actual.audio.output.hostApi, std::string("ALSA"));
    QCOMPARE(actual.audio.output.channel, 1);
    QCOMPARE(actual.audio.output.sampleRate, 48000.0);
    QCOMPARE(actual.audio.waveform.sampleRate, 48000.0);
    QCOMPARE(actual.audio.waveform.baud, 75.0);
    QCOMPARE(actual.audio.waveform.markHz, 2125.0);
    QCOMPARE(actual.audio.waveform.shiftHz, 170.0);
    QCOMPARE(actual.audio.waveform.stopBits, 2.0);
    QCOMPARE(actual.audio.waveform.finalMarkBits, 3.5);
    QCOMPARE(actual.audio.waveform.amplitude, 0.4f);
    QCOMPARE(actual.audio.waveform.preambleLetters, 4);
    QVERIFY(actual.audio.waveform.reverse);
    QVERIFY(!actual.audio.waveform.unshiftOnSpace);
    QCOMPARE(actual.audio.waveform.variant, logger::RttyBaudotVariant::UsTty);
    QCOMPARE(actual.mode, logger::RadioMode::PacketLsb);
    QCOMPARE(actual.leadMs, 220);
    QCOMPARE(actual.tailMs, 130);
    QCOMPARE(actual.commandTimeoutMs, 3000);
    QCOMPARE(actual.maxPttMs, 90000);

    const QString key = QStringLiteral("rtty/nativeTxConfig");
    const auto original = settings.value(key).toMap();
    for (const auto &field : {QStringLiteral("variant"), QStringLiteral("mode"),
                              QStringLiteral("reverse"), QStringLiteral("baud")}) {
        auto invalid = original;
        if (field == QLatin1String("baud")) invalid.remove(field);
        else invalid.insert(field, QStringLiteral("invalid"));
        settings.setValue(key, invalid);
        QVERIFY(!logger::loadNativeRttyTxSettings(settings, loaded, error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(loaded.session.audio.output.deviceIndex, 3);
    }
    auto fractional = original;
    fractional.insert(QStringLiteral("channel"), 1.5);
    settings.setValue(key, fractional);
    QVERIFY(!logger::loadNativeRttyTxSettings(settings, loaded, error));
    settings.setValue(key, original);
    config.session.audio.waveform.sampleRate = 12000;
    QVERIFY(!logger::saveNativeRttyTxSettings(settings, config, error));
    QCOMPARE(settings.value(key).toMap(), original);
    config.session.audio.waveform.sampleRate = 48000;
    config.session.leadMs = config.session.maxPttMs;
    QVERIFY(!logger::saveNativeRttyTxSettings(settings, config, error));
    QCOMPARE(settings.value(key).toMap(), original);
    config.session.leadMs = 0;
    config.session.audio.waveform.markHz = 24000;
    QVERIFY(!logger::saveNativeRttyTxSettings(settings, config, error));
    QCOMPARE(settings.value(key).toMap(), original);
}

void NativeRttyUiTest::fskSettingsRoundTripAndValidation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto file = directory.filePath(QStringLiteral("fsk.ini"));
    logger::NativeRttyFskSettings config;
    config.path = QStringLiteral("/not-an-open-device");
    config.output = logger::NativeRttyFskOutput::Rts;
    config.markAsserted = true;
    config.session.baud = 75;
    config.session.frame.stopBits = 2;
    config.session.frame.preambleLetters = 5;
    config.session.frame.unshiftOnSpace = false;
    config.session.frame.variant = logger::RttyBaudotVariant::UsTty;
    config.session.mode = logger::RadioMode::RttyReverse;
    config.session.maxLateness = std::chrono::microseconds(4000);
    config.session.leadMs = 220;
    config.session.tailMs = 130;
    config.session.commandTimeoutMs = 4000;
    config.session.maxPttMs = 90000;
    QString error;
    {
        QSettings settings(file, QSettings::IniFormat);
        QVERIFY2(logger::saveNativeRttyFskSettings(settings, config, error), qPrintable(error));
    }
    QSettings settings(file, QSettings::IniFormat);
    logger::NativeRttyFskSettings loaded;
    QVERIFY2(logger::loadNativeRttyFskSettings(settings, loaded, error), qPrintable(error));
    QCOMPARE(loaded.path, config.path);
    QCOMPARE(loaded.output, config.output);
    QCOMPARE(loaded.markAsserted, config.markAsserted);
    QCOMPARE(loaded.session.baud, config.session.baud);
    QCOMPARE(loaded.session.frame.stopBits, config.session.frame.stopBits);
    QCOMPARE(loaded.session.frame.preambleLetters, config.session.frame.preambleLetters);
    QCOMPARE(loaded.session.frame.unshiftOnSpace, config.session.frame.unshiftOnSpace);
    QCOMPARE(loaded.session.frame.variant, config.session.frame.variant);
    QCOMPARE(loaded.session.mode, config.session.mode);
    QCOMPARE(loaded.session.maxLateness.count(), config.session.maxLateness.count());
    QCOMPARE(loaded.session.leadMs, config.session.leadMs);
    QCOMPARE(loaded.session.tailMs, config.session.tailMs);
    QCOMPARE(loaded.session.commandTimeoutMs, config.session.commandTimeoutMs);
    QCOMPARE(loaded.session.maxPttMs, config.session.maxPttMs);

    const QString key = QStringLiteral("rtty/nativeFskConfig");
    const auto original = settings.value(key).toMap();
    for (const auto &field : {QStringLiteral("output"), QStringLiteral("mode"),
                              QStringLiteral("markAsserted"), QStringLiteral("baud")}) {
        auto invalid = original;
        if (field == QLatin1String("baud")) invalid.remove(field);
        else invalid.insert(field, QStringLiteral("invalid"));
        settings.setValue(key, invalid);
        QVERIFY(!logger::loadNativeRttyFskSettings(settings, loaded, error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(loaded.path, config.path);
    }
    auto invalid = original;
    invalid.insert(QStringLiteral("maxLatenessUs"), 1.5);
    settings.setValue(key, invalid);
    QVERIFY(!logger::loadNativeRttyFskSettings(settings, loaded, error));
    settings.setValue(key, original);
    config.session.maxLateness = std::chrono::milliseconds(10);
    QVERIFY(!logger::saveNativeRttyFskSettings(settings, config, error));
    QCOMPARE(settings.value(key).toMap(), original);
    config.output = logger::NativeRttyFskOutput::Uart;
    QVERIFY2(logger::saveNativeRttyFskSettings(settings, config, error), qPrintable(error));
    QVERIFY2(logger::loadNativeRttyFskSettings(settings, loaded, error), qPrintable(error));
    QCOMPARE(loaded.output, logger::NativeRttyFskOutput::Uart);
    config.session.maxPttMs = config.session.leadMs;
    QVERIFY(!logger::saveNativeRttyFskSettings(settings, config, error));
}

void NativeRttyUiTest::fskDialogValidatesConfiguration()
{
    logger::NativeRttyFskDialog dialog({}, {});
    dialog.show();
    auto *path = dialog.findChild<QLineEdit *>(QStringLiteral("rttyFskPath"));
    auto *output = dialog.findChild<QComboBox *>(QStringLiteral("rttyFskOutput"));
    auto *asserted = dialog.findChild<QCheckBox *>(QStringLiteral("rttyFskMarkAsserted"));
    auto *baud = dialog.findChild<QDoubleSpinBox *>(QStringLiteral("rttyFskBaud"));
    auto *lateness = dialog.findChild<QSpinBox *>(QStringLiteral("rttyFskLateness"));
    auto *error = dialog.findChild<QLabel *>(QStringLiteral("rttyFskSettingsError"));
    auto *buttons = dialog.findChild<QDialogButtonBox *>();
    QVERIFY(path && output && asserted && baud && lateness && error && buttons);
    buttons->button(QDialogButtonBox::Ok)->click();
    QVERIFY(dialog.isVisible());
    QVERIFY(!error->text().isEmpty());
    path->setText(QStringLiteral("/not-an-open-device"));
    baud->setValue(100);
    lateness->setValue(5000);
    buttons->button(QDialogButtonBox::Ok)->click();
    QVERIFY(dialog.isVisible());
    QVERIFY(!error->text().isEmpty());
    output->setCurrentIndex(output->findData(static_cast<int>(logger::NativeRttyFskOutput::Uart)));
    QVERIFY(!asserted->isEnabled());
    QVERIFY(!lateness->isEnabled());
    buttons->button(QDialogButtonBox::Ok)->click();
    QCOMPARE(dialog.result(), int(QDialog::Accepted));
    QCOMPARE(dialog.config().output, logger::NativeRttyFskOutput::Uart);
    QCOMPARE(dialog.config().path, QStringLiteral("/not-an-open-device"));
}

void NativeRttyUiTest::txDialogValidatesDevicesAndConfiguration()
{
    logger::NativeRttyTxDialog dialog({}, {}, nullptr, [](std::string &) {
        return std::vector<logger::RttyOutputDevice>{
            {3, "USB output", "ALSA", 2, 48000, true},
            {4, "Duplicate", "ALSA", 2, 48000, false},
            {5, "Duplicate", "ALSA", 2, 48000, false}};
    });
    dialog.show();
    auto *device = dialog.findChild<QComboBox *>(QStringLiteral("rttyTxOutputDevice"));
    auto *channel = dialog.findChild<QSpinBox *>(QStringLiteral("rttyTxOutputChannel"));
    auto *lead = dialog.findChild<QSpinBox *>(QStringLiteral("rttyTxLead"));
    auto *maximum = dialog.findChild<QSpinBox *>(QStringLiteral("rttyTxMaxPtt"));
    auto *error = dialog.findChild<QLabel *>(QStringLiteral("rttyTxSettingsError"));
    auto *buttons = dialog.findChild<QDialogButtonBox *>();
    QVERIFY(device && channel && lead && maximum && error && buttons);
    QTRY_VERIFY(device->isEnabled());
    device->setCurrentIndex(2);
    buttons->button(QDialogButtonBox::Ok)->click();
    QVERIFY(dialog.isVisible());
    QVERIFY(error->text().contains(QStringLiteral("uniquely")));
    device->setCurrentIndex(0);
    channel->setValue(3);
    buttons->button(QDialogButtonBox::Ok)->click();
    QVERIFY(error->text().contains(QStringLiteral("channel")));
    device->setCurrentIndex(1);
    channel->setValue(2);
    lead->setValue(500);
    maximum->setValue(500);
    buttons->button(QDialogButtonBox::Ok)->click();
    QVERIFY(dialog.isVisible());
    QVERIFY(!error->text().isEmpty());
    maximum->setValue(3000);
    buttons->button(QDialogButtonBox::Ok)->click();
    QCOMPARE(dialog.result(), int(QDialog::Accepted));
    QCOMPARE(dialog.config().session.audio.output.deviceIndex, 3);
    QCOMPARE(dialog.config().session.audio.output.deviceName, std::string("USB output"));
    QCOMPARE(dialog.config().session.audio.output.channel, 1);
    QCOMPARE(dialog.config().session.maxPttMs, 3000);
}

void NativeRttyUiTest::txDialogHandlesEnumerationFailureAndClosure()
{
    logger::NativeRttyTxSettings config;
    config.session.audio.output = {3, "Missing", "ALSA", 0, 12000};
    logger::NativeRttyTxDialog dialog(config, {}, nullptr, [](std::string &) {
        return std::vector<logger::RttyOutputDevice>{{3, "Other", "ALSA", 2, 48000, true}};
    });
    dialog.show();
    auto *device = dialog.findChild<QComboBox *>(QStringLiteral("rttyTxOutputDevice"));
    auto *error = dialog.findChild<QLabel *>(QStringLiteral("rttyTxSettingsError"));
    auto *buttons = dialog.findChild<QDialogButtonBox *>();
    QVERIFY(device && error && buttons);
    QTRY_VERIFY(device->isEnabled());
    buttons->button(QDialogButtonBox::Ok)->click();
    QVERIFY(dialog.isVisible());
    QVERIFY(!error->text().isEmpty());
    device->setCurrentIndex(0);
    buttons->button(QDialogButtonBox::Ok)->click();
    QCOMPARE(dialog.result(), int(QDialog::Accepted));

    logger::NativeRttyTxDialog unavailable({}, {}, nullptr, [](std::string &error) {
        error = "test output failure";
        return std::vector<logger::RttyOutputDevice>{};
    });
    unavailable.show();
    auto *unavailableDevice = unavailable.findChild<QComboBox *>(QStringLiteral("rttyTxOutputDevice"));
    auto *unavailableError = unavailable.findChild<QLabel *>(QStringLiteral("rttyTxSettingsError"));
    QTRY_VERIFY(unavailableDevice->isEnabled());
    QVERIFY(unavailableError->text().contains(QStringLiteral("test output failure")));
    unavailable.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
    QVERIFY(unavailable.isVisible());

    auto done = std::make_shared<std::atomic<bool>>(false);
    {
        logger::NativeRttyTxDialog pending({}, {}, nullptr, [done](std::string &) {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            *done = true;
            return std::vector<logger::RttyOutputDevice>{};
        });
        pending.show();
        QElapsedTimer elapsed;
        elapsed.start();
        pending.reject();
        QVERIFY(elapsed.elapsed() < 150);
    }
    QTRY_VERIFY(done->load());
    QCoreApplication::processEvents();
}

void NativeRttyUiTest::selectsDeviceAndValidatesDialog()
{
    logger::NativeRttySettings initial;
    logger::NativeRttyDialog dialog(initial, {}, nullptr, [](std::string &) {
        return std::vector<logger::RttyInputDevice>{
            {3, "USB interface", "ALSA", 2, 48000, false},
            {4, "Duplicate", "ALSA", 2, 48000, false},
            {5, "Duplicate", "ALSA", 2, 48000, false}};
    });
    dialog.show();
    auto *device = dialog.findChild<QComboBox *>(QStringLiteral("rttyInputDevice"));
    auto *channel = dialog.findChild<QSpinBox *>(QStringLiteral("rttyInputChannel"));
    auto *baud = dialog.findChild<QDoubleSpinBox *>(QStringLiteral("rttyBaud"));
    auto *error = dialog.findChild<QLabel *>(QStringLiteral("rttySettingsError"));
    auto *buttons = dialog.findChild<QDialogButtonBox *>();
    QVERIFY(device && channel && baud && error && buttons);
    QTRY_VERIFY(device->isEnabled());
    QCOMPARE(device->count(), 4);
    device->setCurrentIndex(2);
    buttons->button(QDialogButtonBox::Ok)->click();
    QVERIFY(dialog.isVisible());
    QVERIFY(error->text().contains(QStringLiteral("uniquely")));
    device->setCurrentIndex(1);
    channel->setValue(3);
    buttons->button(QDialogButtonBox::Ok)->click();
    QVERIFY(dialog.isVisible());
    QVERIFY(error->text().contains(QStringLiteral("channel")));
    channel->setValue(2);
    baud->setValue(75);
    auto *correlator = dialog.findChild<QCheckBox *>(QStringLiteral("rttyEngine-gtty-correlator"));
    QVERIFY(correlator);
    correlator->setChecked(true);
    buttons->button(QDialogButtonBox::Ok)->click();
    QCOMPARE(dialog.result(), int(QDialog::Accepted));
    const auto config = dialog.config();
    QCOMPARE(config.receiver.input.deviceIndex, 3);
    QCOMPARE(config.receiver.input.deviceName, std::string("USB interface"));
    QCOMPARE(config.receiver.input.hostApi, std::string("ALSA"));
    QCOMPARE(config.receiver.input.channel, 1);
    QCOMPARE(config.receiver.decoder.baud, 75.0);
    QCOMPARE(config.receiver.additionalEngines.size(), std::size_t{1});
    QCOMPARE(config.receiver.additionalEngines.front(), logger::RttyDecoderEngine::Correlator);
}

void NativeRttyUiTest::restartsWithLatestConfiguration()
{
    auto state = std::make_shared<InputState>();
    QMainWindow window;
    logger::NativeRttyPanels panels(window, std::make_unique<TestInput>(state));
    window.show();
    panels.setActive(true);
    QTRY_COMPARE(state->opens.load(), 1);
    state->blockClose = true;
    logger::RttyAudioReceiverConfig config;
    config.input.channel = 0;
    QElapsedTimer elapsed;
    elapsed.start();
    panels.setConfiguration(config);
    QTRY_VERIFY(state->enteredClose.load());
    config.input.channel = 1;
    panels.setConfiguration(config);
    QVERIFY(elapsed.elapsed() < 500);
    QCOMPARE(state->opens.load(), 1);
    state->blockClose = false;
    QTRY_COMPARE(state->opens.load(), 2);
    QCOMPARE(state->channel.load(), 1);
    panels.setActive(false);
}

void NativeRttyUiTest::decodesWithSelectedBaud()
{
    auto state = std::make_shared<InputState>();
    state->samples = signal(75);
    QMainWindow window;
    logger::NativeRttyPanels panels(window, std::make_unique<TestInput>(state));
    logger::RttyAudioReceiverConfig config;
    config.decoder.baud = 75;
    panels.setConfiguration(config);
    window.show();
    panels.setActive(true);
    auto *text = window.findChild<QPlainTextEdit *>(QStringLiteral("nativeRttyText"));
    QVERIFY(text);
    QTRY_VERIFY_WITH_TIMEOUT(text->toPlainText().contains(QStringLiteral("CQ TEST")), 3000);
    panels.setActive(false);
}

void NativeRttyUiTest::rejectsUnavailableSavedDevice()
{
    logger::NativeRttySettings config;
    config.receiver.input.deviceIndex = 3;
    config.receiver.input.deviceName = "Old device";
    config.receiver.input.hostApi = "ALSA";
    logger::NativeRttyDialog dialog(config, {}, nullptr, [](std::string &) {
        return std::vector<logger::RttyInputDevice>{
            {3, "Different device", "ALSA", 2, 48000, false}};
    });
    dialog.show();
    auto *device = dialog.findChild<QComboBox *>(QStringLiteral("rttyInputDevice"));
    auto *error = dialog.findChild<QLabel *>(QStringLiteral("rttySettingsError"));
    auto *buttons = dialog.findChild<QDialogButtonBox *>();
    QTRY_VERIFY(device->isEnabled());
    buttons->button(QDialogButtonBox::Ok)->click();
    QVERIFY(dialog.isVisible());
    QVERIFY(!error->text().isEmpty());
    device->setCurrentIndex(0);
    buttons->button(QDialogButtonBox::Ok)->click();
    QCOMPARE(dialog.result(), int(QDialog::Accepted));
    QCOMPARE(dialog.config().receiver.input.deviceIndex, -1);
}

void NativeRttyUiTest::closesDialogDuringEnumeration()
{
    auto done = std::make_shared<std::atomic<bool>>(false);
    {
        logger::NativeRttyDialog dialog({}, {}, nullptr, [done](std::string &) {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            *done = true;
            return std::vector<logger::RttyInputDevice>{};
        });
        dialog.show();
        QElapsedTimer elapsed;
        elapsed.start();
        dialog.reject();
        QVERIFY(elapsed.elapsed() < 150);
    }
    QTRY_VERIFY(done->load());
    QCoreApplication::processEvents();
}

void NativeRttyUiTest::showsUnavailableBackend()
{
#ifdef LOGGER_TEST_NO_PORTAUDIO
    QMainWindow window;
    logger::NativeRttyPanels panels(window);
    window.show();
    panels.setActive(true);
    auto *status = window.findChild<QLabel *>(QStringLiteral("nativeRttyStatus"));
    QVERIFY(status);
    QTRY_VERIFY(status->text().contains(QStringLiteral("without PortAudio")));
    panels.setActive(false);
    logger::NativeRttyTxDialog txDialog({}, {});
    txDialog.show();
    auto *device = txDialog.findChild<QComboBox *>(QStringLiteral("rttyTxOutputDevice"));
    auto *error = txDialog.findChild<QLabel *>(QStringLiteral("rttyTxSettingsError"));
    QVERIFY(device && error);
    QTRY_VERIFY(device->isEnabled());
    QVERIFY(error->text().contains(QStringLiteral("without PortAudio")));
    txDialog.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
    QVERIFY(txDialog.isVisible());
#else
    QSKIP("PortAudio is enabled");
#endif
}

QTEST_MAIN(NativeRttyUiTest)
#include "test_native_rtty_ui.moc"
