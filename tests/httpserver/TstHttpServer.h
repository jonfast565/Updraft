// +--------------------------------------------------------------------------------------------------+
// | File:        TstHttpServer.h                                                                     |
// | Description: Test cases for the HTTP server, plain and over TLS, run on each transport the suite |
// |              names.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/ElapsedTimer.h"
#include "support/Rows.h"
#include "support/TcpSocket.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TextOps.h"
#include "support/TlsSocket.h"
#include "support/Wait.h"
#include "Transports.h"
#include "updraft/base/Fs.h"
#include "updraft/httpserver/ByteRange.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Query.h"
#include "updraft/httpserver/Request.h"
#include "updraft/tls_openssl/OpenSsl.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <thread>

// libs/httpserver cases, run on every transport a suite names: the std one (sockets and OpenSSL) in tst_httpserver,
// the Qt one (httpserver_qt) in tests/gui/httpserver/tst_qt_transport.

using updraft::http::HttpServer;
using updraft::http::Query;
using updraft::http::Request;
using updraft::http::ResponderPtr;

namespace updraft::test::httpserver_cases
{

// One raw request over a plain socket; the whole answer (the server closes the connection after it).
inline std::string exchange(std::uint16_t port, const std::string& raw)
{
    ::updraft::test::TcpSocket s;

    s.connectToHost(std::string("127.0.0.1"), port);

    if (!s.waitForConnected(5000))
    {
        return {};
    }

    s.write(raw);

    std::string answer;
    ::updraft::test::ElapsedTimer t;

    t.start();

    while (s.state() == ::updraft::test::TcpSocket::ConnectedState && t.elapsed() < 10000)
    {
        ::updraft::test::Wait::pump(std::chrono::milliseconds(20));

        if (s.waitForReadyRead(20))
        {
            answer += s.readAll();
        }
    }

    return answer + s.readAll();
}

// The same over TLS, trusting any certificate (the tests' own is self-signed).
inline std::string exchangeTls(std::uint16_t port, const std::string& raw, std::string* error = nullptr)
{
    ::updraft::test::TlsSocket s;

    s.setPeerVerifyMode(::updraft::test::TlsSocket::VerifyNone);
    s.connectToHostEncrypted(std::string("127.0.0.1"), port);

    ::updraft::test::ElapsedTimer wait; // pump events rather than block: Qt's server may run on this same thread

    wait.start();

    while (!s.isEncrypted() && s.state() != ::updraft::test::TcpSocket::UnconnectedState && wait.elapsed() < 10000)
    {
        ::updraft::test::Wait::pump(std::chrono::milliseconds(20));
    }

    if (!s.isEncrypted())
    {
        if (error)
        {
            *error = s.errorString();
        }

        return {};
    }

    s.write(raw);

    std::string answer;
    ::updraft::test::ElapsedTimer t;

    t.start();

    while (s.state() == ::updraft::test::TcpSocket::ConnectedState && t.elapsed() < 10000)
    {
        ::updraft::test::Wait::pump(std::chrono::milliseconds(20));

        if (s.waitForReadyRead(20))
        {
            answer += s.readAll();
        }
    }

    return answer + s.readAll();
}

inline int statusOf(const std::string& answer)
{
    return ::updraft::test::TextOps::toInt(::updraft::test::TextOps::mid(answer, 9, 3));
}

inline std::string bodyOf(const std::string& answer)
{
    return ::updraft::test::TextOps::mid(answer, static_cast<std::int64_t>(answer.find("\r\n\r\n")) + 4);
}

} // namespace updraft::test::httpserver_cases

using namespace updraft::test::httpserver_cases;

class TstHttpServer
{
    // Every server test runs on the transports the suite names (its "qt" column says which).
    static void transports()
    {
        ::updraft::test::Rows::column("qt");
        Transports::rows();
    }

    static HttpServer::Options options()
    {
        UPDRAFT_FETCH(bool, qt);

        HttpServer::Options currentOptions;

        if (qt)
        {
            currentOptions.transport = Transports::qt();
        }

        return currentOptions;
    }

public:
    void initTestCase_data() { transports(); }

