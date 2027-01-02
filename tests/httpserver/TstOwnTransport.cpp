// libs/httpserver on its std transport (sockets and OpenSSL); tests/gui/httpserver/tst_qt_transport runs the same
// cases on the Qt one.
#include "support/TcpSocket.h"
#include "support/TestUtil.h"
#include "TstHttpServer.h"
#include "updraft/httpserver/Intake.h"

#include <atomic>
#include <future>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

// What only the server's own transport does.
class TstOwnTransport
{
public:
    // A stream arrives piece by piece, also while a handler is busy with somebody else's request, and ends when it is
    // closed.
    // Only for a client that asks for it, and for none that says more than it was asked.
    void staysForTheNextRequest()
    {
        HttpServer::Options options;
        options.maxRequest = 1024;

        const auto echo = [](const auto& s, const auto& r)
        {
            s->send(200, r.body + "!");
        };

        HttpServer server(options, echo);
        std::string err;

        REQUIRE_MESSAGE(server.start(&err), err);

        const auto ask = [](const std::string& body, const std::string& connection)
        {
            return "POST / HTTP/1.0\r\nConnection: " + connection +
                   "\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
        };

        ::updraft::test::TcpSocket c;

        const auto answer = [&c](const std::string& end)
        {
            std::string in;

            while (!in.ends_with(end) && c.waitForReadyRead(5000))
            {
                in += c.readAll();
            }

            return in;
        };

        c.connectToHost("127.0.0.1", server.port());

        for (const std::string& body : { "one", "two", "three" })
        {
            c.write(ask(body, "keep-alive"));

            const std::string got = answer(body + "!");

            REQUIRE_MESSAGE(
                (got.starts_with("HTTP/1.1 200") && got.find("Connection: keep-alive") != std::string::npos), got);
        }

        c.write(ask("four", "close"));
        REQUIRE(answer("four!").find("Connection: close") != std::string::npos);
        c.waitForReadyRead(5000);
        c.readAll();
        REQUIRE(c.state() == ::updraft::test::TcpSocket::UnconnectedState);

        // Two at once: the first is answered, and the connection ends with it.
        c.connectToHost("127.0.0.1", server.port());
        c.write(ask("one", "keep-alive") + ask("two", "keep-alive"));
        REQUIRE(answer("one!").find("Connection: close") != std::string::npos);

        // One it can't read ends it, too.
        c.connectToHost("127.0.0.1", server.port());
        c.write(ask("one", "keep-alive"));
        answer("one!");
        c.write("nonsense\r\n\r\n");
        REQUIRE(answer("}").starts_with("HTTP/1.1 400"));
        c.waitForReadyRead(5000);
        c.readAll();
        REQUIRE(c.state() == ::updraft::test::TcpSocket::UnconnectedState);
    }

    void aStreamIsNotHeldUpByASlowHandler()
    {
        std::shared_ptr<updraft::http::Stream> stream;
        std::promise<void> opened;

        const auto answerSlowly = [&](const ResponderPtr& s, const Request& r)
        {
            if (r.path == "/slow")
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(1500));
                return s->send(200, "late");
            }

