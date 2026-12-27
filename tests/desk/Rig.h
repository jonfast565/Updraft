// +--------------------------------------------------------------------------------------------------+
// | File:        Rig.h                                                                               |
// | Description: A remote desktop session end to end: pretend screen, relay, host and viewer,        |
// |              recording what both sides saw and said.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/RelayVia.h"
#include "updraft/base/Crypto.h"
#include "updraft/desk/HostSession.h"
#include "updraft/desk/TestDesktop.h"
#include "updraft/desk/ViewerSession.h"
#include "updraft/desk_net/RelayLink.h"
#include "updraft/desk_relay/RelayServer.h"
#include "updraft/fleet/DesktopGrant.h"
#include "updraft/fleet/RelayTicket.h"
#include "updraft/fleet/SessionProof.h"
#include "updraft/model/DocumentKind.h"
#include "updraft/model/Signature.h"

#include <condition_variable>
#include <mutex>

// A console and a machine joined by a real relay on this computer, with the made-up test desktop as the screen.
namespace desktest
{

using namespace updraft;
using namespace updraft::desk;
using desk_net::RelayLink;
using desk_relay::RelayServer;

class Rig
{
public:
    std::string machineId = std::string(64, 'a');
    std::string session = fleet::DesktopGrant::newSession();
    base::Crypto::KeyPair machine = base::Crypto::generateKeyPair();
    TestDesktop desktop;
    // empty: all
    std::vector<live::Transport> hostVia = test::RelayVia::of(true);
    std::vector<live::Transport> viewerVia = test::RelayVia::of(false);
    std::unique_ptr<RelayServer> relay;
    HostSession::Options host;
    ViewerSession::Options viewer;
    std::unique_ptr<HostSession> h;
    std::unique_ptr<ViewerSession> v;

    // What both sides said, under one lock.
    std::mutex lock;
    std::string hostEnded;
    std::string viewerEnded;
    std::string code;
    std::string seenKey;
    std::string hostLog;
    std::vector<std::string> notices;
    std::optional<Messages::Welcome> welcome;
    std::optional<HostSession::Summary> summary;
    std::vector<Messages::MacroState> macros;
    // as the viewer heard, and as the machine's side did
    std::vector<LocalInput> held;
    std::vector<LocalInput> heldThere;
    ViewerSession::Shown shown;
    std::shared_ptr<const Pointer::Look> look;
    std::vector<Messages::PointerAt> pointedAt;
    int pictures = 0;
    bool live = false;
    bool known = false;
    std::function<void(const ViewerSession::Shown&)> onPicture;

    explicit Rig(TestDesktop::Options o = { 320, 200, 1, 60, true })
        : desktop(o)
    {
        viewer.keys = Handshake::KeyPair::make();
        viewer.expectedKey = machine.publicKey; // somebody vouched for it; the first time is a case of its own
        host.scope = desk::Scope::Control;
        host.macros = true;
        host.codecs = viewer.codecs = { Codec::Tiles };
    }

    bool startRelay(RelayServer::Options o = {}, std::string* err = nullptr)
    {
        std::string why;
        o.agentKey = "report";
        o.viewerKey = "admin";
        relay = std::make_unique<RelayServer>(o);
        const bool ok = relay->start(err ? err : &why);

        if (ok)
        {
            relay->allow(session, base::Time::now() + std::chrono::minutes(5));
        }

        return ok;
    }

    std::string url() const { return relay->scheme() + "://127.0.0.1:" + std::to_string(relay->port()); }

    RelayLink::Options link(bool agent) const
    {
        RelayLink::Options o;
        o.url = url();
        o.session = session;
        o.transports = agent ? hostVia : viewerVia;
        o.role = agent ? RelayLink::Role::Agent : RelayLink::Role::Viewer;
        o.ticket = agent ? fleet::RelayTicket::agent("report", session) : fleet::RelayTicket::viewer("admin", session);
        return o;
    }

