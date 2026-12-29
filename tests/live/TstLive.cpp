// The live channel, both ends together: the same promises on each of the three transports, then what differs: how a
// client finds the one that works, and what it does with a server that fails, refuses or never says a word.
#include "LiveClient.h"
#include "Server.h"
#include "support/Random.h"
#include "support/Rows.h"
#include "support/Test.h"
#include "updraft/live/EventReader.h"
#include "updraft/live/Parcel.h"
#include "updraft/live_server/Hub.h"

#include <atomic>
#include <set>

using namespace updraft;
using namespace updraft::live;
using namespace std::chrono_literals;

class TstLive
{
    static Transport only()
    {
        UPDRAFT_FETCH(int, transport);
        return Transport(transport);
    }

public:
    void transports()
    {
        test::Rows::column("transport");

        for (const Transport t : Transports::all())
        {
            test::Rows::newRow(Transports::name(t)) << int(t);
        }
    }

    void tellsWhatChanged_data() { transports(); }

    void catchesUpAfterARestart_data() { transports(); }

    void closesALineThatMayNotGoOn_data() { transports(); }

    void isRefusedWithoutTheToken_data() { transports(); }

    void theNewestOfAKeyStays_data() { transports(); }

    void stopsWithLinesOpen_data() { transports(); }

    void manyChangesAreOneMessage_data() { transports(); }

    void tellsWhatChanged()
    {
        Server server;

        server.set("a", "1");

        LiveClient client(server.url(), { only() });

        client.start();

        const auto done = [&]
        {
            return client.got["a"] == "1";
        };

        REQUIRE(client.until(done)); // there before it came
        REQUIRE(!client.got.contains("b"));
        client.run(200ms);
        UPDRAFT_COMPARE(client.heard, 1); // and said once
        REQUIRE(client.line->transport() == only());

        const auto began = std::chrono::steady_clock::now();

        server.set("b", "7");

        const auto hasNewestB = [&]
        {
            return client.got["b"] == "7";
        };

        REQUIRE(client.until(hasNewestB));
        REQUIRE(std::chrono::steady_clock::now() - began < 1s);
        server.set("nobody", "1");
        client.line->watch({ "b", "c" });
        server.set("a", "2"); // no longer watched
        server.set("c", "1");

        const auto hasFirstC = [&]
        {
            return client.got["c"] == "1";
        };

        REQUIRE(client.until(hasFirstC));
        client.run(200ms);
        UPDRAFT_COMPARE(client.got["a"], std::string("1"));
        UPDRAFT_COMPARE(client.heard, 3);
        UPDRAFT_COMPARE(client.breaks, 0);
    }

    // What happened while the server or the line was away is news as soon as it is back, and nothing is said twice.
    void catchesUpAfterARestart()
    {
        Server server;

        server.set("a", "1");

        LiveClient client(server.url(), { only() });

        client.start();

        const auto done = [&]
        {
            return client.got["a"] == "1";
        };

        REQUIRE(client.until(done));

        const auto port = server.port();

        server.stop();
        client.run(150ms);
        server.set("b", "2");
        server.start(port);

        const auto hasSecondB = [&]
        {
            return client.got["b"] == "2";
        };

        REQUIRE(client.until(hasSecondB));
        UPDRAFT_COMPARE(client.heard, 2);
        REQUIRE(client.line->up());
    }

    void closesALineThatMayNotGoOn()
    {
        Server server;

        server.set("a", "1");

        LiveClient client(server.url(), { only() });

        client.start();

        const auto done = [&]
        {
            return client.heard == 1;
        };

        REQUIRE(client.until(done));
        server.allow(false);
        server.set("a", "2");
        client.run(300ms);
        UPDRAFT_COMPARE(client.heard, 1);
        server.allow(true);

        const auto hasSecondA = [&]
        {
            return client.got["a"] == "2";
        };

        REQUIRE(client.until(hasSecondA));
    }

    void isRefusedWithoutTheToken()
    {
        Server server;

        server.set("a", "1");

        LiveClient client(server.url(), Transports::all(), "wrong");
        client.options.transports = { only(), Transport::Poll };

        client.start();

        const auto done = [&]
        {
            return client.refused != 0;
        };

        REQUIRE(client.until(done));
        UPDRAFT_COMPARE(client.refused, 401);
        client.run(400ms);
        REQUIRE_MESSAGE(server.asked <= 9,
                        server.asked.load()); // slower and slower, and no other transport is tried for it
        UPDRAFT_COMPARE(client.heard, 0);
    }