    void answersAndRefuses()
    {
        HttpServer::Options currentOptions = options();
        currentOptions.maxRequest = 1024;
        std::mutex lock;
        Request seen;

        const auto keepAndAnswer = [&](const ResponderPtr& s, const Request& r)
        {
            {
                std::lock_guard guard(lock);

                seen = r;
            }

            updraft::base::Json body;

            s->sendJson(HttpServer::bearerMatches(r, "tok") ? 200 : 401, body.set("path", r.path));
        };

        HttpServer server(currentOptions, keepAndAnswer);
        std::string err;

        REQUIRE_MESSAGE(server.start(&err), err.c_str());

        const std::string ok = exchange(
            server.port(),
            "POST /v1/x%20y?q=1 HTTP/1.1\r\nHost: h\r\nAuthorization: Bearer tok\r\nContent-Length: 4\r\n\r\nbody");

        UPDRAFT_COMPARE(statusOf(ok), 200);
        UPDRAFT_COMPARE(bodyOf(ok), std::string(R"({"path":"/v1/x y"})"));

        const Request got = [&]
        {
            std::lock_guard guard(lock);

            return seen;
        }();

        UPDRAFT_COMPARE(got.method, std::string("POST"));
        UPDRAFT_COMPARE(got.body, std::string("body"));
        UPDRAFT_COMPARE(got.query.value("q"), std::string("1"));
        UPDRAFT_COMPARE(got.header("host"), std::string("h"));
        UPDRAFT_COMPARE(statusOf(exchange(server.port(), "GET / HTTP/1.1\r\nAuthorization: Bearer nope\r\n\r\n")), 401);
        UPDRAFT_COMPARE(statusOf(exchange(server.port(), "garbage\r\n\r\n")), 400);
        UPDRAFT_COMPARE(statusOf(exchange(server.port(), "POST / HTTP/1.1\r\nContent-Length: 4096\r\n\r\n")), 413);
        UPDRAFT_COMPARE(statusOf(exchange(server.port(), "POST / HTTP/1.1\r\nContent-Length: x\r\n\r\n")), 400);
        UPDRAFT_COMPARE(
            statusOf(exchange(server.port(), "POST / HTTP/1.1\r\nContent-Length: 1\r\nContent-Length: 1\r\n\r\na")),
            400);
        UPDRAFT_COMPARE(statusOf(exchange(server.port(),
                                          "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n1\r\na\r\n0\r\n\r\n")),
                        400);
        UPDRAFT_COMPARE(statusOf(exchange(server.port(), "GET / HTTP/1.1\r\nno colon here\r\n\r\n")), 400);
        UPDRAFT_COMPARE(statusOf(exchange(server.port(), "POST / HTTP/1.1\r\n\r\n" + std::string(2000, 'a'))), 413);

        // read by Beast: stricter than the hand-written parser was, and nothing a real client sends
        UPDRAFT_COMPARE(statusOf(exchange(server.port(), "GET /\r\n\r\n")), 400); // no HTTP version
        UPDRAFT_COMPARE(statusOf(exchange(server.port(), "GET / HTTP/1.1\nHost: h\n\n")),
                        400); // bare LF (used to wait for more)
        UPDRAFT_COMPARE(
            statusOf(exchange(server.port(), "POST / HTTP/1.1\r\nContent-Length: 2\r\nContent-Length: 1\r\n\r\nab")),
            400);
        UPDRAFT_COMPARE(
            statusOf(exchange(server.port(), "POST / HTTP/1.1\r\nContent-Length: 99999999999999999999\r\n\r\n")), 400);
        UPDRAFT_COMPARE(statusOf(exchange(server.port(), "G\x01T / HTTP/1.1\r\n\r\n")), 400);
    }

    // A handler may keep the responder and answer later; once the client has gone, answering does nothing.
    void answersLaterOrNotAtAll()
    {
        std::mutex lock; // the std transport calls the handler on its own thread
        ResponderPtr held;

        const auto kept = [&]
        {
            std::lock_guard guard(lock);

            return held;
        };

        const auto holdResponder = [&](const ResponderPtr& s, const Request&)
        {
            std::lock_guard guard(lock);

            held = s;
        };

        HttpServer server(options(), holdResponder);
        std::string err;

        REQUIRE(server.start(&err));

        ::updraft::test::TcpSocket c;

        c.connectToHost(std::string("127.0.0.1"), server.port());
        REQUIRE(c.waitForConnected(5000));
        c.write("GET / HTTP/1.1\r\n\r\n");
        UPDRAFT_TRY(kept(), 5000);
        REQUIRE(kept()->connected());
        c.abort();
        UPDRAFT_TRY(!kept()->connected(), 5000);
        kept()->send(200, "late"); // nothing to send it to: no crash, no effect
    }

