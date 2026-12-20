#include "updraft/base/Url.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver_qt/QtTransport.h"
#include "updraft/tls_openssl/OpenSsl.h"

#include <QSslSocket>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QUrl>
#include <QUrlQuery>
#include "Test.h"
#include <QtCore>

#include <mutex>
#include <thread>

using updraft::http::HttpServer;
using updraft::http::Query;
using updraft::http::Request;
using updraft::http::ResponderPtr;

namespace {

// One raw request over a plain socket; the whole answer (the server closes the connection after it).
QByteArray exchange(std::uint16_t port, const QByteArray &raw)
{
    QTcpSocket s;
    s.connectToHost(QStringLiteral("127.0.0.1"), port);
    if (!s.waitForConnected(5000)) return {};
    s.write(raw);
    QByteArray answer;
    QElapsedTimer t;
    t.start();
    while (s.state() == QAbstractSocket::ConnectedState && t.elapsed() < 10000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        if (s.waitForReadyRead(20)) answer += s.readAll();
    }
    return answer + s.readAll();
}

// The same over TLS, trusting any certificate (the tests' own is self-signed).
QByteArray exchangeTls(std::uint16_t port, const QByteArray &raw, QString *error = nullptr)
{
    QSslSocket s;
    s.setPeerVerifyMode(QSslSocket::VerifyNone);
    s.connectToHostEncrypted(QStringLiteral("127.0.0.1"), port);
    QElapsedTimer wait;   // pump events rather than block: Qt's server may run on this same thread
    wait.start();
    while (!s.isEncrypted() && s.state() != QAbstractSocket::UnconnectedState && wait.elapsed() < 10000)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    if (!s.isEncrypted()) {
        if (error) *error = s.errorString();
        return {};
    }
    s.write(raw);
    QByteArray answer;
    QElapsedTimer t;
    t.start();
    while (s.state() == QAbstractSocket::ConnectedState && t.elapsed() < 10000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        if (s.waitForReadyRead(20)) answer += s.readAll();
    }
    return answer + s.readAll();
}

int statusOf(const QByteArray &answer) { return answer.mid(9, 3).toInt(); }
QByteArray bodyOf(const QByteArray &answer) { return answer.mid(answer.indexOf("\r\n\r\n") + 4); }

} // namespace

class TstHttpServer : public QObject {
    // Every server test runs on the std transport and on the Qt one, which serves HTTPS until both are std.
    static void transports()
    {
        ::updraft::test::Rows::column("qt");
        ::updraft::test::Rows::newRow("std") << static_cast<bool>(false);
        ::updraft::test::Rows::newRow("qt") << static_cast<bool>(true);
    }
    static HttpServer::Options options()
    {
        UPDRAFT_FETCH(bool, qt);
        HttpServer::Options o;
        if (qt) o.transport = updraft::http::QtTransport::factory();
        return o;
    }

public:
    void initTestCase_data() { transports(); }

    // The fleet server reads ?product=, ?channel= and ?history= as Qt's QUrlQuery (FullyDecoded) did: '+' is not a space.
    void queryDecodesLikeQt()
    {
        for (const char *raw : {"product=a+b", "product=a%2Bb", "product=caf%C3%A9&channel=beta", "channel=x&product=", "product",
                                "product=1&product=2", "a=%zz&product=%41%42", "product=%2", "&&product=x&&", "pro%64uct=y"}) {
            const QUrlQuery qt(QString::fromUtf8(raw));
            const Query q = Query::parse(raw);
            for (const char *name : {"product", "channel", "a"})
                UPDRAFT_COMPARE(QString::fromStdString(q.value(name)), qt.queryItemValue(QString::fromLatin1(name), QUrl::FullyDecoded));
        }
    }

    void pathDecodesLikeQt()
    {
        for (const char *raw : {"/admin/fleet", "/a%20b", "/%2Fx", "/caf%C3%A9"})
            UPDRAFT_COMPARE(QString::fromStdString(updraft::base::Url::percentDecode(raw)), QUrl::fromPercentEncoding(raw));
        // A broken escape stays as written (Qt turned "%zz" into a NUL byte); no route has either, so both answer 404.
        for (const char *raw : {"/%zz", "/x%", "/x%4", "/%g1"})
            UPDRAFT_COMPARE(updraft::base::Url::percentDecode(raw), std::string(raw));
    }

