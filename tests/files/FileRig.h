// +--------------------------------------------------------------------------------------------------+
// | File:        FileRig.h                                                                           |
// | Description: A console and a machine, each with a folder of its own, joined by a real relay on   |
// |              this computer.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Ground.h"

#include "support/RelayVia.h"
#include "updraft/base/Crypto.h"
#include "updraft/desk_net/RelayLink.h"
#include "updraft/desk_relay/RelayServer.h"
#include "updraft/file_session/HostSession.h"
#include "updraft/file_session/ViewerSession.h"
#include "updraft/fleet/ManageGrant.h"
#include "updraft/fleet/RelayTicket.h"
#include "updraft/fleet/SessionProof.h"
#include "updraft/model/DocumentKind.h"
#include "updraft/model/Signature.h"

#include <doctest/doctest.h>

#include <condition_variable>
#include <map>
#include <mutex>

namespace filetest
{

using namespace updraft;
using namespace updraft::file_session;
using namespace updraft::files;
using desk_net::RelayLink;
using desk_relay::RelayServer;

// A console and a machine, each with a folder of its own, joined by a real relay on this computer.
class FileRig
{
public:
    FileRig()
    {
        RelayServer::Options options;
        options.agentKey = "report";
        options.viewerKey = "viewer";

        relay = std::make_unique<RelayServer>(options);

        std::string why;

        REQUIRE_MESSAGE(relay->start(&why), why);
        talk.account = "anna";
        talk.by = "Anna";
        talk.change = true;
        talk.system = "linux";
        startQueue();
        startTransfers();
    }

    ~FileRig()
    {
        v.reset();
        h.reset();
    }

    void startQueue()
    {
        queue.reset();

        const auto l1 = [this](const Operation&)
        {
            auto around = there.around();
            const std::lock_guard guard(lock);
            around.courier = courier;

            return around;
        };

        const auto l2 = [] {};

        queue = std::make_unique<FileQueue>(*there.disk, FileQueue::Options
        {
            there.dir.path() + ".queue",
            4,
            l1,
            l2
        });
    }

    void startTransfers()
    {
        transfers.reset();

        const auto l1 = [] {};

        transfers = std::make_unique<Transfers>(Transfers::Options
        {
            here.dir.path() + ".half",
            0,
            l1
        });
    }

    std::unique_ptr<RelayLink> link(bool agent) const
    {
        RelayLink::Options options;
        options.url = relay->scheme() + "://127.0.0.1:" + std::to_string(relay->port());
        options.session = session;
        options.transports = test::RelayVia::of(agent);
        options.role = agent ? RelayLink::Role::Agent : RelayLink::Role::Viewer;
        options.ticket =
            agent ? fleet::RelayTicket::agent("report", session) : fleet::RelayTicket::viewer("viewer", session);

        return std::make_unique<RelayLink>(options);
    }

    bool open()
    {
        session = fleet::ManageGrant::newSession();
        relay->allow(session, base::Time::now() + std::chrono::minutes(5));
        welcome.reset();
        summary.reset();
        viewerEnded.clear();
        keys = sealed::Handshake::KeyPair::make();
        startHost();
        startViewer();

        const auto folder = [&]
        {
            return welcome.has_value();
        };

        return waitFor(folder);
    }

    void close()
    {
        v->end();

        const auto folder = [&]
        {
            return summary.has_value();
        };

        REQUIRE(waitFor(folder));
        v.reset();
        h.reset();
    }

    std::pair<std::vector<Entry>, std::string> list(const std::string& folder)
    {
        const auto id = v->list(folder);

        REQUIRE(id != 0);

        const auto l1 = [&]
        {
            return listed.contains(id);
        };

        REQUIRE_MESSAGE(waitFor(l1), said());
        return listed[id];
    }

    std::string answer(std::uint32_t id)
    {
        REQUIRE(id != 0);

        const auto folder = [&]
        {
            return done.contains(id);
        };

        REQUIRE_MESSAGE(waitFor(folder), said());
        return done[id];
    }

