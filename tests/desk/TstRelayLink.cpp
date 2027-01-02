// Both ends of the relay (desk_net::RelayLink, desk_relay::Relay) over a WebSocket, server-sent events and long
// polling: which one is taken, through networks that spoil some of them, and that every message arrives once and in
// order on each.
#include "support/BadProxy.h"
#include "support/Rows.h"
#include "support/TcpSocket.h"
#include "support/Test.h"
#include "support/Wait.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Sha256.h"
#include "updraft/base/Time.h"
#include "updraft/desk_net/RelayLink.h"
#include "updraft/desk_relay/RelayServer.h"
#include "updraft/fleet/DesktopGrant.h"
#include "updraft/fleet/RelayTicket.h"
#include "updraft/live/Parcel.h"
#include "updraft/live/Transports.h"
#include "updraft/model/LineProof.h"
#include "updraft/ws_client/Client.h"

#include <atomic>

using namespace updraft;
using namespace std::chrono_literals;
using desk_net::RelayLink;
using desk_relay::RelayServer;
using live::Transport;
using test::BadProxy;

class TstRelayLink
{
    // One end, and what it heard.
    struct End
    {
        std::unique_ptr<RelayLink> link;
        mutable std::mutex lock;
        std::vector<std::string> got;
        std::string over;
        int opened = 0;
        bool echo = false;

        std::string word() const
        {
            const std::lock_guard guard(lock);

            return over;
        }

        std::size_t count() const
        {
            const std::lock_guard guard(lock);

            return got.size();
        }

        int opens() const
        {
            const std::lock_guard guard(lock);

            return opened;
        }

        void open()
        {
            sealed::Link::Events events;

            events.opened = [this]
            {
                const std::lock_guard guard(lock);

                ++opened;
            };

            events.received = [this](std::string m)
            {
                if (echo)
                {
                    link->send("re:" + m);
                }

                const std::lock_guard guard(lock);

                got.push_back(std::move(m));
            };

            events.closed = [this](const std::string& why)
            {
                const std::lock_guard guard(lock);

                over = why;
            };

            link->open(std::move(events));
        }
    };

    struct Lab
    {
        std::string session = fleet::DesktopGrant::newSession();
        std::unique_ptr<RelayServer> relay;
        std::unique_ptr<BadProxy> proxy;
        End agent;
        End viewer;

        explicit Lab(RelayServer::Options o = {})
        {
            o.agentKey = "report";
            o.viewerKey = "viewer";
            relay = std::make_unique<RelayServer>(o);

            std::string why;

            REQUIRE_MESSAGE(relay->start(&why), why);
            REQUIRE(relay->allow(session, base::Time::now() + 5min));
            proxy = std::make_unique<BadProxy>(relay->port());
        }

        ~Lab()
        {
            agent.link.reset();
            viewer.link.reset();
        }

        RelayLink::Options options(bool isAgent, std::vector<Transport> via, bool proxied) const
        {
            RelayLink::Options currentOptions;
            currentOptions.url = "ws://127.0.0.1:" + std::to_string(proxied ? proxy->port() : relay->port());
            currentOptions.session = session;
            currentOptions.role = isAgent ? RelayLink::Role::Agent : RelayLink::Role::Viewer;
            currentOptions.ticket =
                isAgent ? fleet::RelayTicket::agent("report", session) : fleet::RelayTicket::viewer("viewer", session);
            currentOptions.transports = std::move(via);
            currentOptions.greeting = 700ms;

            return currentOptions;
        }

        void start(End& e, std::vector<Transport> via = {}, bool proxied = true)
        {
            e.link = std::make_unique<RelayLink>(options(&e == &agent, std::move(via), proxied));
            e.open();
        }
    };

    static std::string message(int n)
    {
        return std::to_string(n) + ":" + std::string(std::size_t((n * 7919) % 5000), char('a' + n % 26));
    }