    void answersAndRefuses()
    {
        HttpServer::Options o = options();
        o.maxRequest = 1024;
        std::mutex lock;
        Request seen;
        HttpServer server(o, [&](const ResponderPtr &s, const Request &r) {
            {
                std::lock_guard g(lock);
                seen = r;
            }
            updraft::base::Json body;
            s->sendJson(HttpServer::bearerMatches(r, "tok") ? 200 : 401, body.set("path", r.path));
        });
        std::string err;
        REQUIRE_MESSAGE(server.start(&err), err.c_str());
        const QByteArray ok = exchange(server.port(), "POST /v1/x%20y?q=1 HTTP/1.1\r\nHost: h\r\nAuthorization: Bearer tok\r\nContent-Length: 4\r\n\r\nbody");
        UPDRAFT_COMPARE(statusOf(ok), 200);
        UPDRAFT_COMPARE(bodyOf(ok), QByteArray(R"({"path":"/v1/x y"})"));
        const Request got = [&] { std::lock_guard g(lock); return seen; }();
        UPDRAFT_COMPARE(got.method, std::string("POST"));
        UPDRAFT_COMPARE(got.body, std::string("body"));
        UPDRAFT_COMPARE(got.query.value("q"), std::string("1"));
        UPDRAFT_COMPARE(got.header("host"), std::string("h"));
        UPDRAFT_COMPARE(statusOf(exchange(server.port(), "GET / HTTP/1.1\r\nAuthorization: Bearer nope\r\n\r\n")), 401);
        UPDRAFT_COMPARE(statusOf(exchange(server.port(), "garbage\r\n\r\n")), 400);
        UPDRAFT_COMPARE(statusOf(exchange(server.port(), "POST / HTTP/1.1\r\nContent-Length: 4096\r\n\r\n")), 413);
        UPDRAFT_COMPARE(statusOf(exchange(server.port(), "POST / HTTP/1.1\r\nContent-Length: x\r\n\r\n")), 400);
        UPDRAFT_COMPARE(statusOf(exchange(server.port(), "POST / HTTP/1.1\r\nContent-Length: 1\r\nContent-Length: 1\r\n\r\na")), 400);
        UPDRAFT_COMPARE(statusOf(exchange(server.port(), "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n1\r\na\r\n0\r\n\r\n")), 400);
        UPDRAFT_COMPARE(statusOf(exchange(server.port(), "GET / HTTP/1.1\r\nno colon here\r\n\r\n")), 400);
        UPDRAFT_COMPARE(statusOf(exchange(server.port(), "POST / HTTP/1.1\r\n\r\n" + QByteArray(2000, 'a'))), 413);
        // read by Beast: stricter than the hand-written parser was, and nothing a real client sends
        UPDRAFT_COMPARE(statusOf(exchange(server.port(), "GET /\r\n\r\n")), 400);                       // no HTTP version
        UPDRAFT_COMPARE(statusOf(exchange(server.port(), "GET / HTTP/1.1\nHost: h\n\n")), 400);           // bare LF (used to wait for more)
        UPDRAFT_COMPARE(statusOf(exchange(server.port(), "POST / HTTP/1.1\r\nContent-Length: 2\r\nContent-Length: 1\r\n\r\nab")), 400);
        UPDRAFT_COMPARE(statusOf(exchange(server.port(), "POST / HTTP/1.1\r\nContent-Length: 99999999999999999999\r\n\r\n")), 400);
        UPDRAFT_COMPARE(statusOf(exchange(server.port(), "G\x01T / HTTP/1.1\r\n\r\n")), 400);
    }

    // A handler may keep the responder and answer later; once the client has gone, answering does nothing.
    void answersLaterOrNotAtAll()
    {
        std::mutex lock;   // the std transport calls the handler on its own thread
        ResponderPtr held;
        const auto kept = [&] { std::lock_guard g(lock); return held; };
        HttpServer server(options(), [&](const ResponderPtr &s, const Request &) { std::lock_guard g(lock); held = s; });
        std::string err;
        REQUIRE(server.start(&err));
        QTcpSocket c;
        c.connectToHost(QStringLiteral("127.0.0.1"), server.port());
        REQUIRE(c.waitForConnected(5000));
        c.write("GET / HTTP/1.1\r\n\r\n");
        UPDRAFT_TRY(kept(), 5000);
        REQUIRE(kept()->connected());
        c.abort();
        UPDRAFT_TRY(!kept()->connected(), 5000);
        kept()->send(200, "late");   // nothing to send it to: no crash, no effect
    }

