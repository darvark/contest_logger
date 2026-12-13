// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QPointer>
#include <QUrl>
#include <QVariant>

#include <functional>

class QNetworkAccessManager;
class QNetworkReply;

namespace logger {

class GttyClient final : public QObject {
    Q_OBJECT
public:
    using Completion = std::function<void(const QVariant &, const QString &)>;

    explicit GttyClient(QObject *parent = nullptr);
    void setEndpoint(const QUrl &endpoint);
    bool busy() const;
    bool call(const QString &method, const QVariantList &arguments, Completion completion);
    void cancel();

private:
    QNetworkAccessManager *m_network;
    QPointer<QNetworkReply> m_reply;
    QUrl m_endpoint;
};

} // namespace logger
