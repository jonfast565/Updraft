// libs/httpserver on its std transport (sockets and OpenSSL); tests/gui/httpserver/tst_qt_transport runs the same
// cases on the Qt one.
#include "HttpServerCases.h"

#include <atomic>
#include <future>
#include <thread>
#include <vector>

void Transports::rows() { ::updraft::test::Rows::newRow("std") << static_cast<bool>(false); }
HttpServer::TransportFactory Transports::qt() { return {}; }

UPDRAFT_CASE(TstHttpServer, answersAndRefuses)
UPDRAFT_CASE(TstHttpServer, answersLaterOrNotAtAll)
UPDRAFT_CASE(TstHttpServer, answersFromAnotherThread)
UPDRAFT_CASE(TstHttpServer, sendsALargeAnswer)
UPDRAFT_CASE(TstHttpServer, servesFilesInRanges)
UPDRAFT_CASE(TstHttpServer, readsByteRanges)
UPDRAFT_DATA_CASE(TstHttpServer, servesHttps)
UPDRAFT_CASE(TstHttpServer, survivesTlsClientsThatReset)
UPDRAFT_CASE(TstHttpServer, refusesUnusableTlsFiles)
UPDRAFT_CASE(TstHttpServer, refusesABadBindAddress)

// What only the server's own transport does.
class TstOwnTransport {
public:
    // A stream arrives piece by piece, also while a handler is busy with somebody else's request, and ends when it is closed.
    void aStreamIsNotHeldUpByASlowHandler()
    {
        std::shared_ptr<updraft::http::Stream> stream;
        std::promise<void> opened;
        HttpServer server({}, [&](const ResponderPtr &s, const Request &r) {
            if (r.path == "/slow") { std::this_thread::sleep_for(std::chrono::milliseconds(1500)); return s->send(200, "late"); }
            stream = s->stream(200, {{"Content-Type", "text/event-stream"}});
            opened.set_value();
        });
        std::string err;
        REQUIRE_MESSAGE(server.start(&err), err);
        updraft::test::TcpSocket events, slow;
        events.connectToHost(std::string("127.0.0.1"), server.port());
        REQUIRE(events.waitForConnected(5000));
        events.write("GET /events HTTP/1.1\r\nHost: h\r\n\r\n");
        REQUIRE(opened.get_future().wait_for(std::chrono::seconds(5)) == std::future_status::ready);
        REQUIRE(stream);
        slow.connectToHost(std::string("127.0.0.1"), server.port());
        REQUIRE(slow.waitForConnected(5000));
        slow.write("GET /slow HTTP/1.1\r\nHost: h\r\n\r\n");
        std::string got;
        const auto until = [&](const std::string &text) {
            const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(1000);
            while (got.find(text) == std::string::npos && std::chrono::steady_clock::now() < end) if (events.waitForReadyRead(20)) got += events.readAll();
            return got.find(text) != std::string::npos;
        };
        for (const std::string piece : {"data: one\n\n", "data: two\n\n"}) {
            stream->send(piece);
            REQUIRE_MESSAGE(until(piece), got);
        }
        REQUIRE(got.starts_with("HTTP/1.1 200 OK\r\n"));
        REQUIRE(got.find("Content-Length") == std::string::npos);
        REQUIRE(stream->open());
        stream->send("data: last\n\n");
        stream->close();
        REQUIRE_MESSAGE(until("last"), got);
        REQUIRE(updraft::test::Wait::until([&] { return !stream->open(); }));
        stream->send("nobody hears this");
    }

    void aStreamSeesTheClientGo()
    {
        std::shared_ptr<updraft::http::Stream> stream;
        std::atomic<bool> opened{false};
        auto server = std::make_unique<HttpServer>(HttpServer::Options{}, [&](const ResponderPtr &s, const Request &) { stream = s->stream(200, {}); opened = true; });
        std::string err;
        REQUIRE_MESSAGE(server->start(&err), err);
        for (const bool serverGoes : {false, true}) {
            opened = false;
            auto client = std::make_unique<updraft::test::TcpSocket>();
            client->connectToHost(std::string("127.0.0.1"), server->port());
            REQUIRE(client->waitForConnected(5000));
            client->write("GET / HTTP/1.1\r\nHost: h\r\n\r\n");
            REQUIRE(updraft::test::Wait::until([&] { return opened.load(); }));
            REQUIRE(stream->open());
            if (serverGoes) server.reset();
            else client.reset();
            REQUIRE(updraft::test::Wait::until([&] { return !stream->open(); }));
            stream->send("x");   // after the server, too
        }
    }

    // What was read just before a connection was dropped still arrives after it.
    void bytesThatArriveAsAConnectionIsDroppedAreIgnored()
    {
        HttpServer server({}, [](const ResponderPtr &s, const Request &) { s->abort(); });
        std::string err;
        REQUIRE_MESSAGE(server.start(&err), err);
        std::vector<std::thread> clients;
        for (int i = 0; i < 8; ++i)
            clients.emplace_back([port = server.port()] {
                for (int round = 0; round < 100; ++round) {
                    std::string why;
                    const auto fd = updraft::test::Net::connect("127.0.0.1", port, &why);
                    if (fd == updraft::test::Net::invalid) continue;
                    const std::string ask = "GET / HTTP/1.1\r\nHost: h\r\n\r\n";
                    updraft::test::Net::send(fd, ask.data(), ask.size());
                    for (int n = 0; n < 2000; ++n)
                        if (updraft::test::Net::send(fd, "x", 1) < 0 && !updraft::test::Net::wouldBlock()) break;
                    updraft::test::Net::close(fd);
                }
            });
        for (std::thread &c : clients) c.join();
        updraft::test::TcpSocket after;
        after.connectToHost(std::string("127.0.0.1"), server.port());
        REQUIRE(after.waitForConnected(5000));
    }

    // Not a WebSocket request, or one without its key: refused, and the handler may still answer.
    void onlyAnUpgradeBecomesAWebSocket()
    {
        HttpServer server({}, [&](const ResponderPtr &s, const Request &r) { if (!s->upgrade(r, {}, {})) s->send(426, "no"); });
        std::string err;
        REQUIRE_MESSAGE(server.start(&err), err);
        UPDRAFT_COMPARE(statusOf(exchange(server.port(), "GET / HTTP/1.1\r\nHost: h\r\n\r\n")), 426);
        UPDRAFT_COMPARE(statusOf(exchange(server.port(), "GET / HTTP/1.1\r\nHost: h\r\nUpgrade: websocket\r\n\r\n")), 426);
    }
};

UPDRAFT_CASE(TstOwnTransport, aStreamIsNotHeldUpByASlowHandler)
UPDRAFT_CASE(TstOwnTransport, aStreamSeesTheClientGo)
UPDRAFT_CASE(TstOwnTransport, bytesThatArriveAsAConnectionIsDroppedAreIgnored)
UPDRAFT_CASE(TstOwnTransport, onlyAnUpgradeBecomesAWebSocket)