    // `count` messages to the echoing other end and back, some at once and some apart.
    static void exchange(End& from, End& to, int count)
    {
        to.echo = true;

        for (int n = 0; n < count; ++n)
        {
            from.link->send(message(n));

            if (n % 10 == 0)
            {
                std::this_thread::sleep_for(5ms);
            }
        }

        const auto done = [&]
        {
            return int(from.count()) >= count;
        };

        const bool all = test::Wait::until(done, 20000);

        REQUIRE_MESSAGE(all, from.count(), " of ", count, " ", from.word(), " ", to.word());
        std::this_thread::sleep_for(100ms);

        const std::scoped_lock guard(from.lock, to.lock);

        UPDRAFT_COMPARE(int(to.got.size()), count);
        UPDRAFT_COMPARE(int(from.got.size()), count);

        for (int n = 0; n < count; ++n)
        {
            REQUIRE(to.got[std::size_t(n)] == message(n));
            REQUIRE(from.got[std::size_t(n)] == "re:" + message(n));
        }

        UPDRAFT_COMPARE(from.opened, 1);
        UPDRAFT_COMPARE(to.opened, 1);
    }

public:
    void packedParcels()
    {
        live::Parcel parcel;
        parcel.from = 7;
        parcel.ack = 300;
        parcel.over = "bye";
        parcel.messages = { "", std::string(70000, 'x'), std::string("\0\xff", 2) };

        const std::string bytes = parcel.pack();
        const auto same = live::Parcel::unpack(bytes);

        REQUIRE((same && same->from == 7 && same->ack == 300 && same->over == "bye" && same->carries));
        REQUIRE(same->messages == parcel.messages);

        // Cut anywhere it is none, but between two messages: those are counted elsewhere.
        for (std::size_t n = 0; n < bytes.size(); n += n < 40 ? 1 : 997)
        {
            const auto cut = live::Parcel::unpack(std::string_view(bytes).substr(0, n));

            REQUIRE((!cut || cut->messages.size() < parcel.messages.size()));
        }

        std::string large = bytes;
        large[20] = char(0xff); // the length of the first message

        CHECK_FALSE(live::Parcel::unpack(large));
        large = bytes;
        large[0] = 1; // a number no JSON can hold
        CHECK_FALSE(live::Parcel::unpack(large));
    }

    void aLineProvesItself()
    {
        using End = LineProof::End;
        using Got = LineProof::Got;
        const std::string shared(32, 's');
        LineProof machine(shared, "opening 1", End::Machine);
        LineProof server(shared, "opening 1", End::Server);

        const std::string frame = machine.message("hello");

        REQUIRE(server.take(frame) == Got::Message);
        UPDRAFT_COMPARE(std::string(LineProof::within(frame)), std::string("hello"));

        const std::string first = machine.proof();

        REQUIRE(server.take(first) == Got::Proof);
        REQUIRE(server.take(machine.proof()) == Got::Proof);
        REQUIRE(machine.take(server.proof()) == Got::Proof);

        // The same one again, one of its own sent back, and one of another line.
        REQUIRE(LineProof(server).take(first) == Got::Wrong);
        REQUIRE(LineProof(machine).take(LineProof(machine).proof()) == Got::Wrong);
        REQUIRE(LineProof(shared, "opening 2", End::Server).take(first) == Got::Wrong);
        REQUIRE(LineProof(std::string(32, 't'), "opening 1", End::Server).take(first) == Got::Wrong);

        // A message that got lost on the way, and one that somebody else put in.
        LineProof behind = server;
        LineProof ahead = server;
        LineProof sender = machine;
        const std::string lost = sender.message("two");
        const std::string proof = sender.proof();

        REQUIRE(behind.take(proof) == Got::Wrong);
        REQUIRE((ahead.take(lost) == Got::Message && ahead.take("mextra") == Got::Message));
        REQUIRE(ahead.take(proof) == Got::Wrong);
        REQUIRE((server.take("") == Got::Wrong && server.take("x") == Got::Wrong && server.take("p") == Got::Wrong));
    }

    void everyPairOfTransports_data()
    {
        test::Rows::column("machine");
        test::Rows::column("console");

        for (const auto a : live::Transports::all())
        {
            for (const auto b : live::Transports::all())
            {
                test::Rows::newRow(
                    (std::string(live::Transports::name(a)) + " and " + live::Transports::name(b)).c_str())
                    << int(a) << int(b);
            }
        }
    }

    void everyPairOfTransports()
    {
        UPDRAFT_FETCH(int, machine);
        UPDRAFT_FETCH(int, console);

        Lab lab;

        lab.start(lab.agent, { Transport(machine) });
        lab.start(lab.viewer, { Transport(console) });
        exchange(lab.viewer, lab.agent, 200);
        REQUIRE(lab.agent.link->transport() == Transport(machine));
        REQUIRE(lab.viewer.link->transport() == Transport(console));

        // what was said last before one side leaves still arrives, and then the end
        lab.agent.echo = false;

        for (int n = 0; n < 40; ++n)
        {
            lab.agent.link->send("last " + std::to_string(n));
        }

        lab.agent.link->close();

        const auto done = [&]
        {
            return !lab.viewer.word().empty();
        };

        REQUIRE(test::Wait::until(done, 5000));
        UPDRAFT_COMPARE(lab.viewer.word(), std::string("disconnected"));
        UPDRAFT_COMPARE(lab.viewer.count(), std::size_t(240));
        UPDRAFT_COMPARE(lab.viewer.got.back(), std::string("last 39"));

        const auto hasNoSession = [&]
        {
            return lab.relay->sessions() == 0;
        };

        REQUIRE(test::Wait::until(hasNoSession, 3000));
    }