    HostSession::Identity identity() const
    {
        const std::string t = fleet::SessionProof::text(session, viewer.keys.publicKey, h->publicKey(), machineId);
        return
        {
            machine.publicKey, updraft::Signature::make(updraft::DocumentKind::Session, t, machine.secretKey)->signature
        };
    }

    void startHost(std::unique_ptr<Link> l = nullptr)
    {
        host.session = session;
        host.viewerKey = viewer.keys.publicKey;
        host.machineId = machineId;
        HostSession::Events e;
        e.live = [this]
        {
            const auto key = [&]
            {
                live = true;
            };

            set(key);
        };

        e.held = [this](LocalInput s)
        {
            const auto key = [&]
            {
                heldThere.push_back(s);
            };

            set(key);
        };

        e.ended = [this](const HostSession::Summary& s)
        {
            const auto key = [&]
            {
                hostEnded = s.reason;
                summary = s;
            };

            set(key);
        };

        h = std::make_unique<HostSession>(desktop, host, std::move(e));
        h->start(identity(), l ? std::move(l) : std::make_unique<RelayLink>(link(true)));
    }

    void startViewer(std::unique_ptr<Link> l = nullptr)
    {
        viewer.session = session;
        viewer.machineId = machineId;
        ViewerSession::Events e;
        e.answered = [this](const std::string& key, const std::string& c, bool k)
        {
            const auto keepKey = [&]
            {
                seenKey = key;
                code = c;
                known = k;
            };

            set(keepKey);
        };

        e.welcome = [this](const Messages::Welcome& w)
        {
            const auto keepWelcome = [&]
            {
                welcome = w;
            };

            set(keepWelcome);
        };

        e.picture = [this](const ViewerSession::Shown& s)
        {
            if (onPicture)
            {
                onPicture(s);
            }

            const auto keepPicture = [&]
            {
                shown = s;
                ++pictures;
            };

            set(keepPicture);
        };

        e.pointerLook = [this](const std::shared_ptr<const Pointer::Look>& l)
        {
            const auto keepLook = [&]
            {
                look = l;
            };

            set(keepLook);
        };

        e.pointerAt = [this](const Messages::PointerAt& at)
        {
            const auto keepPointer = [&]
            {
                pointedAt.push_back(at);
            };

            set(keepPointer);
        };

        e.notice = [this](const std::string& c)
        {
            const auto keepNotice = [&]
            {
                notices.push_back(c);
            };

            set(keepNotice);
        };

        e.held = [this](LocalInput s)
        {
            const auto keepHeld = [&]
            {
                held.push_back(s);
            };

            set(keepHeld);
        };

        e.macro = [this](const Messages::MacroState& m)
        {
            const auto keepMacro = [&]
            {
                macros.push_back(m);
            };

            set(keepMacro);
        };

        e.ended = [this](const std::string& r)
        {
            const auto keepEnd = [&]
            {
                viewerEnded = r;
            };

            set(keepEnd);
        };

        v = std::make_unique<ViewerSession>(l ? std::move(l) : std::make_unique<RelayLink>(link(false)), viewer,
                                            std::move(e));
        v->start();
    }

    template <class F>
    bool waitFor(F f, int ms = 8000)
    {
        std::unique_lock l(lock);
        return m_changed.wait_for(l, std::chrono::milliseconds(ms), f);
    }

    std::string said()
    {
        const std::lock_guard l(lock);
        std::string all =
            "host: " + hostEnded + ", viewer: " + viewerEnded + ", pictures " + std::to_string(pictures) + ", notices";

        for (const std::string& n : notices)
        {
            all += " " + n;
        }

        return all;
    }

    ~Rig()
    {
        v.reset();
        h.reset();
    }

private:
    template <class F>
    void set(F f)
    {
        {
            const std::lock_guard l(lock);
            f();
        }

        m_changed.notify_all();
    }

    std::condition_variable m_changed;
};

} // namespace desktest