    void theNewestOfAKeyStays()
    {
        Server server;
        LiveClient one(server.url(), { only() }, "tok", "m");
        LiveClient two(server.url(), { only() }, "tok", "m");
        one.options.retry = 1s;

        one.start();

        const auto done = [&]
        {
            return server.hub->transportOf("test", "m") == only();
        };

        REQUIRE(one.until(done));
        two.start();
        two.run(200ms);
        one.run(200ms);
        UPDRAFT_COMPARE(server.hub->count("test"), std::size_t(1));
        server.set("a", "1");

        const auto hasHeardOnce = [&]
        {
            return two.heard == 1;
        };

        REQUIRE(two.until(hasHeardOnce));
        one.run(200ms);
        UPDRAFT_COMPARE(one.heard, 0); // it waits long before it comes back
    }

    void stopsWithLinesOpen()
    {
        auto server = std::make_unique<Server>();
        LiveClient client(server->url(), { only() });

        client.start();

        const auto done = [&]
        {
            return server->hub->count("test") == 1;
        };

        REQUIRE(client.until(done));

        const auto began = std::chrono::steady_clock::now();

        server.reset();
        REQUIRE(std::chrono::steady_clock::now() - began < 2s);
        client.run(50ms);

        const auto stopping = std::chrono::steady_clock::now();

        client.line.reset();
        REQUIRE(std::chrono::steady_clock::now() - stopping < 500ms);
    }

    void manyChangesAreOneMessage()
    {
        Server server;
        server.apart = 300ms;

        server.set("a", "0");

        LiveClient client(server.url(), { only() });

        client.start();

        const auto done = [&]
        {
            return client.heard == 1;
        };

        REQUIRE(client.until(done));

        for (int i = 1; i <= 200; ++i)
        {
            server.set("a", std::to_string(i));
        }

        const auto hasNewestA = [&]
        {
            return client.got["a"] == "200";
        };

        REQUIRE(client.until(hasNewestA));
        REQUIRE_MESSAGE(client.heard <= 4, client.heard);
    }

    // The best one that works is used, and tried again later when it did not.
    void fallsBackAndComesBack()
    {
        Server server;

        server.set("a", "1");
        server.refuseSockets = 400; // a proxy that knows no WebSockets

        LiveClient client(server.url());
        client.options.better = 700ms;

        client.start();

        const auto done = [&]
        {
            return client.heard == 1;
        };

        REQUIRE(client.until(done));
        REQUIRE(client.line->transport() == Transport::Events);
        server.mute = true; // and one that holds streams back

        LiveClient liveClient(server.url());

        liveClient.start();

        const auto hasHeardOnce = [&]
        {
            return liveClient.heard == 1;
        };

        REQUIRE(liveClient.until(hasHeardOnce));
        REQUIRE(liveClient.line->transport() == Transport::Poll);
        server.refuseSockets = 0;

        const auto isWebSocket = [&]
        {
            return client.line->transport() == Transport::WebSocket;
        };

        REQUIRE(client.until(isWebSocket));
        UPDRAFT_COMPARE(client.heard, 1);
        server.set("a", "2");

        const auto hasHeardTwice = [&]
        {
            return client.heard == 2;
        };

        REQUIRE(client.until(hasHeardTwice));
    }

    void aServerMayOfferFewer()
    {
        Hub::Options options;
        options.offers = { Transport::Poll };
        Server server(options);

        server.set("a", "1");

        LiveClient client(server.url());

        client.start();

        const auto done = [&]
        {
            return client.heard == 1;
        };

        REQUIRE(client.until(done));
        REQUIRE(client.line->transport() == Transport::Poll);
    }

    // A server that is set up anew may offer another transport than the one the client knew it by.
    void aServerMayComeBackWithAnother()
    {
        Hub::Options options;
        options.offers = { Transport::Events };
        Server server(options);

        server.set("a", "1");

        LiveClient client(server.url());

        client.start();

        const auto done = [&]
        {
            return client.heard == 1;
        };

        REQUIRE(client.until(done));
        REQUIRE(client.line->transport() == Transport::Events);

        const auto port = server.port();

        server.stop();
        client.run(100ms);
        server.offer({ Transport::Poll });
        server.set("a", "2");
        server.start(port);

        const auto hasSecondA = [&]
        {
            return client.got["a"] == "2";
        };

        REQUIRE(client.until(hasSecondA));
        REQUIRE(client.line->transport() == Transport::Poll);
    }

