// +--------------------------------------------------------------------------------------------------+
// | File:        Rig.h                                                                               |
// | Description: A remote desktop session end to end: pretend screen, relay, host and viewer,        |
// |              recording what both sides saw and said.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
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
#include "updraft/sound/TestSoundDevices.h"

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
    // made up, both: no suite opens a device of this computer
    std::shared_ptr<sound::TestSoundDevices> soundThere = std::make_shared<sound::TestSoundDevices>();
    std::shared_ptr<sound::TestSoundDevices> soundHere = std::make_shared<sound::TestSoundDevices>();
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
    std::vector<bool> controlled; // the same two
    std::vector<bool> controlledThere;
    std::vector<std::pair<SoundLine, bool>> soundsThere;
    std::vector<bool> microphoneAsked; // true = the question came, false = it is over
    ViewerSession::Shown shown;
    std::shared_ptr<const Pointer::Look> look;
    std::vector<Messages::PointerAt> pointedAt;
    int pictures = 0;
    bool takes = true; // control, once it may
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

        host.sound = [this]
        {
            return soundThere;
        };

        viewer.sound = [this]
        {
            return soundHere;
        };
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
        RelayLink::Options options;
        options.url = url();
        options.session = session;
        options.transports = agent ? hostVia : viewerVia;
        options.role = agent ? RelayLink::Role::Agent : RelayLink::Role::Viewer;
        options.ticket =
            agent ? fleet::RelayTicket::agent("report", session) : fleet::RelayTicket::viewer("admin", session);

        return options;
    }

    HostSession::Identity identity() const
    {
        const std::string text = fleet::SessionProof::text(session, viewer.keys.publicKey, h->publicKey(), machineId);
        return
        {
            machine.publicKey,
            updraft::Signature::make(updraft::DocumentKind::Session, text, machine.secretKey)->signature
        };
    }

    void startHost(std::unique_ptr<Link> l = nullptr)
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

        events.controlled = [this](bool on)
        {
            const auto keep = [&]
            {
                controlledThere.push_back(on);
            };

            set(keep);
        };

        events.held = [this](LocalInput s)
        {
            const auto key = [&]
            {
                heldThere.push_back(s);
            };

            set(key);
        };

        events.sounds = [this](SoundLine line, bool on)
        {
            const auto keep = [&]
            {
                soundsThere.emplace_back(line, on);
            };

            set(keep);
        };

        events.microphone = [this](bool asking)
        {
            const auto keep = [&]
            {
                microphoneAsked.push_back(asking);
            };

            set(keep);
        };

        events.ended = [this](const HostSession::Summary& s)
        {
            const auto key = [&]
            {
                hostEnded = s.reason;
                summary = s;
            };

            set(key);
        };

        h = std::make_unique<HostSession>(desktop, host, std::move(events));
        h->start(identity(), l ? std::move(l) : std::make_unique<RelayLink>(link(true)));
    }

    void startViewer(std::unique_ptr<Link> l = nullptr)
    {
        viewer.session = session;
        viewer.machineId = machineId;

        ViewerSession::Events events;

        events.answered = [this](const std::string& key, const std::string& c, bool k)
        {
            const auto keepKey = [&]
            {
                seenKey = key;
                code = c;
                known = k;
            };

            set(keepKey);
        };

        events.controlled = [this](bool on)
        {
            const auto keep = [&]
            {
                controlled.push_back(on);
            };

            set(keep);
        };

        events.welcome = [this](const Messages::Welcome& w)
        {
            if (takes && w.scope == Scope::Control && !std::exchange(m_asked, true))
            {
                v->control(true);
            }

            const auto keepWelcome = [&]
            {
                welcome = w;
            };

            set(keepWelcome);
        };

        events.picture = [this](const ViewerSession::Shown& s)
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

        events.pointerLook = [this](const std::shared_ptr<const Pointer::Look>& l)
        {
            const auto keepLook = [&]
            {
                look = l;
            };

            set(keepLook);
        };

        events.pointerAt = [this](const Messages::PointerAt& at)
        {
            const auto keepPointer = [&]
            {
                pointedAt.push_back(at);
            };

            set(keepPointer);
        };

        events.notice = [this](const std::string& c)
        {
            const auto keepNotice = [&]
            {
                notices.push_back(c);
            };

            set(keepNotice);
        };

        events.held = [this](LocalInput s)
        {
            const auto keepHeld = [&]
            {
                held.push_back(s);
            };

            set(keepHeld);
        };

        events.macro = [this](const Messages::MacroState& m)
        {
            const auto keepMacro = [&]
            {
                macros.push_back(m);
            };

            set(keepMacro);
        };

        events.ended = [this](const std::string& r)
        {
            const auto keepEnd = [&]
            {
                viewerEnded = r;
            };

            set(keepEnd);
        };

        v = std::make_unique<ViewerSession>(l ? std::move(l) : std::make_unique<RelayLink>(link(false)), viewer,
                                            std::move(events));
        v->start();
    }

    template <class F>
    bool waitFor(F f, int ms = 8000)
    {
        std::unique_lock guard(lock);

        return m_changed.wait_for(guard, std::chrono::milliseconds(ms), f);
    }

    std::string said()
    {
        const std::lock_guard guard(lock);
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
            const std::lock_guard guard(lock);

            f();
        }

        m_changed.notify_all();
    }

    bool m_asked = false;
    std::condition_variable m_changed;
};

} // namespace desktest
