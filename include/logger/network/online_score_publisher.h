#pragma once

#include <QObject>
#include <QPointer>

class QNetworkAccessManager;
class QNetworkReply;

namespace logger {

class OnlineScorePublisher final : public QObject {
    Q_OBJECT
public:
    explicit OnlineScorePublisher(QObject *parent = nullptr,
                                  QNetworkAccessManager *manager = nullptr);
    bool send(const QByteArray &xml, const QString &username, const QString &password,
              QString *error = nullptr);
    bool isSending() const;
    void cancel();

signals:
    void finished(bool success, const QString &message);

private:
    QNetworkAccessManager *m_manager;
    QPointer<QNetworkReply> m_reply;
};

} // namespace logger