// SPDX-License-Identifier: GPL-3.0-only
/*
 * Copyright (C) 2026 Marcin SP6MI.
 */

#pragma once

#include "logger/data/central_repository.h"

#include <QHash>
#include <QDeadlineTimer>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QSslCertificate>
#include <QSslKey>
#include <QSet>
#include <QString>

#include <memory>

class QSslSocket;
class QTimer;

namespace logger {

class TlsTcpServer;

class SyncServer final : public QObject {
    Q_OBJECT

public:
    explicit SyncServer(CentralRepository &repository, QObject *parent = nullptr);
    ~SyncServer() override;

    bool listen(const QString &address, quint16 port,
                const QString &certificatePath, const QString &privateKeyPath,
                const QString &tokenFilePath, int maximumConnections,
                QString *error = nullptr);
    bool listenTrustedNetwork(const QString &address, quint16 port,
                              int maximumConnections, QString *error = nullptr);
    void close();
    quint16 serverPort() const;
    int activeConnections() const;
    QJsonArray connectedStations(const QString &logUuid) const;
    bool hostOpenLog(const QString &logUuid, const QString &stationName,
                     QString *error = nullptr);
    void setHostOperatingState(const QString &band, const QString &mode);
    bool acquireHostTx(const QString &band, QString *blockingStation);
    void releaseHostTx(const QString &band);

signals:
    void logChanged();

private:
    struct ClientSession;
    struct TxLease {
        QString owner;
        QString station;
        QDeadlineTimer deadline;
    };

    bool acquireTx(const QString &logUuid, const QString &band,
                   const QString &owner, const QString &station,
                   QString *blockingStation);
    void releaseTx(const QString &logUuid, const QString &band,
                   const QString &owner);
    void beginTls(QSslSocket *socket);
    bool stationCanAccessLog(const ClientSession *session,
                             const QString &logUuid) const;
    void processFrames(QSslSocket *socket);
    void processMessage(QSslSocket *socket, const QByteArray &frame);
    void sendMessage(QSslSocket *socket, int protocolVersion,
                     const QString &requestId, const QString &type,
                     const QJsonObject &payload);
    void sendError(QSslSocket *socket, int protocolVersion,
                   const QString &requestId, const QString &code,
                   const QString &message, bool retryable = false,
                   const QJsonObject &context = {});
    void notifyLogRevision(const QString &logUuid, qint64 revision);
    void closeSession(QSslSocket *socket);
    void touchSession(QSslSocket *socket);
    bool runEventRetention(QString *error = nullptr);

    CentralRepository &m_repository;
    std::unique_ptr<TlsTcpServer> m_server;
    std::unique_ptr<QTimer> m_eventRetentionTimer;
    QHash<QSslSocket *, ClientSession *> m_sessions;
    QHash<QString, TxLease> m_txLeases;
    QDeadlineTimer m_txRecovery;
    QHash<QString, QJsonObject> m_credentials;
    QSslCertificate m_certificate;
    QSslKey m_privateKey;
    int m_maximumConnections = 0;
    bool m_trustedNetworkMode = false;
    QString m_hostedLogUuid;
    QJsonObject m_hostIdentity;
    QTimer *m_hostTimer = nullptr;
    qint64 m_hostRevision = -1;
};

} // namespace logger
