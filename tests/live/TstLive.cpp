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
        Server s;
        s.set("a", "1");
        LiveClient c(s.url(), { only() });
        c.start();
        const auto done = [&]
        {
            return c.got["a"] == "1";
        };

        REQUIRE(c.until(done)); // there before it came
        REQUIRE(!c.got.contains("b"));
        c.run(200ms);
        UPDRAFT_COMPARE(c.heard, 1); // and said once
        REQUIRE(c.line->transport() == only());
        const auto began = std::chrono::steady_clock::now();
        s.set("b", "7");
        const auto hasNewestB = [&]
        {
            return c.got["b"] == "7";
        };

        REQUIRE(c.until(hasNewestB));
        REQUIRE(std::chrono::steady_clock::now() - began < 1s);
        s.set("nobody", "1");
        c.line->watch({ "b", "c" });
        s.set("a", "2"); // no longer watched
        s.set("c", "1");
        const auto hasFirstC = [&]
        {
            return c.got["c"] == "1";
        };

        REQUIRE(c.until(hasFirstC));
        c.run(200ms);
        UPDRAFT_COMPARE(c.got["a"], std::string("1"));
        UPDRAFT_COMPARE(c.heard, 3);
        UPDRAFT_COMPARE(c.breaks, 0);
    }

    // What happened while the server or the line was away is news as soon as it is back, and nothing is said twice.
    void catchesUpAfterARestart()
    {
        Server s;
        s.set("a", "1");
        LiveClient c(s.url(), { only() });
        c.start();
        const auto done = [&]
        {
            return c.got["a"] == "1";
        };

        REQUIRE(c.until(done));
        const auto port = s.port();
        s.stop();
        c.run(150ms);
        s.set("b", "2");
        s.start(port);
        const auto hasSecondB = [&]
        {
            return c.got["b"] == "2";
        };

        REQUIRE(c.until(hasSecondB));
        UPDRAFT_COMPARE(c.heard, 2);
        REQUIRE(c.line->up());
    }

    void closesALineThatMayNotGoOn()
    {
        Server s;
        s.set("a", "1");
        LiveClient c(s.url(), { only() });
        c.start();
        const auto done = [&]
        {
            return c.heard == 1;
        };

        REQUIRE(c.until(done));
        s.allow(false);
        s.set("a", "2");
        c.run(300ms);
        UPDRAFT_COMPARE(c.heard, 1);
        s.allow(true);
        const auto hasSecondA = [&]
        {
            return c.got["a"] == "2";
        };

        REQUIRE(c.until(hasSecondA));
    }

    void isRefusedWithoutTheToken()
    {
        Server s;
        s.set("a", "1");
        LiveClient c(s.url(), Transports::all(), "wrong");
        c.options.transports = { only(), Transport::Poll };
        c.start();
        const auto done = [&]
        {
            return c.refused != 0;
        };

        REQUIRE(c.until(done));
        UPDRAFT_COMPARE(c.refused, 401);
        c.run(400ms);
        REQUIRE_MESSAGE(s.asked <= 9, s.asked.load()); // slower and slower, and no other transport is tried for it
        UPDRAFT_COMPARE(c.heard, 0);
    }

    void theNewestOfAKeyStays()
    {
        Server s;
        LiveClient one(s.url(), { only() }, "tok", "m");
        LiveClient two(s.url(), { only() }, "tok", "m");
        one.options.retry = 1s;
        one.start();
        const auto done = [&]
        {
            return s.hub->transportOf("test", "m") == only();
        };

        REQUIRE(one.until(done));
        two.start();
        two.run(200ms);
        one.run(200ms);
        UPDRAFT_COMPARE(s.hub->count("test"), std::size_t(1));
        s.set("a", "1");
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
        auto s = std::make_unique<Server>();
        LiveClient c(s->url(), { only() });
        c.start();
        const auto done = [&]
        {
            return s->hub->count("test") == 1;
        };

        REQUIRE(c.until(done));
        const auto began = std::chrono::steady_clock::now();
        s.reset();
        REQUIRE(std::chrono::steady_clock::now() - began < 2s);
        c.run(50ms);
        const auto stopping = std::chrono::steady_clock::now();
        c.line.reset();
        REQUIRE(std::chrono::steady_clock::now() - stopping < 500ms);
    }

    void manyChangesAreOneMessage()
    {
        Server s;
        s.apart = 300ms;
        s.set("a", "0");
        LiveClient c(s.url(), { only() });
        c.start();
        const auto done = [&]
        {
            return c.heard == 1;
        };

        REQUIRE(c.until(done));

        for (int i = 1; i <= 200; ++i)
        {
            s.set("a", std::to_string(i));
        }

        const auto hasNewestA = [&]
        {
            return c.got["a"] == "200";
        };

        REQUIRE(c.until(hasNewestA));
        REQUIRE_MESSAGE(c.heard <= 4, c.heard);
    }

    // The best one that works is used, and tried again later when it did not.
    void fallsBackAndComesBack()
    {
        Server s;
        s.set("a", "1");
        s.refuseSockets = 400; // a proxy that knows no WebSockets
        LiveClient c(s.url());
        c.options.better = 700ms;
        c.start();
        const auto done = [&]
        {
            return c.heard == 1;
        };

        REQUIRE(c.until(done));
        REQUIRE(c.line->transport() == Transport::Events);
        s.mute = true; // and one that holds streams back
        LiveClient d(s.url());
        d.start();
        const auto hasHeardOnce = [&]
        {
            return d.heard == 1;
        };

        REQUIRE(d.until(hasHeardOnce));
        REQUIRE(d.line->transport() == Transport::Poll);
        s.refuseSockets = 0;
        const auto isWebSocket = [&]
        {
            return c.line->transport() == Transport::WebSocket;
        };

        REQUIRE(c.until(isWebSocket));
        UPDRAFT_COMPARE(c.heard, 1);
        s.set("a", "2");
        const auto hasHeardTwice = [&]
        {
            return c.heard == 2;
        };

        REQUIRE(c.until(hasHeardTwice));
    }

    void aServerMayOfferFewer()
    {
        Hub::Options o;
        o.offers = { Transport::Poll };
        Server s(o);
        s.set("a", "1");
        LiveClient c(s.url());
        c.start();
        const auto done = [&]
        {
            return c.heard == 1;
        };

        REQUIRE(c.until(done));
        REQUIRE(c.line->transport() == Transport::Poll);
    }

    // A server that is set up anew may offer another transport than the one the client knew it by.
    void aServerMayComeBackWithAnother()
    {
        Hub::Options o;
        o.offers = { Transport::Events };
        Server s(o);
        s.set("a", "1");
        LiveClient c(s.url());
        c.start();
        const auto done = [&]
        {
            return c.heard == 1;
        };

        REQUIRE(c.until(done));
        REQUIRE(c.line->transport() == Transport::Events);
        const auto port = s.port();
        s.stop();
        c.run(100ms);
        s.offer({ Transport::Poll });
        s.set("a", "2");
        s.start(port);
        const auto hasSecondA = [&]
        {
            return c.got["a"] == "2";
        };

        REQUIRE(c.until(hasSecondA));
        REQUIRE(c.line->transport() == Transport::Poll);
    }

    void holdsAPollAndKeepsAStreamAlive()
    {
        Hub::Options o;
        o.hold = 550ms;
        o.beat = 100ms;
        Server s(o);
        LiveClient poll(s.url(), { Transport::Poll });
        LiveClient stream(s.url(), { Transport::Events });
        poll.start();
        poll.run(2000ms);
        REQUIRE_MESSAGE((s.asked >= 3 && s.asked <= 6), s.asked.load());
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
        Server s;
        s.status = 503;
        LiveClient c(s.url());
        c.start();
        c.run(1000ms);
        REQUIRE_MESSAGE((s.asked >= 3 && s.asked <= 15), s.asked.load());
        c.line.reset(); // or its next try is counted below
        s.status = 404; // a server from before there was this
        LiveClient old(s.url());
        s.asked = 0;
        old.start();
        const auto done = [&]
        {
            return s.asked >= 3;
        };

        REQUIRE(old.until(done));
        old.run(500ms);
        UPDRAFT_COMPARE(s.asked.load(), 3); // each once, then not for an hour
        old.options.transports = {};
    }

    void onlySoManyLines()
    {
        Hub::Options o;
        o.most = 1;
        Server s(o);
        s.set("a", "1");
        LiveClient one(s.url());
        LiveClient two(s.url());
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
        Hub::Hooks h;
        std::atomic<bool> news{ false };
        h.now = [&](const Hub::Who&, const Hello&)
        {
            Hub::Now n;

            if (news)
            {
                n.topics["a"] = "1";
            }

            return std::optional(n);
        };

        auto hub = std::make_unique<Hub>(Hub::Options{}, h);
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
        const auto n =
            News::parse(R"({"topics":{"machine:ab":"r.1"},"offers":["sse","carrier-pigeon"],"after_ms":40})");
        REQUIRE(n);
        UPDRAFT_COMPARE(n->topics.at("machine:ab"), std::string("r.1"));
        UPDRAFT_COMPARE(n->offers.size(), std::size_t(1));
        UPDRAFT_COMPARE(News::parse(n->dump())->dump(), n->dump());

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

        EventReader r;
        std::vector<std::string> events;

        for (const char ch : std::string(":beat\n\ndata: one\r\n\r\nid: 4\ndata:two\ndata: 2\n\n\n"))
        {
            REQUIRE(r.feed(std::string_view(&ch, 1), &events));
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
            std::string m = i % 2 ? news : hello;

            for (std::uint32_t k = 0; k <= rng.bounded(3u); ++k)
            {
                m[rng.bounded(std::uint32_t(m.size()))] = char(rng.bounded(256u));
            }

            if (const auto n = News::parse(m))
            {
                UPDRAFT_COMPARE(News::parse(n->dump())->dump(), n->dump());
            }

            if (const auto h = Hello::parse(m))
            {
                UPDRAFT_COMPARE(Hello::parse(h->dump())->dump(), h->dump());
            }

            std::string p = parcel;

            for (std::uint32_t k = 0; k <= rng.bounded(3u); ++k)
            {
                p[rng.bounded(std::uint32_t(p.size()))] = char(rng.bounded(256u));
            }

            if (const auto one = Parcel::parse(p))
            {
                UPDRAFT_COMPARE(Parcel::parse(one->dump())->dump(), one->dump());
            }

            EventReader r;
            std::vector<std::string> events;
            r.feed("data: " + m + "\n\n", &events);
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