    // As a program that prints line by line makes them: far more messages than one request may carry, and few bytes.
    void aFloodOfTinyMessages_data() { everyPairOfTransports_data(); }

    void aFloodOfTinyMessages()
    {
        UPDRAFT_FETCH(int, machine);
        UPDRAFT_FETCH(int, console);

        Lab lab;

        lab.start(lab.agent, { Transport(machine) });
        lab.start(lab.viewer, { Transport(console) });

        constexpr std::size_t count = 3 * live::Parcel::kMaxMessages;

        for (std::size_t n = 0; n < count; ++n)
        {
            lab.agent.link->send(std::to_string(n));
        }

        const auto done = [&]
        {
            return lab.viewer.count() >= count;
        };

        REQUIRE_MESSAGE(test::Wait::until(done, 15000), lab.viewer.count(), " ", lab.viewer.word());

        const std::lock_guard guard(lab.viewer.lock);

        for (std::size_t n = 0; n < count; ++n)
        {
            REQUIRE(lab.viewer.got[n] == std::to_string(n));
        }
    }

    void stepsDownToWhatTheNetworkLetsThrough_data()
    {
        test::Rows::column("mode");
        test::Rows::column("ends");
        test::Rows::newRow("no upgrades") << int(BadProxy::Mode::RefuseUpgrades) << int(Transport::Events);
        test::Rows::newRow("accepted and silent") << int(BadProxy::Mode::SwallowUpgrades) << int(Transport::Events);
        test::Rows::newRow("events held back too") << int(BadProxy::Mode::HoldEvents) << int(Transport::Poll);
    }

    // The other side is there first and has spoken: nothing it said is lost with the attempts that led nowhere.
    void stepsDownToWhatTheNetworkLetsThrough()
    {
        UPDRAFT_FETCH(int, mode);
        UPDRAFT_FETCH(int, ends);

        Lab lab;
        lab.proxy->mode = BadProxy::Mode(mode);

        lab.start(lab.viewer, {}, false);

        for (int n = 0; n < 20; ++n)
        {
            lab.viewer.link->send(message(n));
        }

        lab.start(lab.agent);

        const auto done = [&]
        {
            return lab.agent.count() == 20;
        };

        REQUIRE(test::Wait::until(done, 8000));

        for (int n = 0; n < 20; ++n)
        {
            REQUIRE(lab.agent.got[std::size_t(n)] == message(n));
        }

        REQUIRE(lab.agent.link->transport() == Transport(ends));
        UPDRAFT_COMPARE(lab.agent.opens(), 1);
        REQUIRE(lab.viewer.link->transport() == Transport::WebSocket);

        // the next session does not try again what did not work a moment ago
        const int before = lab.proxy->upgrades;
        End again;
        const std::string next = lab.session = fleet::DesktopGrant::newSession();

        REQUIRE(lab.relay->allow(next, base::Time::now() + 1min));
        again.link = std::make_unique<RelayLink>(lab.options(true, {}, true));
        again.open();

        const auto hasOpened = [&]
        {
            return again.opens() == 1;
        };

        REQUIRE(test::Wait::until(hasOpened, 3000));
        UPDRAFT_COMPARE(int(lab.proxy->upgrades), before);
    }

    void lostAnswersAreAskedForAgain_data()
    {
        test::Rows::column("mode");
        test::Rows::column("via");
        test::Rows::newRow("long polling, answers lost") << int(BadProxy::Mode::LoseAnswers) << int(Transport::Poll);
        test::Rows::newRow("events, answers lost") << int(BadProxy::Mode::LoseAnswers) << int(Transport::Events);
        test::Rows::newRow("events, streams cut") << int(BadProxy::Mode::CutStreams) << int(Transport::Events);
    }