    // The body arrives in pieces, and an answer from another thread still reaches the client.
    void answersFromAnotherThread()
    {
        const auto answerFromThread = [](const ResponderPtr& s, const Request& r)
        {
            auto work = [s, body = r.body]
            {
                s->send(200, body);
            };

            std::thread(std::move(work)).detach();
        };

        HttpServer server(options(), answerFromThread);
        std::string err;

        REQUIRE(server.start(&err));

        ::updraft::test::TcpSocket c;

        c.connectToHost(std::string("127.0.0.1"), server.port());
        REQUIRE(c.waitForConnected(5000));
        c.write("POST / HTTP/1.1\r\nContent-Length: 10\r\n\r\nhello");
        c.flush();
        ::updraft::test::Wait::wait(50);
        c.write(" you!");

        std::string answer;

        UPDRAFT_TRY((answer += c.readAll()).ends_with("hello you!"), 5000);
        UPDRAFT_COMPARE(statusOf(answer), 200);
    }

    // A big answer is sent in full even when the socket takes it in parts.
    void sendsALargeAnswer()
    {
        const std::string big(4 * 1024 * 1024, 'x');

        const auto answerBig = [&](const ResponderPtr& s, const Request&)
        {
            s->send(200, big);
        };

        HttpServer server(options(), answerBig);
        std::string err;

        REQUIRE(server.start(&err));

        const std::string answer = exchange(server.port(), "GET / HTTP/1.1\r\n\r\n");

        UPDRAFT_COMPARE(bodyOf(answer).size(), std::ptrdiff_t(big.size()));
    }

    // Files from disk: whole, a single range, past the end, HEAD, missing; plain and over TLS; a client that leaves
    // halfway through a large one does not stop the server.
    void servesFilesInRanges()
    {
        UPDRAFT_FETCH(bool, qt);

        ::updraft::test::TempDir dir;
        std::string data(8 * 1024 * 1024 + 7, '\0');

        for (std::size_t i = 0; i < data.size(); ++i)
        {
            data[i] = char('a' + (i * 7 + i / 4093) % 26);
        }

        const std::string path = dir.filePath(std::string("disk.img"));

        REQUIRE(updraft::base::Fs::writeFileAtomic(path, data));

        std::string err;
        const std::string cert = dir.filePath(std::string("cert.pem"));
        const std::string key = dir.filePath(std::string("key.pem"));

        REQUIRE(updraft::tls::OpenSsl::writeSelfSigned(cert, key, &err, updraft::tls::OpenSsl::KeyType::Rsa));

        const auto handler = [&](const ResponderPtr& s, const Request& r)
        {
            s->sendFile(r.path == "/img" ? path : dir.filePath(std::string("none")), r);
        };

        HttpServer server(options(), handler);

        REQUIRE(server.start(&err));

        const auto port = server.port();
        const std::string whole = exchange(port, "GET /img HTTP/1.1\r\n\r\n");

        UPDRAFT_COMPARE(statusOf(whole), 200);
        REQUIRE(bodyOf(whole) == data);
        REQUIRE(whole.find("Accept-Ranges: bytes") != std::string::npos);

        const std::string part = exchange(port, "GET /img HTTP/1.1\r\nRange: bytes=5000000-5000099\r\n\r\n");

        UPDRAFT_COMPARE(statusOf(part), 206);
        REQUIRE(bodyOf(part) == data.substr(5000000, 100));
        REQUIRE(part.find("Content-Range: bytes 5000000-5000099/" + std::to_string(data.size())) != std::string::npos);

        const std::string tail = exchange(port, "GET /img HTTP/1.1\r\nRange: bytes=8388600-\r\n\r\n");

        REQUIRE(bodyOf(tail) == data.substr(8388600));
        UPDRAFT_COMPARE(statusOf(exchange(port, "GET /img HTTP/1.1\r\nRange: bytes=99999999-\r\n\r\n")), 416);

        const std::string head = exchange(port, "HEAD /img HTTP/1.1\r\n\r\n");

        UPDRAFT_COMPARE(statusOf(head), 200);
        REQUIRE(bodyOf(head).empty());
        UPDRAFT_COMPARE(statusOf(exchange(port, "GET /missing HTTP/1.1\r\n\r\n")), 404);

        for (int i = 0; i < 5; ++i)
        {
            // leave after the first bytes
            ::updraft::test::TcpSocket c;

            c.connectToHost(std::string("127.0.0.1"), port);
            REQUIRE(c.waitForConnected(5000));
            c.write(std::string("GET /img HTTP/1.1\r\n\r\n"));
            c.waitForReadyRead(2000);
            c.abort();
        }

        ::updraft::test::Wait::wait(100);
        UPDRAFT_COMPARE(statusOf(exchange(port, "GET /img HTTP/1.1\r\nRange: bytes=0-9\r\n\r\n")), 206);

        HttpServer::Options currentOptions = options();
        currentOptions.tlsCert = cert;
        currentOptions.tlsKey = key;
        HttpServer secure(currentOptions, handler);

        REQUIRE(secure.start(&err));

        const std::string overTls = exchangeTls(secure.port(), "GET /img HTTP/1.1\r\nRange: bytes=1-\r\n\r\n");

        UPDRAFT_COMPARE(statusOf(overTls), 206);
        REQUIRE(bodyOf(overTls) == data.substr(1));
    }

