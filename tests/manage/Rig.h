// +--------------------------------------------------------------------------------------------------+
// | File:        Rig.h                                                                               |
// | Description: Both ends of a manage session over a relay in one process, on a made-up machine.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FakeMachine.h"
#include "support/RelayVia.h"
#include "updraft/base/Crypto.h"
#include "updraft/desk_net/RelayLink.h"
#include "updraft/desk_relay/RelayServer.h"
#include "updraft/fleet/ManageGrant.h"
#include "updraft/fleet/RelayTicket.h"
#include "updraft/fleet/SessionProof.h"
#include "updraft/manage/HostSession.h"
#include "updraft/manage/ViewerSession.h"
#include "updraft/model/DocumentKind.h"
#include "updraft/model/Signature.h"
#include "World.h"

#include <atomic>
#include <condition_variable>
#include <mutex>

// A console and a made-up machine joined by a real relay on this computer: nothing real is started or stopped.
namespace managetest
{

using namespace updraft;
using namespace updraft::manage;
using desk_net::RelayLink;
using desk_relay::RelayServer;

class Rig
{
public:
    World world;
    std::string machineId = std::string(64, 'a');
    std::string session = fleet::ManageGrant::newSession();
    base::Crypto::KeyPair machine = base::Crypto::generateKeyPair();
    std::unique_ptr<RelayServer> relay;
    HostSession::Options host;
    ViewerSession::Options viewer;
    fleet::SessionProof::Use approvedFor = fleet::SessionProof::Use::Manage;
    std::unique_ptr<HostSession> h;
    std::unique_ptr<ViewerSession> v;
    ViewerSession* viewing = nullptr;
    std::vector<live::Transport> hostVia = test::RelayVia::of(true);
    std::vector<live::Transport> viewerVia = test::RelayVia::of(false);
    std::atomic<bool> consume{ true };

    std::mutex lock; // what both sides said
    std::string viewerEnded;
    std::string seenKey;
    std::optional<Messages::Welcome> welcome;
    std::optional<HostSession::Summary> summary;
    std::vector<std::string> acted;
    std::optional<std::vector<Service>> services;
    std::optional<ViewerSession::Processes> processes;
    std::vector<std::string> sources;
    std::string sourcesReason;
    std::vector<LogLine> lines;
    std::uint64_t left = 0;
    std::map<std::uint32_t, std::string> done;
    std::vector<Messages::Progress> searched;
    bool answered = false;

    Rig()
    {
        RelayServer::Options options;
        options.agentKey = "report";
        options.viewerKey = "viewer";

        relay = std::make_unique<RelayServer>(options);

        std::string why;

        REQUIRE_MESSAGE(relay->start(&why), why);
        relay->allow(session, base::Time::now() + std::chrono::minutes(5));
        viewer.keys = sealed::Handshake::KeyPair::make();
        viewer.expectedKey = machine.publicKey;
        host.system = "linux";
        host.control = true;
    }

    ~Rig()
    {
        v.reset();
        h.reset();
    }

    Machine::Make fake()
    {
        return [this](Machine::Stopped s)
        {
            return std::make_unique<FakeMachine>(world, std::move(s));
        };
    }

    std::unique_ptr<RelayLink> link(bool agent) const
    {
        RelayLink::Options options;
        options.url = relay->scheme() + "://127.0.0.1:" + std::to_string(relay->port());
        options.session = session;
        options.transports = agent ? hostVia : viewerVia;
        options.role = agent ? RelayLink::Role::Agent : RelayLink::Role::Viewer;
        options.ticket =
            agent ? fleet::RelayTicket::agent("report", session) : fleet::RelayTicket::viewer("viewer", session);

        return std::make_unique<RelayLink>(options);
    }

    void startHost()
    {
        host.session = session;
        host.viewerKey = viewer.keys.publicKey;
        host.machineId = machineId;
        host.machine = fake();

        HostSession::Events events;

        events.acted = [this](const HostSession::Acted& a)
        {
            const auto key = [&]
            {
                acted.push_back(a.what + (a.code.empty() ? "" : ": " + a.code));
            };

            set(key);
        };

        events.ended = [this](const HostSession::Summary& s)
        {
            const auto key = [&]
            {
                summary = s;
            };

            set(key);
        };

        h = std::make_unique<HostSession>(host, std::move(events));

        const std::string text =
            fleet::SessionProof::text(session, viewer.keys.publicKey, h->publicKey(), machineId, approvedFor);

        h->start({ machine.publicKey, Signature::make(DocumentKind::Session, text, machine.secretKey)->signature },
                 link(true));
    }

    void startViewer()
    {
        viewer.session = session;
        viewer.machineId = machineId;

        ViewerSession::Events events;

        events.answered = [this](const std::string& key, const std::string&, bool)
        {
            const auto keepKey = [&]
            {
                answered = true;
                seenKey = key;
            };

            set(keepKey);
        };

        events.welcome = [this](const Messages::Welcome& w)
        {
            const auto keepWelcome = [&]
            {
                welcome = w;
            };

            set(keepWelcome);
        };

        events.services = [this](std::vector<Service> s, const std::string&)
        {
            const auto keepServices = [&]
            {
                services = std::move(s);
            };

            set(keepServices);
        };

        events.processes = [this](ViewerSession::Processes p, const std::string&)
        {
            const auto keepProcesses = [&]
            {
                processes = std::move(p);
            };

            set(keepProcesses);
        };

        events.sources = [this](std::vector<std::string> s, const std::string& r)
        {
            const auto keepSources = [&]
            {
                sources = std::move(s);
                sourcesReason = r;
            };

            set(keepSources);
        };

        events.lines = [this](Messages::Lines l, std::size_t bytes)
        {
            const auto keepLines = [&]
            {
                left += l.left;
                lines.insert(lines.end(), l.items.begin(), l.items.end());
            };

            set(keepLines);

            if (consume)
            {
                viewing->consumed(bytes);
            }
        };

        events.done = [this](std::uint32_t id, const std::string& code)
        {
            const auto keepCode = [&]
            {
                done[id] = code;
            };

            set(keepCode);
        };

        events.searched = [this](const Messages::Progress& p)
        {
            const auto keepSearched = [&]
            {
                searched.push_back(p);
            };

            set(keepSearched);
        };

        events.ended = [this](const std::string& r)
        {
            const auto keepEnd = [&]
            {
                viewerEnded = r;
            };

            set(keepEnd);
        };

        v = std::make_unique<ViewerSession>(link(false), viewer, std::move(events));
        viewing = v.get();
        v->start();
    }

    bool open()
    {
        startHost();
        startViewer();

        const auto done = [&]
        {
            return welcome.has_value();
        };

        return waitFor(done);
    }

    std::string answer(std::uint32_t id)
    {
        REQUIRE(id != 0);

        const auto isAnswered = [&]
        {
            return done.contains(id);
        };

        REQUIRE_MESSAGE(waitFor(isAnswered), said());
        return done[id];
    }

    template <class F>
    bool waitFor(F f, int ms = 15000)
    {
        std::unique_lock guard(lock);

        return m_changed.wait_for(guard, std::chrono::milliseconds(ms), f);
    }

    std::string said()
    {
        const std::lock_guard guard(lock);

        return "host: " + (summary ? summary->reason : "-") + ", viewer: " + viewerEnded +
               ", lines: " + std::to_string(lines.size());
    }

private:
    template <class F>
    void set(F f)
    {
        {
            const std::lock_guard guard(lock);

            f();
        }

        m_changed.notify_all();
    }

    std::condition_variable m_changed;
};

} // namespace managetest
