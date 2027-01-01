// SPDX-License-Identifier: GPL-3.0-only
#include "logger/network/gtty_client.h"

#include <QTcpServer>
#include <QTcpSocket>
#include <QProcess>
#include <QtTest>

#include <utility>

namespace {

QByteArray response(const QByteArray &value)
{
    return "<methodResponse><params><param>" + value + "</param></params></methodResponse>";
}

QByteArray capabilities(const QByteArray &version, const QByteArray &available,
                        const QByteArray &external, const QByteArray &methods,
                        const QByteArray &reason, const QByteArray &instance = "<string>instance-1</string>")
{
    const auto member = [](const QByteArray &name, const QByteArray &value) {
        return "<member><name>" + name + "</name><value>" + value + "</value></member>";
    };
    return response("<value><struct>"
                    + member("protocol_version", version)
                    + member("instance_id", instance)
                    + member("available", available)
                    + member("external_mode", external)
                    + member("tx_methods", methods)
                    + member("reason", reason)
                    + "</struct></value>");
}

QByteArray txResponse(const QByteArray &code = "<string>ok</string>",
                      const QByteArray &instance = "<string>instance-1</string>",
                      const QByteArray &state = "<string>prepared</string>",
                      const QByteArray &session = "<i8>5</i8>",
                      const QByteArray &tx = "<i8>9</i8>",
                      const QByteArray &replay = "<boolean>0</boolean>")
{
    const auto member = [](const QByteArray &name, const QByteArray &value) {
        return "<member><name>" + name + "</name><value>" + value + "</value></member>";
    };
    return response("<value><struct>"
                    + member("protocol_version", "<int>1</int>")
                    + member("instance_id", instance)
                    + member("code", code)
                    + member("state", state)
                    + member("reason", "<string>none</string>")
                    + member("session_id", session)
                    + member("tx_id", tx)
                    + member("replay", replay)
                    + member("inhibited", "<boolean>0</boolean>")
                    + "</struct></value>");
}

class FakeRpcServer : public QObject {
public:
    FakeRpcServer()
    {
        connect(&server, &QTcpServer::newConnection, this, [this] {
            QTcpSocket *socket = server.nextPendingConnection();
            connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            connect(socket, &QTcpSocket::readyRead, this, [this, socket, data = QByteArray()]() mutable {
                data += socket->readAll();
                const int end = data.indexOf("\r\n\r\n");
                if (end < 0) return;
                int length = -1;
                for (const QByteArray &line : data.left(end).split('\n')) {
                    if (line.toLower().startsWith("content-length:"))
                        length = line.mid(line.indexOf(':') + 1).trimmed().toInt();
                }
                if (length < 0 || data.size() < end + 4 + length) return;
                request = data.mid(end + 4, length);
                ++requestCount;
                socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/xml\r\nConnection: close\r\nContent-Length: "
                              + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                socket->disconnectFromHost();
            });
        });
    }

    QTcpServer server;
    QByteArray body;
    QByteArray request;
    int requestCount = 0;
};

} // namespace

class GttyClientTest final : public QObject {
    Q_OBJECT
private slots:
    void nestedValuesAndArguments();
    void malformedResponses_data();
    void malformedResponses();
    void faultAndLegacyValues();
    void loggerCapabilities_data();
    void loggerCapabilities();
    void legacyCapabilitiesFault();
    void loggerTxNegotiation();
    void loggerTxResponses_data();
    void loggerTxResponses();
    void realLoggerTxServer();
    void realGttyServer();
    void realCapabilitiesServer();
};

