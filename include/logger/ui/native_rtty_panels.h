// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "logger/rtty/rtty_audio_receiver.h"

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <memory>

class QDockWidget;
class QLabel;
class QMainWindow;
class QPlainTextEdit;
class QSettings;
class QTimer;
class QPushButton;

namespace logger {

class RttyScopeWidget;
class RttyTxSession;

class NativeRttyPanels final : public QObject {
    Q_OBJECT
public:
    explicit NativeRttyPanels(QMainWindow &window,
                              std::unique_ptr<RttyAudioInput> input = makeRttyAudioInput());
    void setActive(bool active);
    void setConfiguration(const RttyAudioReceiverConfig &config, const QString &error = {});
    void retranslate();
    void loadVisibility(QSettings &settings);
    void saveVisibility(QSettings &settings) const;
    void resetVisibility();
    // The session remains owned by the caller and must outlive attachment.
    void setTxSession(RttyTxSession *session);
    QDockWidget *scopeDock() const { return m_scopeDock; }
    QDockWidget *textDock() const { return m_textDock; }
    std::vector<QDockWidget *> additionalTextDocks() const;

private:
    struct AdditionalPanel {
        RttyDecoderEngine engine;
        QDockWidget *dock;
        QPlainTextEdit *text;
        QPlainTextEdit *txText;
        QLabel *status;
        QLabel *txNotice;
        QPushButton *clear;
        bool enabled = false;
        bool historyTruncated = false;
        bool txHistoryTruncated = false;
        bool visible = true;
    };

    void poll();
    void pollTx();
    void updateTxNotices();
    void updateAdditionalVisibility();

    RttyAudioReceiver m_receiver;
    RttyAudioReceiverConfig m_config;
    QString m_configError;
    QString m_retryError;
    QString m_recoveryNotice;
    QElapsedTimer m_retryDelay;
    QDockWidget *m_scopeDock;
    QDockWidget *m_textDock;
    RttyScopeWidget *m_scope;
    QPlainTextEdit *m_text;
    QPlainTextEdit *m_txText;
    QLabel *m_status;
    QLabel *m_txNotice;
    QPushButton *m_clear;
    QTimer *m_timer;
    std::vector<AdditionalPanel> m_additional;
    QPointer<RttyTxSession> m_txSession;
    quint64 m_txDropped = 0;
    bool m_txHistoryTruncated = false;
    bool m_hasTxSession = false;
    bool m_active = false;
    bool m_startPending = false;
    bool m_errorShown = false;
    bool m_retryScheduled = false;
    bool m_historyTruncated = false;
    bool m_scopeVisible = true;
    bool m_textVisible = true;
};

} // namespace logger