    void readsByteRanges()
    {
        using updraft::http::ByteRange;
        ByteRange range;

        UPDRAFT_COMPARE(ByteRange::parse("", 100, &range), ByteRange::Kind::Whole);
        UPDRAFT_COMPARE(range.length, std::uint64_t(100));
        UPDRAFT_COMPARE(ByteRange::parse("bytes=10-", 100, &range), ByteRange::Kind::Part);
        UPDRAFT_COMPARE(range.first, std::uint64_t(10));
        UPDRAFT_COMPARE(range.length, std::uint64_t(90));
        UPDRAFT_COMPARE(ByteRange::parse("bytes=10-500", 100, &range), ByteRange::Kind::Part);
        UPDRAFT_COMPARE(range.length, std::uint64_t(90));
        UPDRAFT_COMPARE(ByteRange::parse("bytes=100-", 100, &range), ByteRange::Kind::Unsatisfiable);

        for (const char* junk :
             { "bytes=-5", "bytes=1-2,4-5", "bytes=5-1", "items=1-", "bytes=x-", "bytes=1-y", "bytes=1" })
        {
            UPDRAFT_COMPARE(ByteRange::parse(junk, 100, &range), ByteRange::Kind::Whole);
            UPDRAFT_COMPARE(range.length, std::uint64_t(100));
        }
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

#ifdef __APPLE__
        if (qt && !rsa)
        {
            UPDRAFT_SKIP("Qt's Secure Transport backend cannot serve an EC key (SecPKCS12Import fails); OpenSSL can");
        }
#elif defined(_WIN32)
        if (qt && !rsa)
        {
            UPDRAFT_SKIP(
                "Qt's Schannel backend loads an EC key but cannot serve with it (the handshake fails); OpenSSL can");
        }
#endif

        ::updraft::test::TempDir dir;
        const std::string cert = dir.filePath(std::string("cert.pem"));
        const std::string key = dir.filePath(std::string("key.pem"));
        std::string err;
        using Key = updraft::tls::OpenSsl::KeyType;

        REQUIRE_MESSAGE(updraft::tls::OpenSsl::writeSelfSigned(cert, key, &err, rsa ? Key::Rsa : Key::Ec), err.c_str());

        HttpServer::Options currentOptions = options();
        currentOptions.tlsCert = cert;
        currentOptions.tlsKey = key;

        const auto answerSecure = [](const ResponderPtr& s, const Request& r)
        {
            s->send(200, "secure " + r.body);
        };

        HttpServer server(currentOptions, answerSecure);

        REQUIRE_MESSAGE(server.start(&err), err.c_str());
        UPDRAFT_COMPARE(server.scheme(), std::string("https"));

        std::string tlsError;
        const std::string answer =
            exchangeTls(server.port(), "POST / HTTP/1.1\r\nContent-Length: 2\r\n\r\nhi", &tlsError);

        REQUIRE_MESSAGE(!answer.empty(), (tlsError).c_str());
        UPDRAFT_COMPARE(statusOf(answer), 200);
        UPDRAFT_COMPARE(bodyOf(answer), std::string("secure hi"));
        UPDRAFT_COMPARE(statusOf(exchangeTls(server.port(), "POST / HTTP/1.1\r\nContent-Length: 99999999\r\n\r\n")),
                        413);

        // a client that does not speak TLS gets nothing and the server goes on
        REQUIRE(statusOf(exchange(server.port(), "GET / HTTP/1.1\r\n\r\n")) != 200);
        UPDRAFT_COMPARE(statusOf(exchangeTls(server.port(), "GET / HTTP/1.1\r\n\r\n")), 200);
    }

