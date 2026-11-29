#include "logger/network/online_score_publisher.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSignalSpy>
#include <QtTest>

#include <cstring>

class FakeReply final : public QNetworkReply {
public:
    FakeReply(const QNetworkRequest &request, QObject *parent) : QNetworkReply(parent)
    {
        setRequest(request);
        setUrl(request.url());
        open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    }
    void complete(int httpStatus, const QByteArray &body,
                  NetworkError error = NoError)
    {
        m_body = body;
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, httpStatus);
        if (error != NoError) {
            setError(error, QStringLiteral("network failure"));
        }
        setFinished(true);
        emit finished();
    }
    void abort() override
    {
        complete(0, {}, OperationCanceledError);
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

class FakeManager final : public QNetworkAccessManager {
public:
    QNetworkRequest lastRequest;
    QByteArray lastBody;
    Operation lastOperation = UnknownOperation;
    FakeReply *reply = nullptr;
protected:
    QNetworkReply *createRequest(Operation operation, const QNetworkRequest &request,
                                 QIODevice *outgoingData) override
    {
        lastOperation = operation;
        lastRequest = request;
        lastBody = outgoingData == nullptr ? QByteArray() : outgoingData->readAll();
        reply = new FakeReply(request, this);
        return reply;
    }
};

class OnlineScorePublisherTest final : public QObject {
    Q_OBJECT
private slots:
    void sendsAndChecksResponses();
    void rejectsInvalidInputAndCancels();
};

void OnlineScorePublisherTest::sendsAndChecksResponses()
{
    FakeManager manager;
    logger::OnlineScorePublisher publisher(nullptr, &manager);
    QSignalSpy finished(&publisher, &logger::OnlineScorePublisher::finished);
    QString error;
    QVERIFY(publisher.send("<dynamicresults/>", QStringLiteral("SP6ABC"),
                           QStringLiteral("secret"), &error));
    QCOMPARE(manager.lastOperation, QNetworkAccessManager::PostOperation);
    QCOMPARE(manager.lastRequest.url(), QUrl(QStringLiteral("https://contestonlinescore.com/post/")));
    QCOMPARE(manager.lastRequest.rawHeader("Authorization"),
             QByteArray("Basic ") + QByteArray("SP6ABC:secret").toBase64());
    QCOMPARE(manager.lastRequest.attribute(QNetworkRequest::RedirectPolicyAttribute).toInt(),
             static_cast<int>(QNetworkRequest::ManualRedirectPolicy));
    QCOMPARE(manager.lastBody, QByteArray("<dynamicresults/>"));
    QVERIFY(publisher.isSending());
    manager.reply->complete(200, R"({"status":200,"status_message":"OK-Full"})");
    QCOMPARE(finished.size(), 1);
    QVERIFY(finished.takeFirst().at(0).toBool());
    QVERIFY(!publisher.isSending());
    for (const auto &response : {QByteArray(R"({"status":404})"), QByteArray("not json"),
                                 QByteArray(R"({"status":"200"})"), QByteArray(65537, 'x')}) {
        QVERIFY(publisher.send("<score/>", QStringLiteral("SP6ABC"), QStringLiteral("secret")));
        manager.reply->complete(200, response);
        QCOMPARE(finished.size(), 1);
        QVERIFY(!finished.takeFirst().at(0).toBool());
    }
    QVERIFY(publisher.send("<score/>", QStringLiteral("SP6ABC"), QStringLiteral("secret")));
    manager.reply->complete(401, R"({"status":200})", QNetworkReply::AuthenticationRequiredError);
    QCOMPARE(finished.size(), 1);
    QVERIFY(!finished.takeFirst().at(0).toBool());
    QVERIFY(publisher.send("<score/>", QStringLiteral("SP6ABC"), QStringLiteral("secret")));
    manager.reply->complete(302, R"({"status":200})");
    QCOMPARE(finished.size(), 1);
    QVERIFY(!finished.takeFirst().at(0).toBool());
}

void OnlineScorePublisherTest::rejectsInvalidInputAndCancels()
{
    FakeManager manager;
    logger::OnlineScorePublisher publisher(nullptr, &manager);
    QSignalSpy finished(&publisher, &logger::OnlineScorePublisher::finished);
    QVERIFY(!publisher.send({}, QStringLiteral("SP6ABC"), QStringLiteral("secret")));
    QVERIFY(!publisher.send("<score/>", QStringLiteral("bad:name"), QStringLiteral("secret")));
    QVERIFY(!publisher.send("<score/>", QStringLiteral("SP6ABC"), {}));
    QVERIFY(publisher.send("<score/>", QStringLiteral("SP6ABC"), QStringLiteral("secret")));
    QVERIFY(!publisher.send("<score/>", QStringLiteral("SP6ABC"), QStringLiteral("secret")));
    publisher.cancel();
    QVERIFY(!publisher.isSending());
    QCOMPARE(finished.size(), 0);
}

QTEST_MAIN(OnlineScorePublisherTest)
#include "test_online_score_publisher.moc"