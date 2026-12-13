// SPDX-License-Identifier: GPL-3.0-only
#include "logger/network/gtty_client.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

namespace logger {

GttyClient::GttyClient(QObject *parent)
    : QObject(parent), m_network(new QNetworkAccessManager(this))
{
}

void GttyClient::setEndpoint(const QUrl &endpoint)
{
    cancel();
    m_endpoint = endpoint;
}

bool GttyClient::busy() const
{
    return !m_reply.isNull();
}

bool GttyClient::call(const QString &method, const QVariantList &arguments,
                      Completion completion)
{
    if (busy() || !m_endpoint.isValid() || m_endpoint.scheme() != QLatin1String("http")
        || m_endpoint.host().isEmpty() || method.isEmpty()) {
        return false;
    }
    QByteArray body;
    QXmlStreamWriter writer(&body);
    writer.writeStartDocument();
    writer.writeStartElement(QStringLiteral("methodCall"));
    writer.writeTextElement(QStringLiteral("methodName"), method);
    writer.writeStartElement(QStringLiteral("params"));
    for (const QVariant &argument : arguments) {
        writer.writeStartElement(QStringLiteral("param"));
        writer.writeStartElement(QStringLiteral("value"));
        if (argument.metaType().id() == QMetaType::Int) {
            writer.writeTextElement(QStringLiteral("int"), argument.toString());
        } else {
            writer.writeTextElement(QStringLiteral("string"), argument.toString());
        }
        writer.writeEndElement();
        writer.writeEndElement();
    }
    writer.writeEndElement();
    writer.writeEndElement();
    writer.writeEndDocument();

    QNetworkRequest request(m_endpoint);
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("text/xml"));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::ManualRedirectPolicy);
    QNetworkReply *reply = m_network->post(request, body);
    m_reply = reply;
    auto *timer = new QTimer(reply);
    timer->setSingleShot(true);
    connect(timer, &QTimer::timeout, reply, &QNetworkReply::abort);
    timer->start(3000);
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, completion = std::move(completion)] {
        if (m_reply != reply) {
            reply->deleteLater();
            return;
        }
        m_reply.clear();
        QString error;
        QVariant result;
        if (reply->error() != QNetworkReply::NoError) {
            error = reply->errorString();
        } else if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200) {
            error = tr("Unexpected HTTP response from GTTY.");
        } else {
            const QByteArray data = reply->read(65537);
            if (data.size() > 65536) {
                error = tr("GTTY response is too large.");
            } else {
                QXmlStreamReader xml(data);
                bool response = false;
                bool fault = false;
                bool value = false;
                QString text;
                while (!xml.atEnd()) {
                    xml.readNext();
                    if (xml.isStartElement()) {
                        if (xml.name() == QLatin1String("methodResponse")) response = true;
                        if (xml.name() == QLatin1String("fault")) fault = true;
                        if (xml.name() == QLatin1String("value") && !value) {
                            value = true;
                            text = xml.readElementText(QXmlStreamReader::IncludeChildElements);
                        }
                    }
                }
                if (xml.hasError() || !response || !value) {
                    error = tr("Invalid XML-RPC response from GTTY.");
                } else if (fault) {
                    error = tr("GTTY XML-RPC fault: %1").arg(text.trimmed());
                } else {
                    result = text;
                }
            }
        }
        reply->deleteLater();
        completion(result, error);
    });
    return true;
}

void GttyClient::cancel()
{
    QNetworkReply *reply = m_reply.data();
    m_reply.clear();
    if (reply) {
        reply->abort();
    }
}

} // namespace logger
