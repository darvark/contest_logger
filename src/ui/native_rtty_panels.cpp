// SPDX-License-Identifier: GPL-3.0-only
#include "logger/ui/native_rtty_panels.h"
#include "logger/ui/native_rtty_settings.h"
#include "logger/rtty/rtty_tx_session.h"

#include <QAction>
#include <QDockWidget>
#include <QLabel>
#include <QMainWindow>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QTextCursor>
#include <QTextDocument>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <limits>
#include <utility>

namespace logger {

namespace {
void appendText(QPlainTextEdit *text, const std::string &received, bool &truncated)
{
    if (received.empty()) return;
    auto cursor = text->textCursor();
    cursor.movePosition(QTextCursor::End);
    cursor.insertText(QString::fromLatin1(received.data(), static_cast<qsizetype>(received.size())));
    constexpr int maxCharacters = 100000;
    const int excess = text->document()->characterCount() - 1 - maxCharacters;
    if (excess > 0) {
        cursor.setPosition(0);
        cursor.setPosition(excess, QTextCursor::KeepAnchor);
        cursor.removeSelectedText();
        truncated = true;
    }
    cursor.movePosition(QTextCursor::End);
    text->setTextCursor(cursor);
}
}

class RttyScopeWidget final : public QWidget {
public:
    explicit RttyScopeWidget(QWidget *parent) : QWidget(parent)
    {
        setObjectName(QStringLiteral("nativeRttyScope"));
        setMinimumSize(120, 120);
    }

    void setPoints(std::vector<RttyScopePoint> points)
    {
        m_points = std::move(points);
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), Qt::black);
        const QPointF center = rect().center();
        const qreal radius = std::min(width(), height()) * 0.48;
        painter.setPen(QColor(65, 65, 65));
        painter.drawLine(QPointF(center.x() - radius, center.y()),
                         QPointF(center.x() + radius, center.y()));
        painter.drawLine(QPointF(center.x(), center.y() - radius),
                         QPointF(center.x(), center.y() + radius));
        painter.setPen(QColor(40, 255, 100));
        for (const auto &point : m_points) {
            painter.drawPoint(QPointF(center.x() + std::clamp(point.x, -1.0f, 1.0f) * radius,
                                      center.y() - std::clamp(point.y, -1.0f, 1.0f) * radius));
        }
    }

private:
    std::vector<RttyScopePoint> m_points;
};

