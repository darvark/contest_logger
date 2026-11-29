#include "logger/network/online_score_publisher.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>

namespace logger {

OnlineScorePublisher::OnlineScorePublisher(QObject *parent, QNetworkAccessManager *manager)
    : QObject(parent), m_manager(manager != nullptr ? manager : new QNetworkAccessManager(this))
{
}

bool OnlineScorePublisher::send(const QByteArray &xml, const QString &username,
                                const QString &password, QString *error)
{
    if (error != nullptr) {
        error->clear();
    }
    const QString account = username.trimmed();
    if (isSending() || xml.isEmpty() || account.isEmpty() || account.contains(QLatin1Char(':'))
        || password.isEmpty()) {
        if (error != nullptr) {
            *error = tr("A score, account and password are required; only one request can run at a time.");
        }
        return false;
    }
    QNetworkRequest request(QUrl(QStringLiteral("https://contestonlinescore.com/post/")));
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/xml"));
    request.setRawHeader("Authorization", "Basic " + (account.toUtf8() + ':'
                                                      + password.toUtf8()).toBase64());
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(15000);
    QNetworkReply *reply = m_manager->post(request, xml);
    m_reply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        if (m_reply != reply) {
            reply->deleteLater();
            return;
        }
        m_reply.clear();
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        bool success = false;
        QString message;
        if (reply->error() != QNetworkReply::NoError) {
            message = tr("Network error: %1").arg(reply->errorString());
        } else if (httpStatus < 200 || httpStatus >= 300) {
            message = tr("HTTP request failed (status %1).").arg(httpStatus);
        } else {
            const QByteArray body = reply->read(65537);
            QJsonParseError parseError;
            const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
            if (body.size() > 65536 || parseError.error != QJsonParseError::NoError
                || !document.isObject() || !document.object().value(QStringLiteral("status")).isDouble()) {
                message = tr("Invalid scoreboard response.");
            } else {
                const int status = document.object().value(QStringLiteral("status")).toInt();
                success = status == 200;
                message = success ? tr("Score accepted.")
                                  : tr("Scoreboard rejected the score (status %1).").arg(status);
            }
        }
        reply->deleteLater();
        emit finished(success, message);
    });
    return true;
}

bool OnlineScorePublisher::isSending() const
{
    return !m_reply.isNull();
}

void OnlineScorePublisher::cancel()
{
    QNetworkReply *reply = m_reply.data();
    m_reply.clear();
    if (reply != nullptr) {
        reply->abort();
        reply->deleteLater();
    }
}

} // namespace logger