    // The body arrives in pieces, and an answer from another thread still reaches the client.
    void answersFromAnotherThread()
    {
        HttpServer server(options(), [](const ResponderPtr &s, const Request &r) {
            std::thread([s, body = r.body] { s->send(200, body); }).detach();
        });
        std::string err;
        REQUIRE(server.start(&err));
        QTcpSocket c;
        c.connectToHost(QStringLiteral("127.0.0.1"), server.port());
        REQUIRE(c.waitForConnected(5000));
        c.write("POST / HTTP/1.1\r\nContent-Length: 10\r\n\r\nhello");
        c.flush();
        ::updraft::test::Wait::wait(50);
        c.write(" you!");
        QByteArray answer;
        UPDRAFT_TRY((answer += c.readAll()).endsWith("hello you!"), 5000);
        UPDRAFT_COMPARE(statusOf(answer), 200);
    }

    // A big answer is sent in full even when the socket takes it in parts.
    void sendsALargeAnswer()
    {
        const std::string big(4 * 1024 * 1024, 'x');
        HttpServer server(options(), [&](const ResponderPtr &s, const Request &) { s->send(200, big); });
        std::string err;
        REQUIRE(server.start(&err));
        const QByteArray answer = exchange(server.port(), "GET / HTTP/1.1\r\n\r\n");
        UPDRAFT_COMPARE(bodyOf(answer).size(), qsizetype(big.size()));
    }

    // HTTPS: OpenSSL in the std transport, QSslServer in Qt's, from the same PEM files.
    void servesHttps_data()
    {
        ::updraft::test::Rows::column("rsa");
        ::updraft::test::Rows::newRow("ec") << static_cast<bool>(false);
        ::updraft::test::Rows::newRow("rsa") << static_cast<bool>(true);
    }
    void servesHttps()
    {
        UPDRAFT_FETCH(bool, qt);
        UPDRAFT_FETCH(bool, rsa);
#ifdef Q_OS_MACOS
        if (qt && !rsa) UPDRAFT_SKIP("Qt's Secure Transport backend cannot serve an EC key (SecPKCS12Import fails); OpenSSL can");
#endif
        QTemporaryDir dir;
        const std::string cert = dir.filePath(QStringLiteral("cert.pem")).toStdString(), key = dir.filePath(QStringLiteral("key.pem")).toStdString();
        std::string err;
        using Key = updraft::tls::OpenSsl::KeyType;
        REQUIRE_MESSAGE(updraft::tls::OpenSsl::writeSelfSigned(cert, key, &err, rsa ? Key::Rsa : Key::Ec), err.c_str());
        HttpServer::Options o = options();
        o.tlsCert = cert;
        o.tlsKey = key;
        HttpServer server(o, [](const ResponderPtr &s, const Request &r) { s->send(200, "secure " + r.body); });
        REQUIRE_MESSAGE(server.start(&err), err.c_str());
        UPDRAFT_COMPARE(server.scheme(), std::string("https"));
        QString tlsError;
        const QByteArray answer = exchangeTls(server.port(), "POST / HTTP/1.1\r\nContent-Length: 2\r\n\r\nhi", &tlsError);
        REQUIRE_MESSAGE(!answer.isEmpty(), qPrintable(tlsError));
        UPDRAFT_COMPARE(statusOf(answer), 200);
        UPDRAFT_COMPARE(bodyOf(answer), QByteArray("secure hi"));
        UPDRAFT_COMPARE(statusOf(exchangeTls(server.port(), "POST / HTTP/1.1\r\nContent-Length: 99999999\r\n\r\n")), 413);
        // a client that does not speak TLS gets nothing and the server goes on
        REQUIRE(statusOf(exchange(server.port(), "GET / HTTP/1.1\r\n\r\n")) != 200);
        UPDRAFT_COMPARE(statusOf(exchangeTls(server.port(), "GET / HTTP/1.1\r\n\r\n")), 200);
    }