NativeRttyPanels::NativeRttyPanels(QMainWindow &window, std::unique_ptr<RttyAudioInput> input)
    : QObject(&window), m_receiver(std::move(input)),
      m_scopeDock(new QDockWidget(tr("RTTY XY scope"), &window)),
      m_textDock(new QDockWidget(tr("RTTY text - GTTY Matched"), &window)),
      m_scope(new RttyScopeWidget(m_scopeDock)), m_text(new QPlainTextEdit(m_textDock)),
      m_txText(new QPlainTextEdit(m_textDock)),
      m_status(new QLabel(m_textDock)), m_txNotice(new QLabel(m_textDock)),
      m_clear(new QPushButton(m_textDock)), m_timer(new QTimer(this))
{
    m_scopeDock->setObjectName(QStringLiteral("nativeRttyScopeDock"));
    m_textDock->setObjectName(QStringLiteral("nativeRttyTextDock"));
    m_scopeDock->setWidget(m_scope);
    auto *content = new QWidget(m_textDock);
    auto *layout = new QVBoxLayout(content);
    m_status->setObjectName(QStringLiteral("nativeRttyStatus"));
    m_status->setWordWrap(true);
    m_txNotice->setWordWrap(true);
    m_text->setObjectName(QStringLiteral("nativeRttyText"));
    m_text->setReadOnly(true);
    m_txText->setObjectName(QStringLiteral("nativeRttyTxText"));
    m_txText->setReadOnly(true);
    m_txText->setMaximumHeight(100);
    m_txText->hide();
    m_clear->setObjectName(QStringLiteral("nativeRttyClear"));
    connect(m_clear, &QPushButton::clicked, this, [this] {
        m_text->clear();
        m_txText->clear();
        m_historyTruncated = false;
        m_txHistoryTruncated = false;
        updateTxNotices();
    });
    layout->addWidget(m_status);
    layout->addWidget(m_text);
    layout->addWidget(m_txNotice);
    layout->addWidget(m_txText);
    layout->addWidget(m_clear);
    m_textDock->setWidget(content);
    window.addDockWidget(Qt::BottomDockWidgetArea, m_scopeDock);
    window.addDockWidget(Qt::BottomDockWidgetArea, m_textDock);
    const auto engines = selectableAdditionalRttyEngines();
    m_additional.reserve(engines.size());
    for (const auto engine : engines) {
        auto *dock = new QDockWidget(&window);
        dock->setObjectName(QStringLiteral("nativeRttyTextDock-") + additionalRttyEngineId(engine));
        auto *content = new QWidget(dock);
        auto *layout = new QVBoxLayout(content);
        auto *status = new QLabel(content);
        auto *text = new QPlainTextEdit(content);
        auto *txText = new QPlainTextEdit(content);
        auto *notice = new QLabel(content);
        auto *clear = new QPushButton(content);
        status->setWordWrap(true);
        notice->setWordWrap(true);
        text->setReadOnly(true);
        text->setObjectName(QStringLiteral("nativeRttyText-") + additionalRttyEngineId(engine));
        txText->setObjectName(QStringLiteral("nativeRttyTxText-") + additionalRttyEngineId(engine));
        txText->setReadOnly(true);
        txText->setMaximumHeight(100);
        txText->hide();
        layout->addWidget(status);
        layout->addWidget(text);
        layout->addWidget(notice);
        layout->addWidget(txText);
        layout->addWidget(clear);
        dock->setWidget(content);
        window.addDockWidget(Qt::BottomDockWidgetArea, dock);
        dock->hide();
        dock->toggleViewAction()->setVisible(false);
        const auto index = m_additional.size();
        m_additional.push_back({engine, dock, text, txText, status, notice, clear});
        connect(clear, &QPushButton::clicked, this, [this, index] {
            m_additional[index].text->clear();
            m_additional[index].txText->clear();
            m_additional[index].historyTruncated = false;
            m_additional[index].txHistoryTruncated = false;
            updateTxNotices();
        });
    }
    m_scopeDock->hide();
    m_textDock->hide();
    m_timer->setInterval(100);
    connect(m_timer, &QTimer::timeout, this, &NativeRttyPanels::poll);
    m_timer->start();
    retranslate();
}

void NativeRttyPanels::setActive(bool active)
{
    if (m_active == active) {
        if (!active) {
            m_scopeDock->hide();
            m_textDock->hide();
            updateAdditionalVisibility();
        }
        return;
    }
    m_active = active;
    m_retryScheduled = false;
    m_retryError.clear();
    m_recoveryNotice.clear();
    m_startPending = active && m_configError.isEmpty();
    if (active) {
        m_scopeDock->setVisible(m_scopeVisible);
        m_textDock->setVisible(m_textVisible);
    } else {
        m_scopeVisible = !m_scopeDock->isHidden();
        m_textVisible = !m_textDock->isHidden();
        for (auto &panel : m_additional) {
            if (panel.enabled) panel.visible = !panel.dock->isHidden();
        }
        m_receiver.requestStop();
        m_scope->setPoints({});
        m_scopeDock->hide();
        m_textDock->hide();
    }
    updateAdditionalVisibility();
    poll();
}

void NativeRttyPanels::setConfiguration(const RttyAudioReceiverConfig &config, const QString &error)
{
    m_config = config;
    m_retryScheduled = false;
    m_retryError.clear();
    m_recoveryNotice.clear();
    for (auto &panel : m_additional) {
        const bool enabled = std::find(config.additionalEngines.begin(), config.additionalEngines.end(),
                                       panel.engine) != config.additionalEngines.end();
        panel.dock->toggleViewAction()->setVisible(m_active && enabled);
        if (enabled != panel.enabled) {
            if (m_active && panel.enabled) panel.visible = !panel.dock->isHidden();
            panel.dock->setVisible(m_active && enabled && panel.visible);
        }
        panel.enabled = enabled;
    }
    m_configError = error;
    m_startPending = m_active && error.isEmpty();
    if (m_active) m_receiver.requestStop();
    m_scope->setPoints({});
    poll();
}

