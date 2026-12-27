#pragma once
// A console and a made-up machine joined by a real relay on this computer: nothing real is started or stopped.
#include "updraft/base/Crypto.h"
#include "../support/RelayVia.h"
#include "updraft/desk_net/RelayLink.h"
#include "updraft/desk_relay/RelayServer.h"
#include "updraft/fleet/DesktopGrant.h"
#include "updraft/manage/HostSession.h"
#include "updraft/manage/ViewerSession.h"
#include "updraft/model/Signatures.h"

#include "Test.h"

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace managetest
{

using namespace updraft;
using namespace updraft::manage;
using desk_net::RelayLink;
using desk_relay::RelayServer;
using What = Messages::What;

// What the made-up machine is and was told; outlives the session's machine.
struct World
{
    std::mutex lock;
    std::vector<Service> services
    {
        {
            "ssh.service",
            "Secure Shell",
            ServiceState::Running,
            AtStart::On,
            89,
            ""
        },
        {
            "updraftd.service",
            "Updraft",
            ServiceState::Running,
            AtStart::On,
            5,
            "own-service"
        }
    };
    std::vector<Process> processes
    {
        {
            1,
            0,
            7,
            10,
            4096,
            "root",
            "init",
            "/sbin/init",
            "system-process"
        },
        {
            42,
            1,
            1000,
            500,
            8192,
            "anna",
            "worker",
            "worker --password secretword",
            ""
        }
    };
    std::vector<std::string> told;
    std::atomic<bool> slowSearch
    {
        false
    }; // it gets a quarter of the way and goes on until it is told that this is enough
    std::vector<LogLine> past, live; // live: sent at once, all of them
    std::atomic<int> slowMs{ 0 };
    std::atomic<bool> flood{ false }, stopped{ false };
    std::atomic<std::uint64_t> flooded{ 0 };
};

class FakeMachine : public Machine
{
public:
    FakeMachine(World& w, Stopped stopped)
        : m_w(w),
          m_stopped(std::move(stopped))
    {}

    Found<Service> services() override
    {
        for (int i = 0; i < m_w.slowMs / 10 && !m_stopped(); ++i)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }

        const std::lock_guard l(m_w.lock);
        return { {}, m_w.services };
    }

    Found<Process> processes() override
    {
        const std::lock_guard l(m_w.lock);
        return { {}, m_w.processes };
    }

    Found<std::string> sources() override { return { "permission", { "sshd", "cron" } }; }

    std::string act(ServiceOp op, const std::string& name) override
    {
        const std::lock_guard l(m_w.lock);

        for (Service& s : m_w.services)
        {
            if (s.name != name)
            {
                continue;
            }

            if (!s.fixed.empty())
            {
                return s.fixed;
            }

            s.state = op == ServiceOp::Stop ? ServiceState::Stopped : ServiceState::Running;
            m_w.told.push_back(std::string(Words::of(op)) + ' ' + name);
            return {};
        }

        return "no-service";
    }

    std::string end(std::uint64_t pid, std::uint64_t started, bool force) override
    {
        const std::lock_guard l(m_w.lock);
        m_w.told.push_back((force ? "kill " : "end ") + std::to_string(pid) + '/' + std::to_string(started));
        std::erase_if(m_w.processes,
                      [&](const Process& p)
                      {
                          return p.pid == pid;
                      });
        return {};
    }

    std::string log(const LogFilter& f, const Sink& sink) override
    {
        const auto tell = [&](const std::vector<LogLine>& lines)
        {
            for (const LogLine& l : lines)
            {
                if (f.matches(l))
                {
                    sink.line(l);
                }
            }

            sink.flush();
        };

        for (std::int64_t step = 0; m_w.slowSearch && !sink.enough() && !sink.stopped(); step += 100)
        {
            const auto now =
                std::chrono::duration_cast<std::chrono::milliseconds>(base::Time::now().time_since_epoch()).count();
            sink.reached(now - std::int64_t(f.minutes) * 15 * 1000 - step);
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }

        tell(m_w.past);
        sink.past(m_w.slowSearch ? Machine::kEarly : "");

        if (!f.follow)
        {
            return {};
        }

        tell(m_w.live);

        while (!sink.stopped())
        {
            if (m_w.flood)
            {
                for (int i = 0; i < 200; ++i)
                {
                    sink.line({ std::int64_t(m_w.flooded++), LogLevel::Info, "flood", std::string(1000, 'x') });
                }
            }

            sink.flush();

            if (!m_w.flood)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
        }

        m_w.stopped = true;
        return {};
    }

private:
    World& m_w;
    Stopped m_stopped;
};