            stream = s->stream(200, { { "Content-Type", "text/event-stream" } });
            opened.set_value();
        };

        HttpServer server({}, answerSlowly);
        std::string err;

        REQUIRE_MESSAGE(server.start(&err), err);

        updraft::test::TcpSocket events;
        updraft::test::TcpSocket slow;

        events.connectToHost(std::string("127.0.0.1"), server.port());
        REQUIRE(events.waitForConnected(5000));
        events.write("GET /events HTTP/1.1\r\nHost: h\r\n\r\n");
        REQUIRE(opened.get_future().wait_for(std::chrono::seconds(5)) == std::future_status::ready);
        REQUIRE(stream);
        slow.connectToHost(std::string("127.0.0.1"), server.port());
        REQUIRE(slow.waitForConnected(5000));
        slow.write("GET /slow HTTP/1.1\r\nHost: h\r\n\r\n");

        std::string got;

        const auto until = [&](const std::string& text)
        {
            const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(1000);
            while (got.find(text) == std::string::npos && std::chrono::steady_clock::now() < end)
            {
                if (events.waitForReadyRead(20))
                {
                    got += events.readAll();
                }
            }

            return got.find(text) != std::string::npos;
        };

        for (const std::string piece : { "data: one\n\n", "data: two\n\n" })
        {
            stream->send(piece);
            REQUIRE_MESSAGE(until(piece), got);
        }

        REQUIRE(got.starts_with("HTTP/1.1 200 OK\r\n"));
        REQUIRE(got.find("Content-Length") == std::string::npos);
        REQUIRE(stream->open());
        stream->send("data: last\n\n");
        stream->close();
        REQUIRE_MESSAGE(until("last"), got);

        const auto done = [&]
        {
            return !stream->open();
        };

        REQUIRE(updraft::test::Wait::until(done));
        stream->send("nobody hears this");
    }

    void aStreamSeesTheClientGo()
    {
        std::shared_ptr<updraft::http::Stream> stream;
        std::atomic<bool> opened{ false };

        const auto openStream = [&](const ResponderPtr& s, const Request&)
        {
            stream = s->stream(200, {});
            opened = true;
        };

        auto server = std::make_unique<HttpServer>(HttpServer::Options{}, openStream);
        std::string err;

        REQUIRE_MESSAGE(server->start(&err), err);

        for (const bool serverGoes : { false, true })
        {
            opened = false;

            auto client = std::make_unique<updraft::test::TcpSocket>();

            client->connectToHost(std::string("127.0.0.1"), server->port());
            REQUIRE(client->waitForConnected(5000));
            client->write("GET / HTTP/1.1\r\nHost: h\r\n\r\n");

            const auto done = [&]
            {
                return opened.load();
            };

            REQUIRE(updraft::test::Wait::until(done));
            REQUIRE(stream->open());

            if (serverGoes)
            {
                server.reset();
            }
            else
            {
                client.reset();
            }

            const auto isStreamClosed = [&]
            {
                return !stream->open();
            };

            REQUIRE(updraft::test::Wait::until(isStreamClosed));
            stream->send("x"); // after the server, too
        }
    }

    // What was read just before a connection was dropped still arrives after it.
    void bytesThatArriveAsAConnectionIsDroppedAreIgnored()
    {
        const auto abortRequest = [](const ResponderPtr& s, const Request&)
        {
            s->abort();
        };

        HttpServer server({}, abortRequest);
        std::string err;

        REQUIRE_MESSAGE(server.start(&err), err);

        std::vector<std::thread> clients;

        for (int i = 0; i < 8; ++i)
        {
            auto connectOften = [port = server.port()]
            {
                for (int round = 0; round < 100; ++round)
                {
                    std::string why;
                    const auto fd = updraft::test::Net::connect("127.0.0.1", port, &why);

                    if (fd == updraft::test::Net::invalid)
                    {
                        continue;
                    }

                    const std::string ask = "GET / HTTP/1.1\r\nHost: h\r\n\r\n";

                    updraft::test::Net::send(fd, ask.data(), ask.size());

                    for (int n = 0; n < 2000; ++n)
                    {
                        if (updraft::test::Net::send(fd, "x", 1) < 0 && !updraft::test::Net::wouldBlock())
                        {
                            break;
                        }
                    }

                    updraft::test::Net::close(fd);
                }
            };

            clients.emplace_back(std::move(connectOften));
        }

        for (std::thread& c : clients)
        {
            c.join();
        }

        updraft::test::TcpSocket after;

        after.connectToHost(std::string("127.0.0.1"), server.port());
        REQUIRE(after.waitForConnected(5000));
    }

    // Not a WebSocket request, or one without its key: refused, and the handler may still answer.
    void onlyAnUpgradeBecomesAWebSocket()
    {
        const auto refuseUpgrade = [&](const ResponderPtr& s, const Request& r)
        {
            if (!s->upgrade(r, {}, {}))
            {
                s->send(426, "no");
            }
        };

        HttpServer server({}, refuseUpgrade);
        std::string err;

        REQUIRE_MESSAGE(server.start(&err), err);
        UPDRAFT_COMPARE(statusOf(exchange(server.port(), "GET / HTTP/1.1\r\nHost: h\r\n\r\n")), 426);
        UPDRAFT_COMPARE(statusOf(exchange(server.port(), "GET / HTTP/1.1\r\nHost: h\r\nUpgrade: websocket\r\n\r\n")),
                        426);
    }

    // One request that goes wrong ends itself, and not the server.
    void anErrorEndsOnlyItsRequest()
    {
        const auto answerOrThrow = [&](const ResponderPtr& s, const Request& r)
        {
            if (r.path == "/bad")
            {
                throw std::out_of_range("map::at");
            }

            s->send(200, "fine");
        };

        HttpServer server({}, answerOrThrow);
        std::string err;

        REQUIRE_MESSAGE(server.start(&err), err);
        UPDRAFT_COMPARE(statusOf(exchange(server.port(), "GET /bad HTTP/1.1\r\nHost: h\r\n\r\n")), 500);
        UPDRAFT_COMPARE(statusOf(exchange(server.port(), "GET / HTTP/1.1\r\nHost: h\r\n\r\n")), 200);
    }

    // Whoever only holds connections open keeps nobody else out for longer than a request may take, and gets no more
    // than a share.
    void silentConnectionsGetAShare()
    {
        HttpServer::Options options;
        options.maxUnasked = 5;

        const auto answerFine = [](const ResponderPtr& s, const Request&)
        {
            s->send(200, "fine");
        };

        HttpServer server(options, answerFine);
        std::string err;

        REQUIRE_MESSAGE(server.start(&err), err);

        std::vector<std::unique_ptr<updraft::test::TcpSocket>> silent;

        for (int i = 0; i < 5; ++i)
        {
            silent.push_back(std::make_unique<updraft::test::TcpSocket>());
            silent.back()->connectToHost(std::string("127.0.0.1"), server.port());
            REQUIRE(silent.back()->waitForConnected(5000));
        }

        const auto served = [&]
        {
            return statusOf(exchange(server.port(), "GET / HTTP/1.1\r\nHost: h\r\n\r\n")) == 200;
        };

        const auto until = [&](bool wanted)
        {
            for (int i = 0; i < 100; ++i)
            {
                if (served() == wanted)
                {
                    return true;
                }

                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }

            return false;
        };

        REQUIRE(until(false));
        silent.pop_back();
        REQUIRE(until(true));
    }

    // A client that takes nothing of a long answer is let go; one that takes it slowly is not.
    void whoTakesNothingIsLetGo()
    {
        HttpServer::Options options;
        options.stalled = std::chrono::seconds(1);
        std::weak_ptr<int> held;
        std::mutex lock; // for it: the server sets it in a thread of its own
        updraft::test::TempDir dir;

        updraft::test::writeFile(dir.path() + "/big", std::string(64 * 1024 * 1024, 'x'));

        const auto sendBigFile = [&](const ResponderPtr& s, const Request& r)
        {
            const auto h = std::make_shared<int>(1);

            {
                const std::lock_guard guard(lock);

                held = h;
            }

            s->sendFile(dir.path() + "/big", r, {}, h);
        };

        HttpServer server(options, sendBigFile);
        std::string err;

        REQUIRE_MESSAGE(server.start(&err), err);

        updraft::test::TcpSocket client;

        client.connectToHost(std::string("127.0.0.1"), server.port());
        REQUIRE(client.waitForConnected(5000));
        client.write("GET / HTTP/1.1\r\nHost: h\r\n\r\n");

        const auto wait = [&](bool there, int ms)
        {
            for (int i = 0; i < ms / 20; ++i)
            {
                {
                    const std::lock_guard guard(lock);

                    if (held.expired() != there)
                    {
                        return true;
                    }
                }

                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }

            return false;
        };

        REQUIRE(wait(true, 5000));
        REQUIRE(wait(false, 10000));
    }

    // A body in many small pieces is put together, and costs no more than its length.
    void aBodyInManyPieces()
    {
        const std::string body(3 * 1024 * 1024, 'b');
        const std::string raw =
            "POST / HTTP/1.1\r\nHost: h\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
        HttpServer::Options options;
        options.maxRequest = 8 * 1024 * 1024;
        std::string got;

        const HttpServer::Handler take = [&](const ResponderPtr&, const Request& r)
        {
            got = r.body;
        };

        updraft::http::Intake intake(options, take, nullptr);
        const auto began = std::chrono::steady_clock::now();

        for (std::size_t i = 0; i < raw.size(); i += 100)
        {
            intake.feed(raw.data() + i, std::min<std::size_t>(100, raw.size() - i));
        }

        REQUIRE(intake.done());
        REQUIRE(got == body);
        REQUIRE(std::chrono::steady_clock::now() - began <
                std::chrono::seconds(5)); // read anew each time it took minutes
    }

    void whoAsksBehindAProxy()
    {
        using updraft::http::Peer;
        using updraft::http::TrustedProxies;
        std::string why;
        const auto proxies = TrustedProxies::parse({ "10.1.0.0/16", "127.0.0.1", "fd00::/8" }, &why);

        REQUIRE_MESSAGE(proxies, why);

        const auto asks = [&](const char* peer, const std::string& header)
        {
            return proxies->client(*Peer::of(peer), header).address;
        };

        UPDRAFT_COMPARE(asks("10.1.2.3", "203.0.113.9"), std::string("203.0.113.9"));
        UPDRAFT_COMPARE(asks("10.1.2.3", "1.1.1.1, 203.0.113.9, 10.1.9.9"),
                        std::string("203.0.113.9")); // the first is what the client wrote
        UPDRAFT_COMPARE(asks("203.0.113.9", "1.1.1.1"), std::string("203.0.113.9")); // not a proxy of ours
        UPDRAFT_COMPARE(asks("10.1.2.3", ""), std::string("10.1.2.3"));
        UPDRAFT_COMPARE(asks("10.1.2.3", "1.1.1.1, junk"), std::string("10.1.2.3"));
        UPDRAFT_COMPARE(asks("127.0.0.1", "203.0.113.9:5123"), std::string("203.0.113.9"));
        UPDRAFT_COMPARE(asks("fd00::1", "[2001:db8::7]:443"), Peer::of("2001:db8::7")->address);
        UPDRAFT_COMPARE(TrustedProxies().client(*Peer::of("127.0.0.1"), "1.1.1.1").address, std::string("127.0.0.1"));

        for (const char* bad : { "", "proxy", "10.0.0.0/0", "10.0.0.0/33", "10.0.0.0/x", "[::1]" })
        {
            REQUIRE_MESSAGE(!TrustedProxies::parse({ bad }, &why), bad);
        }

        // over the wire, the header in two parts
        HttpServer::Options options;
        options.proxies = *proxies;
        Request seen;

        const auto keepRequest = [&](const ResponderPtr& s, const Request& r)
        {
            seen = r;
            s->send(200, "");
        };

        HttpServer server(options, keepRequest);

        REQUIRE_MESSAGE(server.start(&why), why);
        exchange(
            server.port(),
            "GET / HTTP/1.1\r\nHost: h\r\nX-Forwarded-For: 1.1.1.1\r\nX-Forwarded-For: 203.0.113.9\r\nX-Forwarded-For: 10.1.0.1\r\nX-Forwarded-Proto: http\r\n\r\n");
        UPDRAFT_COMPARE(seen.client.address, std::string("203.0.113.9"));
        REQUIRE(seen.peer.loopback);
        REQUIRE(seen.openBefore);
    }
};

UPDRAFT_CASE(TstOwnTransport, staysForTheNextRequest)
UPDRAFT_CASE(TstOwnTransport, aStreamIsNotHeldUpByASlowHandler)
UPDRAFT_CASE(TstOwnTransport, aStreamSeesTheClientGo)
UPDRAFT_CASE(TstOwnTransport, bytesThatArriveAsAConnectionIsDroppedAreIgnored)
UPDRAFT_CASE(TstOwnTransport, onlyAnUpgradeBecomesAWebSocket)
UPDRAFT_CASE(TstOwnTransport, anErrorEndsOnlyItsRequest)
UPDRAFT_CASE(TstOwnTransport, silentConnectionsGetAShare)
UPDRAFT_CASE(TstOwnTransport, whoTakesNothingIsLetGo)
UPDRAFT_CASE(TstOwnTransport, aBodyInManyPieces)
UPDRAFT_CASE(TstOwnTransport, whoAsksBehindAProxy)