void GttyClientTest::loggerTxNegotiation()
{
    FakeRpcServer server;
    QVERIFY(server.server.listen(QHostAddress::LocalHost));
    logger::GttyClient client;
    client.setEndpoint(QUrl(QStringLiteral("http://127.0.0.1:%1").arg(server.server.serverPort())));
    logger::GttyTxRequest request{logger::GttyTxOperation::Prepare, QStringLiteral("instance-1"),
                                  5, 6, 9, QStringLiteral("CQ")};
    const auto done = [](const logger::GttyTxResult &, const QString &) {};
    QVERIFY(!client.callLoggerTx(request, done));
    server.body = capabilities("<int>1</int>", "<boolean>0</boolean>", "<boolean>0</boolean>",
                               "<array><data></data></array>", "<string>unavailable</string>");
    bool completed = false;
    QVERIFY(client.queryLoggerTxCapabilities([&](const auto &, const auto &) { completed = true; }));
    QTRY_VERIFY(completed);
    QVERIFY(!client.callLoggerTx(request, done));
    server.body = capabilities("<int>1</int>", "<boolean>1</boolean>", "<boolean>1</boolean>",
                               "<array><data><value><string>AFSK</string></value></data></array>",
                               "<string></string>");
    completed = false;
    QVERIFY(client.queryLoggerTxCapabilities([&](const auto &, const auto &) { completed = true; }));
    QTRY_VERIFY(completed);
    auto invalid = request;
    invalid.instanceId = QStringLiteral("other");
    QVERIFY(!client.callLoggerTx(invalid, done));
    invalid = request;
    invalid.text = QStringLiteral("A\rB");
    QVERIFY(!client.callLoggerTx(invalid, done));
    invalid.text = QStringLiteral("lowercase");
    QVERIFY(!client.callLoggerTx(invalid, done));
    invalid = request;
    invalid.requestId = 0;
    QVERIFY(!client.callLoggerTx(invalid, done));
    invalid = request;
    invalid.operation = logger::GttyTxOperation::Status;
    QVERIFY(!client.callLoggerTx(invalid, done));
    QCOMPARE(server.requestCount, 2);
    client.setEndpoint(QUrl(QStringLiteral("http://127.0.0.1:%1").arg(server.server.serverPort())));
    QVERIFY(!client.callLoggerTx(request, done));
}

void GttyClientTest::loggerTxResponses_data()
{
    QTest::addColumn<QByteArray>("body");
    QTest::addColumn<bool>("valid");
    QTest::newRow("prepared") << txResponse() << true;
    QTest::newRow("no-session") << txResponse("<string>no_session</string>", "<string>instance-1</string>",
                                               "<string>idle</string>", "<nil/>", "<nil/>") << true;
    QTest::newRow("mismatched-instance") << txResponse("<string>instance_mismatch</string>",
                                                       "<string>instance-2</string>") << true;
    QTest::newRow("unannounced-instance-change") << txResponse("<string>ok</string>",
                                                               "<string>instance-2</string>") << false;
    QTest::newRow("incorrect-success-id") << txResponse("<string>ok</string>", "<string>instance-1</string>",
                                                         "<string>prepared</string>", "<i8>6</i8>") << false;
    QTest::newRow("zero-id") << txResponse("<string>ok</string>", "<string>instance-1</string>",
                                           "<string>prepared</string>", "<i8>5</i8>", "<int>0</int>") << false;
    QTest::newRow("unknown-state") << txResponse("<string>ok</string>", "<string>instance-1</string>",
                                                 "<string>unknown</string>") << false;
    QTest::newRow("success-with-wrong-state") << txResponse("<string>ok</string>", "<string>instance-1</string>",
                                                            "<string>sending</string>") << false;
    QTest::newRow("wrong-boolean-type") << txResponse("<string>ok</string>", "<string>instance-1</string>",
                                                      "<string>prepared</string>", "<i8>5</i8>", "<i8>9</i8>",
                                                      "<int>0</int>") << false;
}