void NativeRttyPanels::retranslate()
{
    m_scopeDock->setWindowTitle(tr("RTTY XY scope"));
    m_textDock->setWindowTitle(tr("RTTY text - GTTY Matched"));
    m_clear->setText(tr("Clear text"));
    for (auto &panel : m_additional) {
        panel.dock->setWindowTitle(tr("RTTY text - %1").arg(additionalRttyEngineLabel(panel.engine)));
        panel.clear->setText(tr("Clear text"));
    }
    updateTxNotices();
    poll();
}

void NativeRttyPanels::setTxSession(RttyTxSession *session)
{
    pollTx();
    m_txSession = session;
    if (session) m_hasTxSession = true;
    m_txText->setVisible(m_hasTxSession);
    for (auto &panel : m_additional) panel.txText->setVisible(m_hasTxSession);
    updateTxNotices();
}

void NativeRttyPanels::pollTx()
{
    if (!m_txSession) return;
    const auto progress = m_txSession->takeOutputText();
    appendText(m_txText, progress.text, m_txHistoryTruncated);
    for (auto &panel : m_additional) appendText(panel.txText, progress.text, panel.txHistoryTruncated);
    const quint64 dropped = static_cast<quint64>(progress.droppedCharacters);
    m_txDropped = dropped > std::numeric_limits<quint64>::max() - m_txDropped
        ? std::numeric_limits<quint64>::max() : m_txDropped + dropped;
    if (!progress.text.empty() || dropped) updateTxNotices();
}

void NativeRttyPanels::updateTxNotices()
{
    const auto notice = [this](bool truncated) {
        if (!m_hasTxSession)
            return tr("RX only. Native TX is not available; configured GTTY TX remains active.");
        QString result = tr("TX output progress, not confirmation of RF.");
        if (m_txDropped)
            result += tr(" | Progress characters lost: %1").arg(m_txDropped);
        if (truncated) result += tr(" | Older TX progress was removed");
        return result;
    };
    m_txNotice->setText(notice(m_txHistoryTruncated));
    for (auto &panel : m_additional)
        panel.txNotice->setText(notice(panel.txHistoryTruncated));
}

std::vector<QDockWidget *> NativeRttyPanels::additionalTextDocks() const
{
    std::vector<QDockWidget *> docks;
    for (const auto &panel : m_additional) docks.push_back(panel.dock);
    return docks;
}

void NativeRttyPanels::loadVisibility(QSettings &settings)
{
    m_scopeVisible = settings.value(QStringLiteral("ui/nativeRtty/visibleScope"), true).toBool();
    m_textVisible = settings.value(QStringLiteral("ui/nativeRtty/visibleText"), true).toBool();
    for (auto &panel : m_additional) {
        panel.visible = settings.value(QStringLiteral("ui/nativeRtty/visible-")
                                           + additionalRttyEngineId(panel.engine), true).toBool();
    }
    if (m_active) {
        m_scopeDock->setVisible(m_scopeVisible);
        m_textDock->setVisible(m_textVisible);
        updateAdditionalVisibility();
    }
}

void NativeRttyPanels::saveVisibility(QSettings &settings) const
{
    settings.setValue(QStringLiteral("ui/nativeRtty/visibleScope"),
                      m_active ? !m_scopeDock->isHidden() : m_scopeVisible);
    settings.setValue(QStringLiteral("ui/nativeRtty/visibleText"),
                      m_active ? !m_textDock->isHidden() : m_textVisible);
    for (const auto &panel : m_additional) {
        settings.setValue(QStringLiteral("ui/nativeRtty/visible-") + additionalRttyEngineId(panel.engine),
                          m_active && panel.enabled ? !panel.dock->isHidden() : panel.visible);
    }
}

void NativeRttyPanels::resetVisibility()
{
    m_scopeVisible = true;
    m_textVisible = true;
    for (auto &panel : m_additional) panel.visible = true;
    if (m_active) {
        m_scopeDock->show();
        m_textDock->show();
        updateAdditionalVisibility();
    }
}

void NativeRttyPanels::updateAdditionalVisibility()
{
    for (auto &panel : m_additional) {
        panel.dock->toggleViewAction()->setVisible(m_active && panel.enabled);
        panel.dock->setVisible(m_active && panel.enabled && panel.visible);
    }
}

