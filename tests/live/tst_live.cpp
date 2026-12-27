// The live channel, both ends together: the same promises on each of the three transports, then what differs: how a client
// finds the one that works, and what it does with a server that fails, refuses or never says a word.
#include "Utility.h"
#include "Test.h"
#include "updraft/io/EventLoop.h"
#include "updraft/io_curl/CurlHttpClient.h"
#include "updraft/live/Line.h"
#include "updraft/live/Parcel.h"
#include "updraft/live_server/Hub.h"

#include <atomic>
#include <mutex>
#include <set>

using namespace updraft;
using namespace updraft::live;
using namespace std::chrono_literals;
using base::Json;

namespace
{

// A server whose topics' versions the test sets.
class Server
{
public:
    explicit Server(Hub::Options o = {}, std::uint16_t port = 0)
        : m_options(std::move(o))
    {
        start(port);
    }

    ~Server() { stop(); }

    void start(std::uint16_t port = 0)
    {
        Hub::Hooks h;
        h.now = [this](const Hub::Who&, const Hello& hello) -> std::optional<Hub::Now>
        {
            const std::lock_guard l(m_lock);

            if (!m_allowed)
            {
                return std::nullopt;
            }

            Hub::Now n;
            n.key = hello.fields["machine"].asString();

            for (const auto& [topic, version] : hello.topics)
            {
                if (m_versions.contains(topic))
                {
                    n.topics[topic] = m_versions[topic];
                }
            }

            return n;
        };

        hub = std::make_unique<Hub>(m_options, std::move(h));
        http::HttpServer::Options o;
        o.port = port;
        m_http = std::make_unique<http::HttpServer>(o,
                                                    [this](const http::ResponderPtr& s, const http::Request& r)
                                                    {
                                                        handle(s, r);
                                                    });
        std::string err;
        REQUIRE_MESSAGE(m_http->start(&err), err);
    }

    void stop()
    {
        m_http.reset();
        hub.reset();
    }

    std::uint16_t port() const { return m_http->port(); }

    std::string url() const { return "http://127.0.0.1:" + std::to_string(port()) + "/live"; }

    void set(const std::string& topic, const std::string& version)
    {
        {
            const std::lock_guard l(m_lock);
            m_versions[topic] = version;
        }

        if (hub)
        {
            hub->changed("test",
                         [&](const Hello& h)
                         {
                             return h.topics.contains(topic);
                         });
        }
    }

    void offer(std::vector<Transport> t) { m_options.offers = std::move(t); } // from the next start on

    void allow(bool on)
    {
        {
            const std::lock_guard l(m_lock);
            m_allowed = on;
        }

        hub->changed("test");
    }

    std::unique_ptr<Hub> hub;
    std::atomic<int> refuseSockets{ 0 }, status{ 0 }, asked{ 0 }; // refuseSockets: the status they get
    std::atomic<bool> mute{ false };                              // a proxy that keeps what a stream says to itself
    std::chrono::milliseconds apart{ 0 };

private:
    void handle(const http::ResponderPtr& s, const http::Request& r)
    {
        ++asked;

        if (status)
        {
            return s->send(status, "no");
        }

        if (!http::HttpServer::bearerMatches(r, "tok"))
        {
            return s->send(401, "no");
        }

        if (refuseSockets && http::Responder::isUpgrade(r))
        {
            return s->send(refuseSockets, "no");
        }

        if (mute && r.header("accept") == "text/event-stream")
        {
            m_muted.push_back(s->stream(200, { { "Content-Type", "text/event-stream" } }));
            return;
        }

        hub->serve(s, r, { "test", {}, {}, apart, {} });
    }

    Hub::Options m_options;
    std::mutex m_lock;
    Topics m_versions;
    bool m_allowed = true;
    std::vector<std::shared_ptr<http::Stream>> m_muted;
    std::unique_ptr<http::HttpServer> m_http;
};

class Client
{
public:
    explicit Client(const std::string& url, std::vector<Transport> transports = Transports::all(),
                    std::string token = "tok", std::string machine = {})
    {
        options.url = url;
        options.token = std::move(token);
        options.transports = std::move(transports);
        options.greeting = 500ms;
        options.retry = 30ms;
        options.longestRetry = 200ms;
        options.healthy = 100ms;
        about = std::move(machine);
    }

    ~Client() { line.reset(); }