void GttyClientTest::loggerTxResponses()
{
    QFETCH(QByteArray, body);
    QFETCH(bool, valid);
    FakeRpcServer server;
    QVERIFY(server.server.listen(QHostAddress::LocalHost));
    server.body = capabilities("<int>1</int>", "<boolean>1</boolean>", "<boolean>1</boolean>",
                               "<array><data><value><string>AFSK</string></value></data></array>",
                               "<string></string>");
    logger::GttyClient client;
    client.setEndpoint(QUrl(QStringLiteral("http://127.0.0.1:%1").arg(server.server.serverPort())));
    bool completed = false;
    QString error;
    QVERIFY(client.queryLoggerTxCapabilities([&](const auto &, const QString &e) {
        error = e;
        completed = true;
    }));
    QTRY_VERIFY(completed);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    server.body = body;
    completed = false;
    logger::GttyTxResult result;
    const logger::GttyTxRequest request{logger::GttyTxOperation::Prepare, QStringLiteral("instance-1"),
                                        5, 6, 9, QStringLiteral("A\r\nB")};
    QVERIFY(client.callLoggerTx(request, [&](const auto &value, const QString &e) {
        result = value;
        error = e;
        completed = true;
    }));
    QTRY_VERIFY(completed);
    QCOMPARE(error.isEmpty(), valid);
    if (valid && result.code == logger::GttyTxCode::Ok) {
        QCOMPARE(result.sessionId, std::optional<qint64>(5));
        QCOMPARE(result.txId, std::optional<qint64>(9));
        QCOMPARE(result.state, logger::GttyTxState::Prepared);
    }
    QVERIFY(server.request.contains("gtty.logger_tx.prepare"));
    QVERIFY(server.request.contains("&#13;") || server.request.contains("&#xd;")
            || server.request.contains("&#xD;"));
}

void GttyClientTest::nestedValuesAndArguments()
{
    FakeRpcServer server;
    QVERIFY(server.server.listen(QHostAddress::LocalHost));
    server.body = response(
        "<value><struct><member><name>state</name><value><string>prepared</string></value></member>"
        "<member><name>items</name><value><array><data>"
        "<value><i8>1234567890123</i8></value><value><boolean>1</boolean></value>"
        "<value><nil/></value></data></array></value></member></struct></value>");
    logger::GttyClient client;
    client.setEndpoint(QUrl(QStringLiteral("http://127.0.0.1:%1").arg(server.server.serverPort())));
    bool completed = false;
    QVariant result;
    QString error;
    const QVariantMap argument{{QStringLiteral("text"), QStringLiteral("<CQ>")},
                               {QStringLiteral("sequence"), qlonglong(1234567890123LL)},
                               {QStringLiteral("flags"), QVariantList{true, false}}};
    QVERIFY(client.call(QStringLiteral("test"), {argument}, [&](const QVariant &v, const QString &e) {
        result = v;
        error = e;
        completed = true;
    }));
    QTRY_VERIFY(completed);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    const auto map = result.toMap();
    QCOMPARE(map.value(QStringLiteral("state")).toString(), QStringLiteral("prepared"));
    const auto items = map.value(QStringLiteral("items")).toList();
    QCOMPARE(items.size(), 3);
    QCOMPARE(items.at(0).toLongLong(), qlonglong(1234567890123LL));
    QCOMPARE(items.at(1).toBool(), true);
    QVERIFY(!items.at(2).isValid());
    QVERIFY(server.request.contains("<struct>"));
    QVERIFY(server.request.contains("<string>&lt;CQ&gt;</string>"));
    QVERIFY(server.request.contains("<i8>1234567890123</i8>"));
    QVERIFY(server.request.contains("<boolean>1</boolean>"));
    QVERIFY(!client.call(QStringLiteral("test"), {QUrl(QStringLiteral("http://example.test"))},
                         [](const QVariant &, const QString &) {}));
    QVERIFY(!client.call(QStringLiteral("test"), {}, {}));
    QVERIFY(!client.busy());
}