    // The newest operation as the console sees it, once it is in this state.
    bool reaches(FileBook::State state, int ms = 20'000)
    {
        const auto done = [&]
        {
            return !rows.empty() && rows.rbegin()->second.state == state;
        };

        return waitFor(done, ms);
    }

    bool allOver(int ms = 60'000)
    {
        const auto done = [&]
        {
            const auto matches = [](const auto& one)
            {
                return one.second.over();
            };

            return std::ranges::all_of(rows, matches);
        };

        return waitFor(done, ms);
    }

    template <class F>
    bool waitFor(F f, int ms = 15'000)
    {
        std::unique_lock guard(lock);

        return m_changed.wait_for(guard, std::chrono::milliseconds(ms), f);
    }

    std::string said()
    {
        const std::lock_guard guard(lock);
        std::string out = "host: " + (summary ? summary->reason : "-") + ", viewer: " + viewerEnded;

        for (const auto& [number, row] : rows)
        {
            out += "\n" + row.toJson().dump();
        }

        return out;
    }

    Ground there; // the machine
    Ground here;  // the console
    std::unique_ptr<RelayServer> relay;
    std::string machineId = std::string(64, 'a');
    std::string session;
    base::Crypto::KeyPair machine = base::Crypto::generateKeyPair();
    sealed::Handshake::KeyPair keys;
    HostTalk::Options talk;

    std::mutex lock;
    std::shared_ptr<Courier> courier;
    std::optional<Messages::Welcome> welcome;
    std::optional<file_session::HostSession::Summary> summary;
    std::string viewerEnded;
    std::map<std::uint32_t, std::pair<std::vector<Entry>, std::string>> listed;
    std::map<std::uint32_t, std::string> done;
    std::optional<Messages::Measured> measured;
    std::map<std::uint64_t, Listed> rows;

    std::unique_ptr<FileQueue> queue;
    std::unique_ptr<Transfers> transfers;
    std::unique_ptr<file_session::HostSession> h;
    std::unique_ptr<file_session::ViewerSession> v;

protected:
    void startHost()
    {
        file_session::HostSession::Options options;
        options.session = session;
        options.viewerKey = keys.publicKey;
        options.machineId = machineId;
        options.talk = talk;
        options.disk = there.disk.get();
        const auto l1 = [](const Reach*) {};
        options.reach = std::shared_ptr<const Reach>(there.reach.get(), l1);
        options.desk = queue.get();

        file_session::HostSession::Events events;

        events.live = [this](const std::shared_ptr<Courier>& theirs)
        {
            const auto key = [&]
            {
                courier = theirs;
            };

            set(key);
        };

        events.wake = [this]
        {
            queue->wake();
        };

        events.ended = [this](const file_session::HostSession::Summary& s)
        {
            const auto key = [&]
            {
                summary = s;
                courier.reset();
            };

            set(key);
        };

        h = std::make_unique<file_session::HostSession>(std::move(options), std::move(events));

        const std::string text = fleet::SessionProof::text(session, keys.publicKey, h->publicKey(), machineId,
                                                           fleet::SessionProof::Use::Files);

        h->start({ machine.publicKey, Signature::make(DocumentKind::Session, text, machine.secretKey)->signature },
                 link(true));
    }

    void startViewer()
    {
        file_session::ViewerSession::Events events;
        events.answered = [](const std::string&, const std::string&, bool) {};

        events.welcome = [this](const Messages::Welcome& w)
        {
            const auto key = [&]
            {
                welcome = w;
            };

            set(key);
        };

        events.entries = [this](std::uint32_t id, std::vector<Entry> e, const std::string& code)
        {
            const auto key = [&]
            {
                listed[id] = { std::move(e), code };
            };

            set(key);
        };

        events.measured = [this](const Messages::Measured& m, const std::string&)
        {
            const auto key = [&]
            {
                measured = m;
            };

            set(key);
        };

        events.done = [this](std::uint32_t id, const std::string& code)
        {
            const auto key = [&]
            {
                done[id] = code;
            };

            set(key);
        };

        events.rows = [this](const std::vector<Listed>& news, bool all)
        {
            const auto key = [&]
            {
                if (all)
                {
                    rows.clear();
                }

                for (const Listed& row : news)
                {
                    rows[row.number] = row;
                }
            };

            set(key);
        };

        events.ended = [this](const std::string& why)
        {
            const auto key = [&]
            {
                viewerEnded = why;
            };

            set(key);
        };

        v = std::make_unique<file_session::ViewerSession>(
            link(false), file_session::ViewerSession::Options
            {
                session,
                machineId,
                keys,
                machine.publicKey
            },
            *transfers, std::move(events));
        v->start();
    }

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

} // namespace filetest