    void holdsAPollAndKeepsAStreamAlive()
    {
        Hub::Options options;
        options.hold = 550ms;
        options.beat = 100ms;
        Server server(options);
        LiveClient poll(server.url(), { Transport::Poll });
        LiveClient stream(server.url(), { Transport::Events });

        poll.start();
        poll.run(2000ms);
        REQUIRE_MESSAGE((server.asked >= 3 && server.asked <= 6), server.asked.load());
        UPDRAFT_COMPARE(poll.breaks, 0);
        poll.line.reset();
        stream.options.quiet = 1s; // the beats alone keep it
        stream.start();
        stream.run(2500ms);
        UPDRAFT_COMPARE(stream.breaks, 0);
        REQUIRE(stream.line->up());
    }

    void aFailingServerIsAskedLessAndLess()
    {
        Server server;
        server.status = 503;
        LiveClient client(server.url());

        client.start();
        client.run(1000ms);
        REQUIRE_MESSAGE((server.asked >= 3 && server.asked <= 15), server.asked.load());
        client.line.reset(); // or its next try is counted below
        server.status = 404; // no such thing, whatever the transport

        LiveClient old(server.url());

        server.asked = 0;
        old.start();

        const auto done = [&]
        {
            return server.asked >= 3;
        };

        REQUIRE(old.until(done));
        old.run(500ms);
        UPDRAFT_COMPARE(server.asked.load(), 3); // each once, then not for an hour
        old.options.transports = {};
    }

    void onlySoManyLines()
    {
        Hub::Options options;
        options.most = 1;
        Server server(options);

        server.set("a", "1");

        LiveClient one(server.url());
        LiveClient two(server.url());

        one.start();

        const auto done = [&]
        {
            return one.heard == 1;
        };

        REQUIRE(one.until(done));
        two.start();
        two.run(300ms);
        UPDRAFT_COMPARE(two.heard, 0);
        one.line.reset();

        const auto hasHeardOnce = [&]
        {
            return two.heard == 1;
        };

        REQUIRE(two.until(hasHeardOnce));
    }

    void linesToldTogetherAreSpreadOut()
    {
        Hub::Hooks hooks;
        std::atomic<bool> news{ false };

        hooks.now = [&](const Hub::Who&, const Hello&)
        {
            Hub::Now now;

            if (news)
            {
                now.topics["a"] = "1";
            }

            return std::optional(now);
        };

        auto hub = std::make_unique<Hub>(Hub::Options{}, hooks);

        const auto serveHub = [&](const http::ResponderPtr& s, const http::Request& r)
        {
            hub->serve(s, r, { "test", {}, {}, 0ms, 20ms });
        };

        http::HttpServer server({}, serveHub);
        std::string err;

        REQUIRE_MESSAGE(server.start(&err), err);

        std::vector<std::unique_ptr<LiveClient>> all;

        for (int i = 0; i < 5; ++i)
        {
            all.push_back(std::make_unique<LiveClient>("http://127.0.0.1:" + std::to_string(server.port()) + "/live"));
            all.back()->start();

            const auto done = [&]
            {
                return all.back()->line->up();
            };

            REQUIRE(all.back()->until(done));
        }

        news = true;
        hub->changed("test");

        std::set<int> waits;

        for (auto& c : all)
        {
            const auto done = [&]
            {
                return c->heard == 1;
            };

            REQUIRE(c->until(done));
            waits.insert(c->waits.at(0));
        }

        UPDRAFT_COMPARE(waits.size(), std::size_t(5));
    }

    void messagesAreReadStrictly()
    {
        std::string why;
        const auto news =
            News::parse(R"({"topics":{"machine:ab":"r.1"},"offers":["sse","carrier-pigeon"],"after_ms":40})");

        REQUIRE(news);
        UPDRAFT_COMPARE(news->topics.at("machine:ab"), std::string("r.1"));
        UPDRAFT_COMPARE(news->offers.size(), std::size_t(1));
        UPDRAFT_COMPARE(News::parse(news->dump())->dump(), news->dump());

        for (const char* bad :
             {
                 "", "[]", "{}", R"({"saved":true})", R"({"topics":[]})", R"({"topics":{"a":1}})",
                 R"({"topics":{"a b":"1"}})", R"({"topics":{},"after_ms":-1})", R"({"topics":{},"after_ms":1e9})",
                 R"({"topics":{},"over":""})", R"({"topics":{},"offers":"sse"})"
             })
        {
            REQUIRE_MESSAGE(!News::parse(bad), bad);
        }

        for (const char* bad : { "1", R"({"topics":{"":"1"}})", R"({"transports":{}})", R"({"topics":{"a":"\n"}})" })
        {
            REQUIRE_MESSAGE(!Hello::parse(bad), bad);
        }

        EventReader reader;
        std::vector<std::string> events;

        for (const char ch : std::string(":beat\n\ndata: one\r\n\r\nid: 4\ndata:two\ndata: 2\n\n\n"))
        {
            REQUIRE(reader.feed(std::string_view(&ch, 1), &events));
        }

        UPDRAFT_COMPARE(events.size(), std::size_t(2));
        UPDRAFT_COMPARE(events[0], std::string("one"));
        UPDRAFT_COMPARE(events[1], std::string("two\n2"));
        REQUIRE(!EventReader().feed(std::string(100000, 'x'), &events));
    }