void GttyClientTest::loggerCapabilities_data()
{
    QTest::addColumn<QByteArray>("body");
    QTest::addColumn<bool>("valid");
    const QByteArray emptyMethods("<array><data></data></array>");
    const QByteArray afsk("<array><data><value><string>AFSK</string></value></data></array>");
    const QByteArray duplicate("<array><data><value><string>AFSK</string></value>"
                               "<value><string>AFSK</string></value></data></array>");
    const QByteArray reason("<string>Not implemented</string>");
    QByteArray sixteen("<array><data>");
    for (int i = 0; i < 16; ++i)
        sixteen += "<value><string>method" + QByteArray::number(i) + "</string></value>";
    const QByteArray seventeen = sixteen + "<value><string>extra</string></value></data></array>";
    sixteen += "</data></array>";
    QTest::newRow("unavailable") << capabilities("<int>1</int>", "<boolean>0</boolean>", "<boolean>0</boolean>", emptyMethods, reason) << true;
    QTest::newRow("available") << capabilities("<int>1</int>", "<boolean>1</boolean>", "<boolean>1</boolean>", afsk, "<string></string>") << true;
    QTest::newRow("version") << capabilities("<int>2</int>", "<boolean>0</boolean>", "<boolean>0</boolean>", emptyMethods, reason) << false;
    QTest::newRow("wrong-type") << capabilities("<int>1</int>", "<string>0</string>", "<boolean>0</boolean>", emptyMethods, reason) << false;
    QTest::newRow("contradiction") << capabilities("<int>1</int>", "<boolean>0</boolean>", "<boolean>1</boolean>", emptyMethods, reason) << false;
    QTest::newRow("active-without-methods") << capabilities("<int>1</int>", "<boolean>1</boolean>", "<boolean>1</boolean>", emptyMethods, reason) << false;
    QTest::newRow("no-reason") << capabilities("<int>1</int>", "<boolean>0</boolean>", "<boolean>0</boolean>", emptyMethods, "<string></string>") << false;
    QTest::newRow("duplicate-method") << capabilities("<int>1</int>", "<boolean>1</boolean>", "<boolean>1</boolean>", duplicate, reason) << false;
    QTest::newRow("invalid-instance") << capabilities("<int>1</int>", "<boolean>0</boolean>", "<boolean>0</boolean>", emptyMethods, reason, "<string></string>") << false;
    QTest::newRow("instance-limit") << capabilities("<int>1</int>", "<boolean>0</boolean>", "<boolean>0</boolean>", emptyMethods, reason, "<string>" + QByteArray(128, 'a') + "</string>") << true;
    QTest::newRow("instance-too-long") << capabilities("<int>1</int>", "<boolean>0</boolean>", "<boolean>0</boolean>", emptyMethods, reason, "<string>" + QByteArray(129, 'a') + "</string>") << false;
    QTest::newRow("method-limit") << capabilities("<int>1</int>", "<boolean>1</boolean>", "<boolean>0</boolean>", sixteen, reason) << true;
    QTest::newRow("too-many-methods") << capabilities("<int>1</int>", "<boolean>1</boolean>", "<boolean>0</boolean>", seventeen, reason) << false;
}

void GttyClientTest::loggerCapabilities()
{
    QFETCH(QByteArray, body);
    QFETCH(bool, valid);
    FakeRpcServer server;
    QVERIFY(server.server.listen(QHostAddress::LocalHost));
    server.body = body;
    logger::GttyClient client;
    client.setEndpoint(QUrl(QStringLiteral("http://127.0.0.1:%1").arg(server.server.serverPort())));
    bool completed = false;
    logger::GttyLoggerTxCapabilities result;
    QString error;
    QVERIFY(client.queryLoggerTxCapabilities([&](const auto &caps, const QString &e) {
        result = caps;
        error = e;
        completed = true;
    }));
    QTRY_VERIFY(completed);
    QCOMPARE(error.isEmpty(), valid);
    if (valid) {
        QVERIFY(!result.instanceId.isEmpty());
        if (result.available && result.externalMode) {
            QCOMPARE(result.txMethods, QStringList{QStringLiteral("AFSK")});
        } else if (!result.available) {
            QVERIFY(!result.externalMode);
            QVERIFY(!result.reason.isEmpty());
        }
    } else {
        QVERIFY(!result.available);
        QVERIFY(!result.externalMode);
    }
    QVERIFY(server.request.contains("gtty.logger_tx.capabilities"));
}

