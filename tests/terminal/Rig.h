// +--------------------------------------------------------------------------------------------------+
// | File:        Rig.h                                                                               |
// | Description: Both ends of a terminal session over a relay in one process, on a made-up machine.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Shells.h"
#include "support/RelayVia.h"
#include "support/TempDir.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/desk_net/RelayLink.h"
#include "updraft/desk_relay/RelayServer.h"
#include "updraft/fleet/RelayTicket.h"
#include "updraft/fleet/SessionProof.h"
#include "updraft/fleet/TerminalGrant.h"
#include "updraft/model/DocumentKind.h"
#include "updraft/model/Signature.h"
#include "updraft/terminal/HostSession.h"
#include "updraft/terminal/ViewerSession.h"

#include <doctest/doctest.h>

#include <atomic>
#include <cmath>
#include <condition_variable>
#include <mutex>

// A console and a machine joined by a real relay on this computer, with a plain shell in a home folder of its own.
namespace termtest
{

using namespace updraft;
using namespace updraft::terminal;
using desk_net::RelayLink;
using desk_relay::RelayServer;

class Rig
{
public:
    test::TempDir home;
    std::string machineId = std::string(64, 'a');
    std::string session = fleet::TerminalGrant::newSession();
    base::Crypto::KeyPair machine = base::Crypto::generateKeyPair();
    std::unique_ptr<RelayServer> relay;
    HostSession::Options host;
    ViewerSession::Options viewer;
    fleet::SessionProof::Use approvedFor = fleet::SessionProof::Use::Terminal;
    std::unique_ptr<HostSession> h;
    std::unique_ptr<ViewerSession> v;
    ViewerSession* viewing = nullptr; // for its own callbacks, which still come while v.reset() ends it
    // empty: all
    std::vector<live::Transport> hostVia = test::RelayVia::of(true);
    std::vector<live::Transport> viewerVia = test::RelayVia::of(false);
    std::atomic<bool> consume = true; // false: the console falls behind

    std::mutex lock; // what both sides said, under one lock
    std::string output;
    std::string viewerEnded;
    std::string code;
    std::string seenKey;
    std::optional<int> exitCode;
    std::optional<Messages::Welcome> welcome;
    std::optional<HostSession::Summary> summary;
    std::uint64_t shown = 0;
    bool live = false;
    bool answered = false;
    bool known = false;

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
        host.shell = Shells::plain(home.path());
        host.environment = Shells::clean(home.path());
    }

    ~Rig()
    {
        v.reset();
        h.reset();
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

        HostSession::Events events;

        events.live = [this]
        {
            const auto key = [&]
            {
                live = true;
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

        h->start(
        {
            machine.publicKey,
            updraft::Signature::make(updraft::DocumentKind::Session, text, machine.secretKey)->signature
        },
                 link(true));
    }

    void startViewer()
    {
        viewer.session = session;
        viewer.machineId = machineId;

        ViewerSession::Events events;

        events.answered = [this](const std::string& key, const std::string& c, bool k)
        {
            const auto keepAnswer = [&]
            {
                answered = true;
                seenKey = key;
                code = c;
                known = k;
            };

            set(keepAnswer);
        };

        events.welcome = [this](const Messages::Welcome& w)
        {
            const auto keepWelcome = [&]
            {
                welcome = w;
            };

            set(keepWelcome);
        };

        events.output = [this](const std::string& d)
        {
            const auto keepOutput = [&]
            {
                shown += d.size();
                output += d;

                if (output.size() > 1024 * 1024)
                {
                    output.erase(0, output.size() / 2);
                }
            };

            set(keepOutput);

            if (consume)
            {
                viewing->consumed(d.size());
            }
        };

        events.ended = [this](const std::string& r, std::optional<int> c)
        {
            const auto keepEnd = [&]
            {
                viewerEnded = r;
                exitCode = c;
            };

            set(keepEnd);
        };

        v = std::make_unique<ViewerSession>(link(false), viewer, std::move(events));
        viewing = v.get();
        v->start();
    }

    void startBoth()
    {
        startHost();
        startViewer();
    }

    // Both ends are up and the shell answers.
    bool open()
    {
        startBoth();

        const auto done = [&]
        {
            return welcome.has_value();
        };

        return waitFor(done) && answers("open");
    }

    bool answers(const std::string& word, int ms = 15000)
    {
        const auto done = [&]
        {
            return base::Text::contains(output, "ready-" + word);
        };

        return v->input(Shells::say(word)) && waitFor(done, ms);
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
               ", output: " + output.substr(0, 600);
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

} // namespace termtest