    // Clients that reset right after their request, mid-handshake-tickets or mid-answer, never take the server down.
    void survivesTlsClientsThatReset()
    {
        UPDRAFT_FETCH(bool, qt);

        ::updraft::test::TempDir dir;
        const std::string cert = dir.filePath(std::string("cert.pem"));
        const std::string key = dir.filePath(std::string("key.pem"));
        std::string err;

        REQUIRE(updraft::tls::OpenSsl::writeSelfSigned(cert, key, &err, updraft::tls::OpenSsl::KeyType::Rsa));

        HttpServer::Options currentOptions = options();
        currentOptions.tlsCert = cert;
        currentOptions.tlsKey = key;

        const auto answerLong = [](const ResponderPtr& s, const Request&)
        {
            s->send(200, std::string(64 * 1024, 'x'));
        };

        HttpServer server(currentOptions, answerLong);

        REQUIRE(server.start(&err));

        for (int i = 0; i < 30; ++i)
        {
            ::updraft::test::TlsSocket c;

            c.setPeerVerifyMode(::updraft::test::TlsSocket::VerifyNone);
            c.connectToHostEncrypted(std::string("127.0.0.1"), server.port());

            ::updraft::test::ElapsedTimer t;

            t.start();

            while (!c.isEncrypted() && c.state() != ::updraft::test::TcpSocket::UnconnectedState && t.elapsed() < 5000)
            {
                ::updraft::test::Wait::pump(std::chrono::milliseconds(5));
            }

            c.write("GET / HTTP/1.1\r\n\r\n");
            c.flush();

            if (i % 2)
            {
                ::updraft::test::Wait::wait(i % 7);
            }

            c.abort();
        }

        ::updraft::test::Wait::wait(qt ? 50 : 200);
        UPDRAFT_COMPARE(statusOf(exchangeTls(server.port(), "GET / HTTP/1.1\r\n\r\n")), 200); // still serving
    }

    void refusesUnusableTlsFiles()
    {
        ::updraft::test::TempDir dir;
        const std::string cert = dir.filePath(std::string("cert.pem"));
        const std::string key = dir.filePath(std::string("key.pem"));
        const std::string other = dir.filePath(std::string("other.pem"));
        const std::string otherKey = dir.filePath(std::string("otherkey.pem"));
        std::string err;

        REQUIRE(updraft::tls::OpenSsl::writeSelfSigned(cert, key, &err));
        REQUIRE(updraft::tls::OpenSsl::writeSelfSigned(other, otherKey, &err));

        const auto fails = [&](const std::string& c, const std::string& k)
        {
            HttpServer::Options currentOptions = options();
            currentOptions.tlsCert = c;
            currentOptions.tlsKey = k;
            const auto ignoreRequest = [](const ResponderPtr&, const Request&) {};
            HttpServer server(currentOptions, ignoreRequest);
            std::string why;

            return !server.start(&why) && !why.empty();
        };

        REQUIRE(fails(cert, dir.filePath(std::string("missing.pem"))));
        REQUIRE(fails(key, key));   // a key is not a certificate
        REQUIRE(fails(cert, cert)); // a certificate is not a key
        UPDRAFT_FETCH(bool, qt);

        if (!qt)
        {
            REQUIRE(fails(cert, otherKey)); // OpenSSL also checks that they belong together
        }
    }

    void refusesABadBindAddress()
    {
        HttpServer::Options currentOptions = options();
        currentOptions.bindAddress = "not an address";
        const auto ignoreRequest = [](const ResponderPtr&, const Request&) {};
        HttpServer server(currentOptions, ignoreRequest);
        std::string err;

        REQUIRE(!server.start(&err));
        REQUIRE(!err.empty());
    }

    // '+' is not a space, a name without "=" is there without a value, and the first of two counts.
    void queriesAreDecoded()
    {
        for (const auto& [raw, want] :
             std::map<std::string, std::string>
             {
                 { "product=a+b", "a+b" },
                 { "product=a%2Bb", "a+b" },
                 { "product=caf%C3%A9&channel=beta", "caf\u00e9" },
                 { "channel=x&product=", "" },
                 { "product", "" },
                 { "product=1&product=2", "1" },
                 { "a=%zz&product=%41%42", "AB" },
                 { "product=%2", "%2" },
                 { "&&product=x&&", "x" },
                 { "pro%64uct=y", "y" }
             })
        {
            UPDRAFT_COMPARE(updraft::http::Query::parse(raw).value("product"), want);
        }
    }
};