void GttyClientTest::legacyCapabilitiesFault()
{
    FakeRpcServer server;
    QVERIFY(server.server.listen(QHostAddress::LocalHost));
    server.body = "<methodResponse><fault><value><struct>"
                  "<member><name>faultCode</name><value><int>1</int></value></member>"
                  "<member><name>faultString</name><value><string>unknown method</string></value></member>"
                  "</struct></value></fault></methodResponse>";
    logger::GttyClient client;
    client.setEndpoint(QUrl(QStringLiteral("http://127.0.0.1:%1").arg(server.server.serverPort())));
    bool completed = false;
    logger::GttyLoggerTxCapabilities result;
    QString error;
    QVERIFY(client.queryLoggerTxCapabilities([&](const auto &caps, const QString &e) {
        result = caps;
        error = e;
        completed = true;
    }));
    QTRY_VERIFY(completed);
    QVERIFY(!result.available);
    QVERIFY(error.contains(QStringLiteral("unknown method")));
    QCOMPARE(server.requestCount, 1);
    QVERIFY(server.request.contains("gtty.logger_tx.capabilities"));
}

void GttyClientTest::malformedResponses_data()
{
    QTest::addColumn<QByteArray>("body");
    QTest::newRow("invalid-bool") << response("<value><boolean>maybe</boolean></value>");
    QTest::newRow("overflow") << response("<value><int>2147483648</int></value>");
    QTest::newRow("duplicate-name") << response(
        "<value><struct><member><name>x</name><value><int>1</int></value></member>"
        "<member><name>x</name><value><int>2</int></value></member></struct></value>");
    QTest::newRow("extra-param") << QByteArray(
        "<methodResponse><params><param><value>a</value></param>"
        "<param><value>b</value></param></params></methodResponse>");
    QTest::newRow("mixed-content") << response("<value>ok<string>bad</string></value>");
    QTest::newRow("unexpected-text") << QByteArray(
        "<methodResponse><params>bad<param><value>ok</value></param></params></methodResponse>");
    QTest::newRow("truncated") << QByteArray("<methodResponse><params><param><value>ok");
    QTest::newRow("doctype") << QByteArray("<!DOCTYPE methodResponse [<!ENTITY x 'TX'>]>")
                                 + response("<value>&x;</value>");
    QByteArray deep = "<value>text</value>";
    for (int i = 0; i < 18; ++i) deep = "<value><array><data>" + deep + "</data></array></value>";
    QTest::newRow("too-deep") << response(deep);
}

void GttyClientTest::malformedResponses()
{
    QFETCH(QByteArray, body);
    FakeRpcServer server;
    QVERIFY(server.server.listen(QHostAddress::LocalHost));
    server.body = body;
    logger::GttyClient client;
    client.setEndpoint(QUrl(QStringLiteral("http://127.0.0.1:%1").arg(server.server.serverPort())));
    bool completed = false;
    QString error;
    QVERIFY(client.call(QStringLiteral("test"), {}, [&](const QVariant &, const QString &e) {
        error = e;
        completed = true;
    }));
    QTRY_VERIFY(completed);
    QVERIFY(error.contains(QStringLiteral("Invalid XML-RPC")));
}