    // Clients that reset right after their request, mid-handshake-tickets or mid-answer, never take the server down.
    void survivesTlsClientsThatReset()
    {
        UPDRAFT_FETCH(bool, qt);
        QTemporaryDir dir;
        const std::string cert = dir.filePath(QStringLiteral("cert.pem")).toStdString(), key = dir.filePath(QStringLiteral("key.pem")).toStdString();
        std::string err;
        REQUIRE(updraft::tls::OpenSsl::writeSelfSigned(cert, key, &err, updraft::tls::OpenSsl::KeyType::Rsa));
        HttpServer::Options o = options();
        o.tlsCert = cert;
        o.tlsKey = key;
        HttpServer server(o, [](const ResponderPtr &s, const Request &) { s->send(200, std::string(64 * 1024, 'x')); });
        REQUIRE(server.start(&err));
        for (int i = 0; i < 30; ++i) {
            QSslSocket c;
            c.setPeerVerifyMode(QSslSocket::VerifyNone);
            c.connectToHostEncrypted(QStringLiteral("127.0.0.1"), server.port());
            QElapsedTimer t;
            t.start();
            while (!c.isEncrypted() && c.state() != QAbstractSocket::UnconnectedState && t.elapsed() < 5000)
                QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
            c.write("GET / HTTP/1.1\r\n\r\n");
            c.flush();
            if (i % 2) ::updraft::test::Wait::wait(i % 7);
            c.abort();
        }
        ::updraft::test::Wait::wait(qt ? 50 : 200);
        UPDRAFT_COMPARE(statusOf(exchangeTls(server.port(), "GET / HTTP/1.1\r\n\r\n")), 200);   // still serving
    }

    void refusesUnusableTlsFiles()
    {
        QTemporaryDir dir;
        const std::string cert = dir.filePath(QStringLiteral("cert.pem")).toStdString(), key = dir.filePath(QStringLiteral("key.pem")).toStdString();
        const std::string other = dir.filePath(QStringLiteral("other.pem")).toStdString(), otherKey = dir.filePath(QStringLiteral("otherkey.pem")).toStdString();
        std::string err;
        REQUIRE(updraft::tls::OpenSsl::writeSelfSigned(cert, key, &err));
        REQUIRE(updraft::tls::OpenSsl::writeSelfSigned(other, otherKey, &err));
        const auto fails = [&](const std::string &c, const std::string &k) {
            HttpServer::Options o = options();
            o.tlsCert = c;
            o.tlsKey = k;
            HttpServer server(o, [](const ResponderPtr &, const Request &) {});
            std::string why;
            return !server.start(&why) && !why.empty();
        };
        REQUIRE(fails(cert, dir.filePath(QStringLiteral("missing.pem")).toStdString()));
        REQUIRE(fails(key, key));   // a key is not a certificate
        REQUIRE(fails(cert, cert));   // a certificate is not a key
        UPDRAFT_FETCH(bool, qt);
        if (!qt) REQUIRE(fails(cert, otherKey));   // OpenSSL also checks that they belong together
    }

    void refusesABadBindAddress()
    {
        HttpServer::Options o = options();
        o.bindAddress = "not an address";
        HttpServer server(o, [](const ResponderPtr &, const Request &) {});
        std::string err;
        REQUIRE(!server.start(&err));
        REQUIRE(!err.empty());
    }
};

UPDRAFT_CASE(TstHttpServer, queryDecodesLikeQt)
UPDRAFT_CASE(TstHttpServer, pathDecodesLikeQt)
UPDRAFT_CASE(TstHttpServer, answersAndRefuses)
UPDRAFT_CASE(TstHttpServer, answersLaterOrNotAtAll)
UPDRAFT_CASE(TstHttpServer, answersFromAnotherThread)
UPDRAFT_CASE(TstHttpServer, sendsALargeAnswer)
UPDRAFT_DATA_CASE(TstHttpServer, servesHttps)
UPDRAFT_CASE(TstHttpServer, survivesTlsClientsThatReset)
UPDRAFT_CASE(TstHttpServer, refusesUnusableTlsFiles)
UPDRAFT_CASE(TstHttpServer, refusesABadBindAddress)