    // Whatever comes: refused, or read to something that writes and reads back the same.
    void bentMessagesAreRefusedOrSound()
    {
        test::Random rng(0x11FE);
        const std::string news =
            R"({"after_ms":40,"offers":["websocket","sse"],"over":"replaced","topics":{"commands":"r1.7","machine:ab":""}})";
        const std::string hello = R"({"after":3,"machine":"aaaa","topics":{"commands":"r1.7"},"transports":["poll"]})";
        const std::string parcel = R"({"ack":2,"from":7,"m":["aGVsbG8=","AAEC"],"over":"peer-gone"})";

        UPDRAFT_COMPARE(Parcel::parse(parcel)->dump(), parcel);

        for (const char* bad :
             {
                 "{}", "[]", R"({"from":-1})", R"({"from":0.5})", R"({"from":1e17})", R"({"ack":0,"m":"aGk="})",
                 R"({"ack":0,"m":[""]})", R"({"ack":0,"m":["*"]})", R"({"ack":0,"over":"A"})"
             })
        {
            REQUIRE_MESSAGE(!Parcel::parse(bad), bad);
        }

        for (int i = 0; i < 20000; ++i)
        {
            std::string text = i % 2 ? news : hello;

            for (std::uint32_t k = 0; k <= rng.bounded(3u); ++k)
            {
                text[rng.bounded(std::uint32_t(text.size()))] = char(rng.bounded(256u));
            }

            if (const auto parsedNews = News::parse(text))
            {
                UPDRAFT_COMPARE(News::parse(parsedNews->dump())->dump(), parsedNews->dump());
            }

            if (const auto parsedHello = Hello::parse(text))
            {
                UPDRAFT_COMPARE(Hello::parse(parsedHello->dump())->dump(), parsedHello->dump());
            }

            std::string otherParcel = parcel;

            for (std::uint32_t k = 0; k <= rng.bounded(3u); ++k)
            {
                otherParcel[rng.bounded(std::uint32_t(otherParcel.size()))] = char(rng.bounded(256u));
            }

            if (const auto one = Parcel::parse(otherParcel))
            {
                UPDRAFT_COMPARE(Parcel::parse(one->dump())->dump(), one->dump());
            }

            EventReader reader;
            std::vector<std::string> events;

            reader.feed("data: " + text + "\n\n", &events);
        }
    }
};

UPDRAFT_DATA_CASE(TstLive, tellsWhatChanged)
UPDRAFT_DATA_CASE(TstLive, catchesUpAfterARestart)
UPDRAFT_DATA_CASE(TstLive, closesALineThatMayNotGoOn)
UPDRAFT_DATA_CASE(TstLive, isRefusedWithoutTheToken)
UPDRAFT_DATA_CASE(TstLive, theNewestOfAKeyStays)
UPDRAFT_DATA_CASE(TstLive, stopsWithLinesOpen)
UPDRAFT_DATA_CASE(TstLive, manyChangesAreOneMessage)
UPDRAFT_CASE(TstLive, fallsBackAndComesBack)
UPDRAFT_CASE(TstLive, aServerMayOfferFewer)
UPDRAFT_CASE(TstLive, aServerMayComeBackWithAnother)
UPDRAFT_CASE(TstLive, holdsAPollAndKeepsAStreamAlive)
UPDRAFT_CASE(TstLive, aFailingServerIsAskedLessAndLess)
UPDRAFT_CASE(TstLive, onlySoManyLines)
UPDRAFT_CASE(TstLive, linesToldTogetherAreSpreadOut)
UPDRAFT_CASE(TstLive, messagesAreReadStrictly)
UPDRAFT_CASE(TstLive, bentMessagesAreRefusedOrSound)