void GttyClientTest::faultAndLegacyValues()
{
    FakeRpcServer server;
    QVERIFY(server.server.listen(QHostAddress::LocalHost));
    logger::GttyClient client;
    client.setEndpoint(QUrl(QStringLiteral("http://127.0.0.1:%1").arg(server.server.serverPort())));
    server.body = "<methodResponse><fault><value><struct>"
                  "<member><name>faultCode</name><value><int>1</int></value></member>"
                  "<member><name>faultString</name><value><string>busy</string></value></member>"
                  "</struct></value></fault></methodResponse>";
    bool completed = false;
    QString error;
    QVariant value;
    auto callback = [&](const QVariant &v, const QString &e) {
        value = v;
        error = e;
        completed = true;
    };
    QVERIFY(client.call(QStringLiteral("test"), {}, callback));
    QTRY_VERIFY(completed);
    QVERIFY(error.contains(QStringLiteral("busy")));
    completed = false;
    server.body = response("<value>RTTY</value>");
    QVERIFY(client.call(QStringLiteral("test"), {}, callback));
    QTRY_VERIFY(completed);
    QVERIFY(error.isEmpty());
    QCOMPARE(value.toString(), QStringLiteral("RTTY"));
}

void GttyClientTest::realGttyServer()
{
    const QString executable = qEnvironmentVariable("GTTY_XMLRPC_TEST_SERVER");
    if (executable.isEmpty()) QSKIP("Set GTTY_XMLRPC_TEST_SERVER to the GTTY test_xmlrpc executable.");
    QTcpServer reserve;
    QVERIFY(reserve.listen(QHostAddress::LocalHost));
    const quint16 port = reserve.serverPort();
    reserve.close();
    QProcess server;
    server.start(executable, {QStringLiteral("--interop-server"), QString::number(port)});
    QVERIFY2(server.waitForStarted(), qPrintable(server.errorString()));
    QVERIFY2(server.waitForReadyRead(5000), qPrintable(server.errorString()));
    QVERIFY(server.readAllStandardOutput().contains("ready"));

    logger::GttyClient client;
    client.setEndpoint(QUrl(QStringLiteral("http://127.0.0.1:%1").arg(port)));
    const QVariantMap payload{{QStringLiteral("text"), QStringLiteral("CQ <TEST> & RTTY")},
                              {QStringLiteral("lines"), QStringLiteral("A\r\nB")},
                              {QStringLiteral("sequence"), qlonglong(2147483648LL)},
                              {QStringLiteral("values"), QVariantList{true, QStringLiteral("RX")}}};
    bool completed = false;
    QVariant result;
    QString error;
    QVERIFY(client.call(QStringLiteral("test.echo"), {payload}, [&](const QVariant &v, const QString &e) {
        result = v;
        error = e;
        completed = true;
    }));
    QTRY_VERIFY(completed);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(result.toMap(), payload);
    server.write("stop\n");
    QVERIFY(server.waitForFinished(5000));
    QCOMPARE(server.exitCode(), 0);
}

void GttyClientTest::realCapabilitiesServer()
{
    const QString executable = qEnvironmentVariable("GTTY_FLDIGI_TEST_SERVER");
    if (executable.isEmpty()) QSKIP("Set GTTY_FLDIGI_TEST_SERVER to the GTTY test_fldigi_rpc executable.");
    QTcpServer reserve;
    QVERIFY(reserve.listen(QHostAddress::LocalHost));
    const quint16 port = reserve.serverPort();
    reserve.close();
    QProcess server;
    server.start(executable, {QStringLiteral("--interop-server"), QString::number(port)});
    QVERIFY2(server.waitForStarted(), qPrintable(server.errorString()));
    QVERIFY2(server.waitForReadyRead(5000), qPrintable(server.errorString()));
    QVERIFY(server.readAllStandardOutput().contains("ready"));

    logger::GttyClient client;
    client.setEndpoint(QUrl(QStringLiteral("http://127.0.0.1:%1").arg(port)));
    QString instance;
    for (int i = 0; i < 2; ++i) {
        bool completed = false;
        logger::GttyLoggerTxCapabilities result;
        QString error;
        QVERIFY(client.queryLoggerTxCapabilities([&](const auto &caps, const QString &e) {
            result = caps;
            error = e;
            completed = true;
        }));
        QTRY_VERIFY(completed);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(!result.available);
        QVERIFY(!result.externalMode);
        QVERIFY(result.txMethods.isEmpty());
        QVERIFY(!result.reason.isEmpty());
        QVERIFY(!result.instanceId.isEmpty());
        if (i == 0) instance = result.instanceId;
        else QCOMPARE(result.instanceId, instance);
    }
    server.write("stop\n");
    QVERIFY(server.waitForFinished(5000));
    QCOMPARE(server.exitCode(), 0);
}