    void start(std::vector<std::string> topics = { "a", "b" })
    {
        Line::Hooks h;
        h.about = [this]
        {
            Json::Object o;

            if (!about.empty())
            {
                o["machine"] = about;
            }

            return o;
        };

        h.news = [this](const Topics& t, Line::Ms after)
        {
            for (const auto& [topic, version] : t)
            {
                got[topic] = version;
                ++heard;
            }

            waits.push_back(int(after.count()));
        };

        h.changed = [this](bool up)
        {
            if (!up)
            {
                ++breaks;
            }
        };

        h.refused = [this](int s)
        {
            refused = s;
        };

        line = std::make_unique<Line>(loop, http, options, std::move(h));
        line->watch(topics);
        line->start();
    }

    bool until(const std::function<bool()>& f, std::chrono::milliseconds most = 6s)
    {
        const auto end = std::chrono::steady_clock::now() + most;
        while (!f() && std::chrono::steady_clock::now() < end)
        {
            run(5ms);
        }

        return f();
    }

    void run(std::chrono::milliseconds time)
    {
        loop.after(time,
                   [this]
                   {
                       loop.stop();
                   });
        loop.run();
    }

    io::EventLoop loop;
    io::CurlHttpClient http{ loop };
    Line::Options options;
    std::string about;
    Topics got;
    std::vector<int> waits;
    int heard = 0, breaks = 0, refused = 0;
    std::unique_ptr<Line> line;
};

} // namespace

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
        Client c(s.url(), { only() });
        c.start();
        REQUIRE(c.until(
            [&]
            {
                return c.got["a"] == "1";
            })); // there before it came
        REQUIRE(!c.got.contains("b"));
        c.run(200ms);
        UPDRAFT_COMPARE(c.heard, 1); // and said once
        REQUIRE(c.line->transport() == only());
        const auto began = std::chrono::steady_clock::now();
        s.set("b", "7");
        REQUIRE(c.until(
            [&]
            {
                return c.got["b"] == "7";
            }));
        REQUIRE(std::chrono::steady_clock::now() - began < 1s);
        s.set("nobody", "1");
        c.line->watch({ "b", "c" });
        s.set("a", "2"); // no longer watched
        s.set("c", "1");
        REQUIRE(c.until(
            [&]
            {
                return c.got["c"] == "1";
            }));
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
        Client c(s.url(), { only() });
        c.start();
        REQUIRE(c.until(
            [&]
            {
                return c.got["a"] == "1";
            }));
        const auto port = s.port();
        s.stop();
        c.run(150ms);
        s.set("b", "2");
        s.start(port);
        REQUIRE(c.until(
            [&]
            {
                return c.got["b"] == "2";
            }));
        UPDRAFT_COMPARE(c.heard, 2);
        REQUIRE(c.line->up());
    }

    void closesALineThatMayNotGoOn()
    {
        Server s;
        s.set("a", "1");
        Client c(s.url(), { only() });
        c.start();
        REQUIRE(c.until(
            [&]
            {
                return c.heard == 1;
            }));
        s.allow(false);
        s.set("a", "2");
        c.run(300ms);
        UPDRAFT_COMPARE(c.heard, 1);
        s.allow(true);
        REQUIRE(c.until(
            [&]
            {
                return c.got["a"] == "2";
            }));
    }

    void isRefusedWithoutTheToken()
    {
        Server s;
        s.set("a", "1");
        Client c(s.url(), Transports::all(), "wrong");
        c.options.transports = { only(), Transport::Poll };
        c.start();
        REQUIRE(c.until(
            [&]
            {
                return c.refused != 0;
            }));
        UPDRAFT_COMPARE(c.refused, 401);
        c.run(400ms);
        REQUIRE_MESSAGE(s.asked <= 9, s.asked.load()); // slower and slower, and no other transport is tried for it
        UPDRAFT_COMPARE(c.heard, 0);
    }

    void theNewestOfAKeyStays()
    {
        Server s;
        Client one(s.url(), { only() }, "tok", "m"), two(s.url(), { only() }, "tok", "m");
        one.options.retry = 1s;
        one.start();
        REQUIRE(one.until(
            [&]
            {
                return s.hub->transportOf("test", "m") == only();
            }));
        two.start();
        two.run(200ms);
        one.run(200ms);
        UPDRAFT_COMPARE(s.hub->count("test"), std::size_t(1));
        s.set("a", "1");
        REQUIRE(two.until(
            [&]
            {
                return two.heard == 1;
            }));
        one.run(200ms);
        UPDRAFT_COMPARE(one.heard, 0); // it waits long before it comes back
    }

    void stopsWithLinesOpen()
    {
        auto s = std::make_unique<Server>();
        Client c(s->url(), { only() });
        c.start();
        REQUIRE(c.until(
            [&]
            {
                return s->hub->count("test") == 1;
            }));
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
        Client c(s.url(), { only() });
        c.start();
        REQUIRE(c.until(
            [&]
            {
                return c.heard == 1;
            }));

        for (int i = 1; i <= 200; ++i)
        {
            s.set("a", std::to_string(i));
        }

        REQUIRE(c.until(
            [&]
            {
                return c.got["a"] == "200";
            }));
        REQUIRE_MESSAGE(c.heard <= 4, c.heard);
    }

    // The best one that works is used, and tried again later when it did not.
    void fallsBackAndComesBack()
    {
        Server s;
        s.set("a", "1");
        s.refuseSockets = 400; // a proxy that knows no WebSockets
        Client c(s.url());
        c.options.better = 700ms;
        c.start();
        REQUIRE(c.until(
            [&]
            {
                return c.heard == 1;
            }));
        REQUIRE(c.line->transport() == Transport::Events);
        s.mute = true; // and one that holds streams back
        Client d(s.url());
        d.start();
        REQUIRE(d.until(
            [&]
            {
                return d.heard == 1;
            }));
        REQUIRE(d.line->transport() == Transport::Poll);
        s.refuseSockets = 0;
        REQUIRE(c.until(
            [&]
            {
                return c.line->transport() == Transport::WebSocket;
            }));
        UPDRAFT_COMPARE(c.heard, 1);
        s.set("a", "2");
        REQUIRE(c.until(
            [&]
            {
                return c.heard == 2;
            }));
    }

    void aServerMayOfferFewer()
    {
        Hub::Options o;
        o.offers = { Transport::Poll };
        Server s(o);
        s.set("a", "1");
        Client c(s.url());
        c.start();
        REQUIRE(c.until(
            [&]
            {
                return c.heard == 1;
            }));
        REQUIRE(c.line->transport() == Transport::Poll);
    }

    // A server that is set up anew may offer another transport than the one the client knew it by.
    void aServerMayComeBackWithAnother()
    {
        Hub::Options o;
        o.offers = { Transport::Events };
        Server s(o);
        s.set("a", "1");
        Client c(s.url());
        c.start();
        REQUIRE(c.until(
            [&]
            {
                return c.heard == 1;
            }));
        REQUIRE(c.line->transport() == Transport::Events);
        const auto port = s.port();
        s.stop();
        c.run(100ms);
        s.offer({ Transport::Poll });
        s.set("a", "2");
        s.start(port);
        REQUIRE(c.until(
            [&]
            {
                return c.got["a"] == "2";
            }));
        REQUIRE(c.line->transport() == Transport::Poll);
    }

    void holdsAPollAndKeepsAStreamAlive()
    {
        Hub::Options o;
        o.hold = 550ms;
        o.beat = 100ms;
        Server s(o);
        Client poll(s.url(), { Transport::Poll }), stream(s.url(), { Transport::Events });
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
        Client c(s.url());
        c.start();
        c.run(1000ms);
        REQUIRE_MESSAGE((s.asked >= 3 && s.asked <= 15), s.asked.load());
        c.line.reset(); // or its next try is counted below
        s.status = 404; // a server from before there was this
        Client old(s.url());
        s.asked = 0;
        old.start();
        REQUIRE(old.until(
            [&]
            {
                return s.asked >= 3;
            }));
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
        Client one(s.url()), two(s.url());
        one.start();
        REQUIRE(one.until(
            [&]
            {
                return one.heard == 1;
            }));
        two.start();
        two.run(300ms);
        UPDRAFT_COMPARE(two.heard, 0);
        one.line.reset();
        REQUIRE(two.until(
            [&]
            {
                return two.heard == 1;
            }));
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
        http::HttpServer server({},
                                [&](const http::ResponderPtr& s, const http::Request& r)
                                {
                                    hub->serve(s, r, { "test", {}, {}, 0ms, 20ms });
                                });
        std::string err;
        REQUIRE_MESSAGE(server.start(&err), err);
        std::vector<std::unique_ptr<Client>> all;

        for (int i = 0; i < 5; ++i)
        {
            all.push_back(std::make_unique<Client>("http://127.0.0.1:" + std::to_string(server.port()) + "/live"));
            all.back()->start();
            REQUIRE(all.back()->until(
                [&]
                {
                    return all.back()->line->up();
                }));
        }

        news = true;
        hub->changed("test");
        std::set<int> waits;

        for (auto& c : all)
        {
            REQUIRE(c->until(
                [&]
                {
                    return c->heard == 1;
                }));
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