void NativeRttyPanels::poll()
{
    pollTx();
    auto snapshot = m_receiver.takeSnapshot();
    appendText(m_text, snapshot.text, m_historyTruncated);
    for (const auto &decoded : snapshot.additional) {
        const auto panel = std::find_if(m_additional.begin(), m_additional.end(),
            [&](const AdditionalPanel &item) { return item.engine == decoded.engine; });
        if (panel != m_additional.end()) appendText(panel->text, decoded.text, panel->historyTruncated);
    }
    if (m_active && !snapshot.scope.empty()) m_scope->setPoints(std::move(snapshot.scope));

    if (!m_configError.isEmpty()) {
        QString status = tr("RTTY settings error: %1").arg(m_configError);
        if (snapshot.state == RttyAudioReceiverState::Error)
            status += tr(" | RTTY RX error: %1").arg(QString::fromStdString(snapshot.error));
        m_status->setText(status);
        for (auto &panel : m_additional) panel.status->setText(status);
        return;
    }
    if (m_startPending && (snapshot.state == RttyAudioReceiverState::Stopped
                            || snapshot.state == RttyAudioReceiverState::Error)) {
        m_startPending = false;
        if (snapshot.state != RttyAudioReceiverState::Error || m_errorShown) {
            std::string error;
            if (!m_receiver.start(m_config, error)) {
                const QString status = tr("RTTY RX error: %1").arg(QString::fromStdString(error));
                m_status->setText(status);
                for (auto &panel : m_additional) panel.status->setText(status);
                m_errorShown = true;
                return;
            }
            m_errorShown = false;
            m_status->setText(tr("RTTY RX starting"));
            for (auto &panel : m_additional) panel.status->setText(tr("RTTY RX starting"));
            return;
        }
    }
    if (m_active && !m_startPending && snapshot.state == RttyAudioReceiverState::Error) {
        m_scope->setPoints({});
        if (snapshot.failure == RttyAudioReceiverFailure::RetryableInput
            && m_config.input.deviceIndex >= 0 && !m_config.input.deviceName.empty()
            && !m_config.input.hostApi.empty()) {
            if (!m_retryScheduled) {
                m_retryScheduled = true;
                m_retryDelay.start();
                m_retryError = QString::fromStdString(snapshot.error);
                m_recoveryNotice = m_retryError;
            }
            if (m_retryDelay.hasExpired(2000)) {
                m_retryScheduled = false;
                std::string error;
                if (!m_receiver.start(m_config, error)) {
                    const QString status = tr("RTTY RX error: %1").arg(QString::fromStdString(error));
                    m_status->setText(status);
                    for (auto &panel : m_additional) panel.status->setText(status);
                    m_errorShown = true;
                    return;
                }
                m_errorShown = false;
                const QString status = tr("RTTY RX restarting after error: %1").arg(m_retryError);
                m_status->setText(status);
                for (auto &panel : m_additional) panel.status->setText(status);
                return;
            }
            m_errorShown = true;
            const QString status = tr("RTTY RX error: %1 | retrying input").arg(m_retryError);
            m_status->setText(status);
            for (auto &panel : m_additional) panel.status->setText(status);
            return;
        }
    } else {
        m_retryScheduled = false;
    }
    QString status;
    switch (snapshot.state) {
    case RttyAudioReceiverState::Stopped: status = tr("RTTY RX stopped"); break;
    case RttyAudioReceiverState::Starting: status = tr("RTTY RX starting"); break;
    case RttyAudioReceiverState::Running: status = tr("RTTY RX active (%1 Hz)").arg(snapshot.sampleRate); break;
    case RttyAudioReceiverState::Stopping: status = tr("RTTY RX stopping"); break;
    case RttyAudioReceiverState::Error:
        status = tr("RTTY RX error: %1").arg(QString::fromStdString(snapshot.error));
        if (m_active) m_errorShown = true;
        break;
    }
    if (snapshot.state == RttyAudioReceiverState::Running && !m_recoveryNotice.isEmpty()) {
        status += tr(" | Reception was interrupted; text may be missing: %1").arg(m_recoveryNotice);
    }
    if (snapshot.discontinuities || snapshot.droppedSamples) {
        status += tr(" | Gaps: %1, discarded samples: %2")
                      .arg(snapshot.discontinuities).arg(snapshot.droppedSamples);
    }
    m_status->setText(status + (m_historyTruncated ? tr(" | Older text was removed") : QString()));
    for (auto &panel : m_additional) {
        QString panelStatus = status;
        if (panel.historyTruncated) panelStatus += tr(" | Older text was removed");
        panel.status->setText(panelStatus);
    }
}

} // namespace logger