    void lostAnswersAreAskedForAgain()
    {
        UPDRAFT_FETCH(int, mode);
        UPDRAFT_FETCH(int, via);

        const bool cuts = BadProxy::Mode(mode) == BadProxy::Mode::CutStreams;
        Lab lab;

        if (cuts)
        {
            lab.proxy->mode = BadProxy::Mode(mode);
        }

        lab.start(lab.agent, { Transport(via) });
        lab.start(lab.viewer, { Transport(via) });

        const auto done = [&]
        {
            return lab.agent.opens() && lab.viewer.opens();
        };

        REQUIRE(test::Wait::until(done, 5000));
        lab.proxy->mode = BadProxy::Mode(mode);
        exchange(lab.viewer, lab.agent, cuts ? 1000 : 150);

        const int spoiled = cuts ? lab.proxy->streams - 2 : int(lab.proxy->lost);

        REQUIRE_MESSAGE(spoiled >= 2, spoiled);
    }

    void aServerMayOfferFewer()
    {
        RelayServer::Options options;
        options.offers = { Transport::Poll };
        Lab lab(options);

        lab.start(lab.agent);
        lab.start(lab.viewer);
        exchange(lab.agent, lab.viewer, 50);
        REQUIRE(lab.agent.link->transport() == Transport::Poll);
    }

    // Requests have no connection whose end would tell.
    void aSideThatFallsSilentIsGone()
    {
        RelayServer::Options options;
        options.silence = 2s;
        Lab lab(options);

        lab.start(lab.agent, { Transport::Poll });
        lab.start(lab.viewer, {}, false);
        exchange(lab.viewer, lab.agent, 5);
        lab.proxy->mode = BadProxy::Mode::Dead;

        const auto done = [&]
        {
            return !lab.viewer.word().empty();
        };

        REQUIRE(test::Wait::until(done, 6000));
        UPDRAFT_COMPARE(lab.viewer.word(), std::string("disconnected"));
    }

    void refusalsAreFinalOnEveryTransport()
    {
        const auto tried = [](RelayLink::Options o)
        {
            End end;
            end.link = std::make_unique<RelayLink>(std::move(o));

            end.open();

            const auto done = [&]
            {
                return end.opens() || !end.word().empty();
            };

            REQUIRE(test::Wait::until(done, 8000));
            return end.opens() ? std::string("opened") : end.word();
        };

        for (const auto t : live::Transports::all())
        {
            Lab lab;

            lab.start(lab.viewer, {}, false);

            const auto done = [&]
            {
                return lab.viewer.opens() == 1;
            };

            REQUIRE(test::Wait::until(done));
            UPDRAFT_COMPARE(tried(lab.options(false, { t }, false)), std::string("taken"));

            auto wrong = lab.options(true, { t }, false);
            wrong.ticket = "guessed";

            UPDRAFT_COMPARE(tried(wrong), std::string("refused"));

            auto unknown = lab.options(true, { t }, false);
            unknown.session = fleet::DesktopGrant::newSession();
            unknown.ticket = fleet::RelayTicket::agent("report", unknown.session);

            UPDRAFT_COMPARE(tried(unknown), std::string("refused"));
        }
    }

    // A server is updated before all of its agents are.
    void anOlderAgentIsUnderstood()
    {
        Lab lab;
        ws::Client::Options old; // it does not say which client it is
        old.url = "ws://127.0.0.1:" + std::to_string(lab.relay->port()) + "/v1/desk/" + lab.session + "/agent";
        old.bearer = fleet::RelayTicket::agent("report", lab.session);
        old.binary = true;
        ws::Client agent(old);
        std::mutex lock;
        std::vector<std::string> got;

        const auto keepMessage = [&](std::string m)
        {
            const std::lock_guard guard(lock);

            got.push_back(std::move(m));
        };

        agent.open({ {}, keepMessage, {} });
        lab.start(lab.viewer, {}, false);
        lab.viewer.link->send("hello");

        const auto done = [&]
        {
            const std::lock_guard guard(lock);

            return !got.empty();
        };

        REQUIRE(test::Wait::until(done));
        UPDRAFT_COMPARE(got.at(0), std::string("hello")); // and no empty first word
        agent.send("hello yourself");

        const auto hasMessage = [&]
        {
            return lab.viewer.count() == 1;
        };

        REQUIRE(test::Wait::until(hasMessage));
        agent.close();
    }

