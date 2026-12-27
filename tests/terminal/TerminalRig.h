#pragma once
// A console and a machine joined by a real relay on this computer, with a plain shell in a home folder of its own.
#include "updraft/agent/ExternalInstaller.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Text.h"
#include "../support/RelayVia.h"
#include "updraft/desk_net/RelayLink.h"
#include "updraft/desk_relay/RelayServer.h"
#include "updraft/fleet/DesktopGrant.h"
#include "updraft/model/Signatures.h"
#include "updraft/terminal/HostSession.h"
#include "updraft/terminal/ViewerSession.h"

#include "Files.h"
#include "Test.h"

#include <condition_variable>
#include <filesystem>
#include <mutex>

namespace termtest
{

using namespace updraft;
using namespace updraft::terminal;
using desk_net::RelayLink;
using desk_relay::RelayServer;

class Shells
{
public:
    static constexpr bool kWindows =
#ifdef _WIN32
        true;
#else
        false;
#endif
    static Shell plain(const std::string& home)
    {
        Shell s;
        s.program = kWindows ? base::Environment::system().value("SystemRoot") + "\\System32\\cmd.exe" : "/bin/sh";
        s.account = "tester";
        s.home = home;
        return s;
    }

    static base::Environment clean(const std::string& home)
    {
        base::Environment e =
            agent::ExternalInstaller::cleanEnvironment(base::Platform::osName(base::Platform::currentOs()));
        e.insert("HOME", home);
        e.insert("PS1", "$ ");
        return e;
    }

    // What an agent under test starts: the account's own profile and home folder are never read.
    static std::string forAgent(const std::string& home)
    {
        if (kWindows)
        {
            return base::Text::replaceAll(plain(home).program, "\\", "/"); // as an owner writes it in JSON
        }

        const std::string file = home + "/shell";
        REQUIRE(base::Fs::writeFileAtomic(file, "#!/bin/sh\ncd '" + home + "'\nHOME='" + home +
                                                    "' PS1='$ ' ENV= exec /bin/sh\n"));
        std::filesystem::permissions(base::Fs::path(file), std::filesystem::perms::owner_all);
        return file;
    }

    // A line whose output differs from what is typed, so an echo is not taken for it: it prints ready-<word>.
    static std::string say(const std::string& word)
    {
        return kWindows ? "echo rea^dy-" + word + "\r" : "echo rea''dy-" + word + "\r";
    }
};

class Rig
{
public:
    test::TempDir home;
    std::string machineId = std::string(64, 'a'), session = fleet::TerminalGrant::newSession();
    base::Crypto::KeyPair machine = base::Crypto::generateKeyPair();
    std::unique_ptr<RelayServer> relay;
    HostSession::Options host;
    ViewerSession::Options viewer;
    fleet::SessionProof::Use approvedFor = fleet::SessionProof::Use::Terminal;
    std::unique_ptr<HostSession> h;
    std::unique_ptr<ViewerSession> v;
    ViewerSession* viewing = nullptr; // for its own callbacks, which still come while v.reset() ends it
    std::vector<live::Transport> hostVia = test::RelayVia::of(true),
                                 viewerVia = test::RelayVia::of(false); // empty: all
    bool consume = true;                                                // false: the console falls behind

    std::mutex lock; // what both sides said, under one lock
    std::string output, viewerEnded, code, seenKey;
    std::optional<int> exitCode;
    std::optional<Messages::Welcome> welcome;
    std::optional<HostSession::Summary> summary;
    std::uint64_t shown = 0;
    bool live = false, answered = false, known = false;

    Rig()
    {
        RelayServer::Options o;
        o.agentKey = "report";
        o.viewerKey = "viewer";
        relay = std::make_unique<RelayServer>(o);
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
        RelayLink::Options o;
        o.url = relay->scheme() + "://127.0.0.1:" + std::to_string(relay->port());
        o.session = session;
        o.transports = agent ? hostVia : viewerVia;
        o.role = agent ? RelayLink::Role::Agent : RelayLink::Role::Viewer;
        o.ticket = agent ? fleet::RelayTicket::agent("report", session) : fleet::RelayTicket::viewer("viewer", session);
        return std::make_unique<RelayLink>(o);
    }

    void startHost()
    {
        host.session = session;
        host.viewerKey = viewer.keys.publicKey;
        host.machineId = machineId;
        HostSession::Events e;
        e.live = [this]
        {
            set(
                [&]
                {
                    live = true;
                });
        };

        e.ended = [this](const HostSession::Summary& s)
        {
            set(
                [&]
                {
                    summary = s;
                });
        };

        h = std::make_unique<HostSession>(host, std::move(e));
        const std::string t =
            fleet::SessionProof::text(session, viewer.keys.publicKey, h->publicKey(), machineId, approvedFor);
        h->start(
        {
            machine.publicKey, updraft::Signature::make(updraft::DocumentKind::Session, t, machine.secretKey)->signature
        },
                 link(true));
    }

    void startViewer()
    {
        viewer.session = session;
        viewer.machineId = machineId;
        ViewerSession::Events e;
        e.answered = [this](const std::string& key, const std::string& c, bool k)
        {
            set(
                [&]
                {
                    answered = true;
                    seenKey = key;
                    code = c;
                    known = k;
                });
        };

        e.welcome = [this](const Messages::Welcome& w)
        {
            set(
                [&]
                {
                    welcome = w;
                });
        };

        e.output = [this](const std::string& d)
        {
            set(
                [&]
                {
                    shown += d.size();
                    output += d;

                    if (output.size() > 1024 * 1024)
                    {
                        output.erase(0, output.size() / 2);
                    }
                });

            if (consume)
            {
                viewing->consumed(d.size());
            }
        };

        e.ended = [this](const std::string& r, std::optional<int> c)
        {
            set(
                [&]
                {
                    viewerEnded = r;
                    exitCode = c;
                });
        };

        v = std::make_unique<ViewerSession>(link(false), viewer, std::move(e));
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
        return waitFor(
                   [&]
                   {
                       return welcome.has_value();
                   }) &&
               answers("open");
    }

    bool answers(const std::string& word, int ms = 15000)
    {
        return v->input(Shells::say(word)) && waitFor(
                                                  [&]
                                                  {
                                                      return base::Text::contains(output, "ready-" + word);
                                                  },
                                                  ms);
    }

    template <class F>
    bool waitFor(F f, int ms = 15000)
    {
        std::unique_lock l(lock);
        return m_changed.wait_for(l, std::chrono::milliseconds(ms), f);
    }

    std::string said()
    {
        const std::lock_guard l(lock);
        return "host: " + (summary ? summary->reason : "-") + ", viewer: " + viewerEnded +
               ", output: " + output.substr(0, 600);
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

} // namespace termtest