void GttyClientTest::realLoggerTxServer()
{
    const QString executable = qEnvironmentVariable("GTTY_FLDIGI_TEST_SERVER");
    if (executable.isEmpty()) QSKIP("Set GTTY_FLDIGI_TEST_SERVER to the GTTY test_fldigi_rpc executable.");
    QTcpServer reserve;
    QVERIFY(reserve.listen(QHostAddress::LocalHost));
    const quint16 port = reserve.serverPort();
    reserve.close();
    QProcess server;
    server.start(executable, {QStringLiteral("--logger-tx-interop-server"), QString::number(port)});
    QVERIFY2(server.waitForStarted(), qPrintable(server.errorString()));
    QVERIFY2(server.waitForReadyRead(5000), qPrintable(server.errorString()));
    QVERIFY(server.readAllStandardOutput().contains("ready"));
    logger::GttyClient client;
    client.setEndpoint(QUrl(QStringLiteral("http://127.0.0.1:%1").arg(port)));
    bool completed = false;
    QString error;
    logger::GttyLoggerTxCapabilities caps;
    QVERIFY(client.queryLoggerTxCapabilities([&](const auto &value, const QString &e) {
        caps = value;
        error = e;
        completed = true;
    }));
    QTRY_VERIFY(completed);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(caps.available && caps.externalMode);
    const auto request = [&](logger::GttyTxOperation op, qint64 id, qint64 tx, QString text = {}) {
        return logger::GttyTxRequest{op, caps.instanceId, 5, id, tx, std::move(text)};
    };
    const QVector<logger::GttyTxRequest> commands{
        request(logger::GttyTxOperation::Acquire, 0, 0),
        request(logger::GttyTxOperation::Prepare, 1, 9, QStringLiteral("A\r\nB")),
        request(logger::GttyTxOperation::Start, 2, 9),
        request(logger::GttyTxOperation::Status, 0, 0),
        request(logger::GttyTxOperation::Abort, 3, 9),
        request(logger::GttyTxOperation::Start, 2, 9),
        request(logger::GttyTxOperation::Status, 0, 0),
        request(logger::GttyTxOperation::Release, 4, 0)
    };
    const QVector<logger::GttyTxState> states{
        logger::GttyTxState::Idle, logger::GttyTxState::Prepared, logger::GttyTxState::Sending,
        logger::GttyTxState::Sending, logger::GttyTxState::Stopping, logger::GttyTxState::Sending,
        logger::GttyTxState::Stopping, logger::GttyTxState::Stopping
    };
    for (qsizetype i = 0; i < commands.size(); ++i) {
        completed = false;
        logger::GttyTxResult result;
        QVERIFY(client.callLoggerTx(commands.at(i), [&](const auto &value, const QString &e) {
            result = value;
            error = e;
            completed = true;
        }));
        QTRY_VERIFY(completed);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(result.state, states.at(i));
        QCOMPARE(result.code, i == 7 ? logger::GttyTxCode::Busy : logger::GttyTxCode::Ok);
        QCOMPARE(result.replay, i == 5);
    }
    server.write("stop\n");
    QVERIFY(server.waitForFinished(5000));
    QCOMPARE(server.exitCode(), 0);
}

QTEST_GUILESS_MAIN(GttyClientTest)
#include "test_gtty_client.moc"