    // A client that spoke before the other side came, and went: the next one gets its place.
    void aPlaceIsFreeWhenItsClientIsGone()
    {
        Lab lab;
        ws::Client::Options options;
        options.url = "ws://127.0.0.1:" + std::to_string(lab.relay->port()) + "/v1/desk/" + lab.session + "/viewer";
        options.bearer = fleet::RelayTicket::viewer("viewer", lab.session);
        options.binary = true;
        std::atomic<bool> open{ false };
        ws::Client gone(options);

        const auto onOpen = [&]
        {
            open = true;
        };

        gone.open({ onOpen, {}, {} });

        const auto done = [&]
        {
            return open.load();
        };

        REQUIRE(test::Wait::until(done));

        for (int n = 0; n < 3; ++n)
        {
            gone.send("anybody there?");
        }

        std::this_thread::sleep_for(200ms);
        gone.close();

        const auto joins = [&]
        {
            End end;
            end.link = std::make_unique<RelayLink>(lab.options(false, {}, false));

            end.open();

            const auto hasOpenedOrEnded = [&]
            {
                return end.opens() || !end.word().empty();
            };

            REQUIRE(test::Wait::until(hasOpenedOrEnded, 8000));
            return end.opens() == 1;
        };

        REQUIRE(test::Wait::until(joins, 12000));
    }

    // A request that was on its way when its client said goodbye must not take the place again.
    void aLateRequestDoesNotComeBackAfterTheGoodbye()
    {
        Lab lab;
        const std::string link(32, 'a');

        const auto post = [&](const char* body)
        {
            test::TcpSocket socket;

            socket.connectToHost(std::string("127.0.0.1"), lab.relay->port());
            REQUIRE(socket.waitForConnected());
            socket.write("POST /v1/desk/" + lab.session + "/viewer HTTP/1.1\r\nHost: h\r\nAuthorization: Bearer " +
                         fleet::RelayTicket::viewer("viewer", lab.session) + "\r\nX-Updraft-Link: " + link +
                         "\r\nContent-Length: " + std::to_string(std::string(body).size()) + "\r\n\r\n" + body);

            std::string got;

            while (got.find("\r\n\r\n") == std::string::npos && socket.waitForReadyRead(3000))
            {
                got += socket.readAll();
            }

            return got.substr(0, 12);
        };

        UPDRAFT_COMPARE(post(R"({"from":0,"ack":0})"), std::string("HTTP/1.1 200"));
        UPDRAFT_COMPARE(post(R"({"from":0,"ack":0,"m":[],"over":"bye"})"), std::string("HTTP/1.1 200"));
        UPDRAFT_COMPARE(post(R"({"from":0,"ack":0})"), std::string("HTTP/1.1 404"));
        lab.start(lab.viewer, {}, false);

        const auto done = [&]
        {
            return lab.viewer.opens() || !lab.viewer.word().empty();
        };

        REQUIRE(test::Wait::until(done, 8000));
        REQUIRE_MESSAGE(lab.viewer.opens() == 1, lab.viewer.word());
    }

    void closingIsQuickAtAnyMoment()
    {
        for (const auto t : live::Transports::all())
        {
            for (const int ms : { 0, 5, 40 })
            {
                Lab lab;

                if (ms == 5)
                {
                    lab.proxy->mode = BadProxy::Mode::HoldEvents;
                }

                lab.start(lab.agent, { t });
                lab.agent.link->send(std::string(300000, 'x')); // for nobody
                std::this_thread::sleep_for(std::chrono::milliseconds(ms));

                const auto began = std::chrono::steady_clock::now();

                lab.agent.link.reset();

                const auto took =
                    std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - began)
                        .count();

                REQUIRE_MESSAGE(took < 2500, live::Transports::name(t), " ", ms, ": ", took);
            }
        }
    }
};

UPDRAFT_CASE(TstRelayLink, packedParcels)
UPDRAFT_CASE(TstRelayLink, aLineProvesItself)
UPDRAFT_DATA_CASE(TstRelayLink, everyPairOfTransports)
UPDRAFT_DATA_CASE(TstRelayLink, aFloodOfTinyMessages)
UPDRAFT_DATA_CASE(TstRelayLink, stepsDownToWhatTheNetworkLetsThrough)
UPDRAFT_DATA_CASE(TstRelayLink, lostAnswersAreAskedForAgain)
UPDRAFT_CASE(TstRelayLink, aServerMayOfferFewer)
UPDRAFT_CASE(TstRelayLink, aSideThatFallsSilentIsGone)
UPDRAFT_CASE(TstRelayLink, refusalsAreFinalOnEveryTransport)
UPDRAFT_CASE(TstRelayLink, anOlderAgentIsUnderstood)
UPDRAFT_CASE(TstRelayLink, aPlaceIsFreeWhenItsClientIsGone)
UPDRAFT_CASE(TstRelayLink, aLateRequestDoesNotComeBackAfterTheGoodbye)
UPDRAFT_CASE(TstRelayLink, closingIsQuickAtAnyMoment)