class Rig
{
public:
    World world;
    std::string machineId = std::string(64, 'a'), session = fleet::ManageGrant::newSession();
    base::Crypto::KeyPair machine = base::Crypto::generateKeyPair();
    std::unique_ptr<RelayServer> relay;
    HostSession::Options host;
    ViewerSession::Options viewer;
    fleet::SessionProof::Use approvedFor = fleet::SessionProof::Use::Manage;
    std::unique_ptr<HostSession> h;
    std::unique_ptr<ViewerSession> v;
    ViewerSession* viewing = nullptr;
    std::vector<live::Transport> hostVia = test::RelayVia::of(true), viewerVia = test::RelayVia::of(false);
    std::atomic<bool> consume{ true };

    std::mutex lock; // what both sides said
    std::string viewerEnded, seenKey;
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
        RelayServer::Options o;
        o.agentKey = "report";
        o.viewerKey = "viewer";
        relay = std::make_unique<RelayServer>(o);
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
        host.machine = fake();
        HostSession::Events e;
        e.acted = [this](const HostSession::Acted& a)
        {
            set(
                [&]
                {
                    acted.push_back(a.what + (a.code.empty() ? "" : ": " + a.code));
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
        h->start({ machine.publicKey, Signature::make(DocumentKind::Session, t, machine.secretKey)->signature },
                 link(true));
    }

    void startViewer()
    {
        viewer.session = session;
        viewer.machineId = machineId;
        ViewerSession::Events e;
        e.answered = [this](const std::string& key, const std::string&, bool)
        {
            set(
                [&]
                {
                    answered = true;
                    seenKey = key;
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

        e.services = [this](std::vector<Service> s, const std::string&)
        {
            set(
                [&]
                {
                    services = std::move(s);
                });
        };

        e.processes = [this](ViewerSession::Processes p, const std::string&)
        {
            set(
                [&]
                {
                    processes = std::move(p);
                });
        };

        e.sources = [this](std::vector<std::string> s, const std::string& r)
        {
            set(
                [&]
                {
                    sources = std::move(s);
                    sourcesReason = r;
                });
        };

        e.lines = [this](Messages::Lines l, std::size_t bytes)
        {
            set(
                [&]
                {
                    left += l.left;
                    lines.insert(lines.end(), l.items.begin(), l.items.end());
                });

            if (consume)
            {
                viewing->consumed(bytes);
            }
        };

        e.done = [this](std::uint32_t id, const std::string& code)
        {
            set(
                [&]
                {
                    done[id] = code;
                });
        };

        e.searched = [this](const Messages::Progress& p)
        {
            set(
                [&]
                {
                    searched.push_back(p);
                });
        };

        e.ended = [this](const std::string& r)
        {
            set(
                [&]
                {
                    viewerEnded = r;
                });
        };

        v = std::make_unique<ViewerSession>(link(false), viewer, std::move(e));
        viewing = v.get();
        v->start();
    }

    bool open()
    {
        startHost();
        startViewer();
        return waitFor(
            [&]
            {
                return welcome.has_value();
            });
    }

    std::string answer(std::uint32_t id)
    {
        REQUIRE(id != 0);
        REQUIRE_MESSAGE(waitFor(
                            [&]
                            {
                                return done.contains(id);
                            }),
                        said());
        return done[id];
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
               ", lines: " + std::to_string(lines.size());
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

} // namespace managetest
