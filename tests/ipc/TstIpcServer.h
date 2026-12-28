// +--------------------------------------------------------------------------------------------------+
// | File:        TstIpcServer.h                                                                      |
// | Description: Test cases for the local IPC server, run on each kind of event loop.                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Loop.h"
#include "Loops.h"
#include "PipeAcl.h"
#include "RawSocket.h"
#include "support/Dir.h"
#include "support/File.h"
#include "support/Rows.h"
#include "support/Sys.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TextOps.h"
#include "support/Wait.h"
#include "updraft/base/AppPaths.h"
#include "updraft/ipc/AsyncClient.h"
#include "updraft/ipc/Client.h"
#include "updraft/ipc/Server.h"
#include "updraft/ipc/ServerCheck.h"

#include <atomic>
#include <optional>
#include <thread>
#ifdef _WIN32
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#else
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#endif
#include <string>
#include <tuple>

// ipc::Server cases, on each reactor a suite names (io::EventLoop in updraftd here, io::QtReactor in the tray app in
// tests/gui/ipc/tst_qt_ipc), against the std blocking client (updraftctl) and raw sockets that misbehave.

using namespace updraft;
using namespace std::chrono_literals;
using base::Json;
using namespace updraft::test::ipc_cases;

class TstIpcServer
{
protected: // tests/gui/ipc adds the Qt client's case on the same fixture
    std::unique_ptr<Loop> m_loop;
    std::unique_ptr<ipc::Server> m_server;
    std::string m_name;

    static std::unique_ptr<Loop> makeLoop()
    {
        UPDRAFT_FETCH(std::string, reactor);
        return Loops::make(reactor);
    }

    // The server answers on this thread's loop, so the blocking client runs aside.
    template <typename F>
    auto served(F f)
    {
        std::optional<decltype(f())> out;
        std::atomic<bool> done = false;

        const auto work = [&]
        {
            out.emplace(f());
            done = true;
        };

        std::thread worker(work);

        const auto isDone = [&]
        {
            return done.load();
        };

        m_loop->runUntil(isDone, 15000);
        worker.join();
        return std::move(*out);
    }

    ipc::Reply handle(const std::string& method, const Json& params)
    {
        if (method == "echo")
        {
            return ipc::Reply::ok(params);
        }

        if (method == "notify")
        {
            m_server->broadcast("ping", Json::parse(R"({"n":1})").value());
            return ipc::Reply::ok();
        }

        if (method == "later")
        {
            const auto callback = [this]
            {
                m_server->broadcast("finished", Json::parse(R"({"ok":true})").value());
            };

            m_loop->reactor().after(50ms, callback);
            return ipc::Reply::ok();
        }

        return ipc::Reply::fail("unknown method");
    }

public:
    void initTestCase_data()
    {
        ::updraft::test::Rows::column("reactor");

        for (const std::string& name : Loops::names())
        {
            ::updraft::test::Rows::newRow(name.c_str()) << name;
        }
    }

    void init()
    {
        m_loop = makeLoop();
        m_name = "updraft-tst-ipcs-" + std::to_string(::updraft::test::Sys::pid());

        const auto onCall = [this](const std::string& m, const Json& p)
        {
            return handle(m, p);
        };

        m_server = std::make_unique<ipc::Server>(m_loop->reactor(), onCall);

        std::string err;

        REQUIRE_MESSAGE(m_server->listen(m_name, false, &err), err.c_str());
    }

    void cleanup()
    {
        m_server.reset();
        m_loop.reset();
    }

    void stdClientCalls()
    {
        const auto callAll = [this]
        {
            ipc::Client client;

            if (!client.connect(m_name, 2000, nullptr))
            {
                return std::tuple{ std::string("no connection"), std::string(), std::vector<std::string>{} };
            }

            std::vector<std::string> seen;

            const auto onEvent = [&](const std::string& name, const Json&)
            {
                seen.push_back(name);
            };

            client.onEvent(onEvent);

            const ipc::Reply echo = client.call("echo", Json::parse(R"({"x":"y"})").value());
            const ipc::Reply bad = client.call("nope");

            client.call("notify"); // the event comes before the reply on the same connection
            return std::tuple{ echo.failed() ? echo.error : echo.result["x"].asString(), bad.error, seen };
        };

        const auto [ok, failed, events] = served(callAll);

        UPDRAFT_COMPARE(ok, std::string("y"));
        UPDRAFT_COMPARE(failed, std::string("unknown method"));
        UPDRAFT_COMPARE(events, (std::vector<std::string>{ "ping" }));
    }

    void stdClientWaitsForEvents()
    {
        const auto call = [this]
        {
            ipc::Client client;

            client.connect(m_name, 2000, nullptr);

            bool finished = false;

            const auto onEvent = [&](const std::string& name, const Json& p)
            {
                finished = name == "finished" && p["ok"].asBool();
            };

            client.onEvent(onEvent);
            client.call("later");

            const auto body = [&]
            {
                return finished;
            };

            return client.wait(body, 5000);
        };

        const auto outcome = served(call);

        UPDRAFT_COMPARE(outcome, ipc::Client::Wait::Done);
    }

    void authorizerSeesTheRealPeer()
    {
        std::optional<ipc::Peer> seen;

        const auto authorizer = [&](const std::string& method, const ipc::Peer& p)
        {
            seen = p;
            return method == "echo" ? std::string() : "'" + method + "' needs administrator rights";
        };

        m_server->setAuthorizer(authorizer);

        const auto call = [this]
        {
            ipc::Client client;

            client.connect(m_name, 2000, nullptr);
            return std::pair{ client.call("echo").failed(), client.call("notify").error };
        };

        const auto [allowed, refused] = served(call);

        REQUIRE(!allowed);
        UPDRAFT_COMPARE(refused, std::string("'notify' needs administrator rights"));
        REQUIRE((seen && seen->known && seen->sameUser));
#ifndef _WIN32
        UPDRAFT_COMPARE(seen->uid, std::int64_t(::geteuid()));
#endif
    }

#ifdef _WIN32
    // The pipe's access list is set when it is created: SYSTEM and the owner, or also authenticated users (0x12019b:
    // read and write, without the right to add an instance of the pipe) for a daemon that serves every user.
    void socketHasItsModeFromTheStart()
    {
        const std::string mine = PipeAcl::of(m_server->path());

        UPDRAFT_COMPARE(mine, std::string("D:P(A;;FA;;;SY)(A;;FA;;;OW)"));

        const auto handler = [](const std::string&, const Json&)
        {
            return ipc::Reply::ok();
        };

        ipc::Server group(m_loop->reactor(), handler);

        REQUIRE(group.listen(m_name + "-group", true, nullptr));

        ipc::AsyncClient client(m_loop->reactor());

        REQUIRE(client.connect(m_name + "-group", nullptr));

        const std::string owner =
            client.server().admin ? "RC" : "FA"; // an elevated agent's owner has nothing more than other users

        const auto done = [&]
        {
            return WaitNamedPipeA(group.path().c_str(), 1) != 0;
        };

        m_loop->runUntil(done, 5000);
        UPDRAFT_COMPARE(PipeAcl::of(group.path()),
                        "D:P(A;;FA;;;SY)(A;;FA;;;BA)(A;;" + owner + ";;;OW)(A;;0x12019b;;;AU)");
    }

    // A pipe goes with its server, and a second server is refused the name while the first holds it.
    void staleSocketsAreReplacedOtherFilesAreNot()
    {
        const std::string path = m_server->path();

        m_server.reset();

        RawSocket probe(path);

        REQUIRE(!probe.ok());

        const auto handler = [](const std::string&, const Json&)
        {
            return ipc::Reply::ok();
        };

        ipc::Server again(m_loop->reactor(), handler);
        std::string err;

        REQUIRE_MESSAGE(again.listen(m_name, false, &err), err.c_str());

        const auto answerOk = [](const std::string&, const Json&)
        {
            return ipc::Reply::ok();
        };

        ipc::Server refused(m_loop->reactor(), answerOk);

        REQUIRE(!refused.listen(m_name, false, &err));
        REQUIRE_MESSAGE(err.find("cannot create") != std::string::npos, err.c_str());
    }
#else
    void socketHasItsModeFromTheStart()
    {
        struct stat st{};

        UPDRAFT_COMPARE(::lstat(m_server->path().c_str(), &st), 0);
        REQUIRE(S_ISSOCK(st.st_mode));
        UPDRAFT_COMPARE(int(st.st_mode & 0777), 0700);

        const auto handler = [](const std::string&, const Json&)
        {
            return ipc::Reply::ok();
        };

        ipc::Server group(m_loop->reactor(), handler);

        REQUIRE(group.listen(m_name + "-group", true, nullptr));
        UPDRAFT_COMPARE(::lstat(group.path().c_str(), &st), 0);
        UPDRAFT_COMPARE(int(st.st_mode & 0777), 0770);

        // nothing of the private directory it was bound in is left behind (another suite's may be there for a moment)
        const ::updraft::test::Dir dir(::updraft::test::TextOps::section(m_server->path(), '/', 0, -2));

        const auto done = [&]
        {
            return dir.entryList({ ".updraft-*" }, ::updraft::test::Dir::AllEntries | ::updraft::test::Dir::Hidden)
                .empty();
        };

        REQUIRE(::updraft::test::Wait::until(done));
    }

    void staleSocketsAreReplacedOtherFilesAreNot()
    {
        const std::string path = m_server->path();

        m_server.reset();

        RawSocket probe(path);

        REQUIRE(!probe.ok()); // closing removed the socket

        // a socket file left behind by a daemon that died
        {
            const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
            sockaddr_un address{};
            address.sun_family = AF_UNIX;

            std::memcpy(address.sun_path, path.c_str(), path.size() + 1);
            UPDRAFT_COMPARE(::bind(fd, reinterpret_cast<sockaddr*>(&address), sizeof address), 0);
            ::close(fd);
        }

        const auto handler = [](const std::string&, const Json&)
        {
            return ipc::Reply::ok();
        };

        ipc::Server again(m_loop->reactor(), handler);
        std::string err;

        REQUIRE_MESSAGE(again.listen(m_name, false, &err), err.c_str());

        // a regular file is not the server's to delete
        const std::string other = path + "-file";
        ::updraft::test::File f(other);

        REQUIRE(f.open(::updraft::test::File::WriteOnly));
        f.close();

        const auto answerOk = [](const std::string&, const Json&)
        {
            return ipc::Reply::ok();
        };

        ipc::Server refused(m_loop->reactor(), answerOk);

        REQUIRE(!refused.listen(other, false, &err));
        REQUIRE_MESSAGE(err.find("not a socket") != std::string::npos, err.c_str());
        REQUIRE(f.exists());
        f.remove();
    }
#endif

    void malformedIsAnsweredOverlongIsDropped()
    {
        RawSocket rude(m_server->path());

        REQUIRE(rude.ok());
        REQUIRE(rude.write("{\"id\":1}\n"));

        std::string got;

        const auto done = [&]
        {
            got += rude.readSome();
            return got.find('\n') != std::string::npos;
        };

        m_loop->runUntil(done, 5000);
        UPDRAFT_COMPARE(got, std::string(R"({"error":"malformed request"})") + "\n");

        const auto hasOneClient = [&]
        {
            return m_server->clientCount() == 1;
        };

        m_loop->runUntil(hasOneClient, 2000);

        const auto work = [&]
        {
            rude.write(std::string(ipc::kMaxLine + 2, 'x'));
        };

        std::thread writer(work);

        const auto hasNoClient = [&]
        {
            return m_server->clientCount() == 0;
        };

        m_loop->runUntil(hasNoClient, 5000);
        writer.join();
        UPDRAFT_COMPARE(m_server->clientCount(), std::size_t(0));
    }

    // A peer that connects and never reads must not make the daemon hold every event for it.
    void aPeerThatStopsReadingIsDropped()
    {
        RawSocket idle(m_server->path());

        REQUIRE(idle.ok());

        const auto done = [&]
        {
            return m_server->clientCount() == 1;
        };

        m_loop->runUntil(done, 2000);
        UPDRAFT_COMPARE(m_server->clientCount(), std::size_t(1));

        const Json big = Json::parse("{\"pad\":\"" + std::string(ipc::kMaxLine / 2, 'p') + "\"}").value();
        for (int i = 0; i < 64 && m_server->clientCount() == 1; ++i)
        {
            m_server->broadcast("noise", big);

            const auto never = []
            {
                return false;
            };

            m_loop->runUntil(never, 5);
        }

        UPDRAFT_COMPARE(m_server->clientCount(), std::size_t(0));
    }

    void stdClientSeesTheServerGo()
    {
        std::atomic<bool> connected = false;
        std::optional<ipc::Client::Wait> outcome;

        const auto work = [&]
        {
            ipc::Client client;

            connected = client.connect(m_name, 2000, nullptr) && !client.call("echo").failed();

            const auto body = []
            {
                return false;
            };

            outcome = client.wait(body, 5000);
        };

        std::thread worker(work);

        const auto done = [&]
        {
            return connected.load();
        };

        m_loop->runUntil(done, 5000);
        REQUIRE(connected);
        m_server.reset();
        worker.join();
        UPDRAFT_COMPARE(*outcome, ipc::Client::Wait::Closed);
    }

    // The non-blocking client on the server's own loop, as the agent window runs it.
    void asyncClientCallsAndHearsEvents()
    {
        ipc::AsyncClient client(m_loop->reactor());
        std::vector<std::string> seen;

        const auto onEvent = [&](const std::string& name, const Json&)
        {
            seen.push_back(name);
        };

        client.onEvent(onEvent);

        std::string err;

        REQUIRE_MESSAGE(client.connect(m_name, &err), err.c_str());

        std::optional<ipc::Reply> echo;
        std::optional<ipc::Reply> unknown;

        const auto body = [&](ipc::Reply r)
        {
            echo = std::move(r);
        };

        client.call("echo", Json::parse(R"({"x":"y"})").value(), body);

        const auto keepUnknown = [&](ipc::Reply r)
        {
            unknown = std::move(r);
        };

        client.call("nonsense", Json::Object(), keepUnknown);

        const auto ignoreAnswer = [](ipc::Reply) {};

        client.call("notify", Json::Object(), ignoreAnswer);

        const auto heard = [&](const char* n)
        {
            return std::ranges::find(seen, n) != seen.end();
        };

        const auto done = [&]
        {
            return echo && unknown && heard("ping");
        };

        m_loop->runUntil(done, 5000);
        REQUIRE((echo && unknown));
        UPDRAFT_COMPARE(echo->result["x"].asString(), std::string("y"));
        UPDRAFT_COMPARE(unknown->error, std::string("unknown method"));
        REQUIRE(heard("ping"));

        bool finished = false; // an event that comes later, on its own

        const auto onFinished = [&](const std::string& name, const Json& p)
        {
            finished |= name == "finished" && p["ok"].asBool();
        };

        client.onEvent(onFinished);

        const auto ignoreLater = [](ipc::Reply) {};

        client.call("later", Json::Object(), ignoreLater);

        const auto isFinished = [&]
        {
            return finished;
        };

        m_loop->runUntil(isFinished, 5000);
        REQUIRE(finished);
    }

    // The server goes with a call in flight: the call fails, onClosed runs once, and the client can connect again.
    void asyncClientSeesTheServerGoAndReconnects()
    {
        ipc::AsyncClient client(m_loop->reactor());
        int closed = 0;

        const auto onClosed = [&]
        {
            ++closed;
        };

        client.onClosed(onClosed);
        REQUIRE(client.connect(m_name, nullptr));

        std::optional<ipc::Reply> echo;

        const auto body = [&](ipc::Reply r)
        {
            echo = std::move(r);
        };

        client.call("echo", Json::Object(), body);

        const auto done = [&]
        {
            return echo.has_value();
        };

        m_loop->runUntil(done, 5000);
        REQUIRE(echo);

        std::optional<ipc::Reply> lost;

        m_server.reset();

        const auto keepLost = [&](ipc::Reply r)
        {
            lost = std::move(r);
        };

        client.call("echo", Json::Object(), keepLost);

        const auto isLostAndClosed = [&]
        {
            return lost && closed;
        };

        m_loop->runUntil(isLostAndClosed, 5000);
        REQUIRE(lost);
        UPDRAFT_COMPARE(lost->error, std::string("connection closed"));
        UPDRAFT_COMPARE(closed, 1);
        REQUIRE(!client.connected());

        std::string err;

        REQUIRE(!client.connect(m_name, &err)); // nothing listens now
        REQUIRE(!err.empty());

        std::optional<ipc::Reply> refused; // a call on a closed client fails later, not inside call()

        const auto keepRefused = [&](ipc::Reply r)
        {
            refused = std::move(r);
        };

        client.call("echo", Json::Object(), keepRefused);
        REQUIRE(!refused);

        const auto isRefused = [&]
        {
            return refused.has_value();
        };

        m_loop->runUntil(isRefused, 5000);
        UPDRAFT_COMPARE(refused->error, std::string("connection closed"));

        const auto onCall = [this](const std::string& m, const Json& p)
        {
            return handle(m, p);
        };

        m_server = std::make_unique<ipc::Server>(m_loop->reactor(), onCall);
        REQUIRE(m_server->listen(m_name, false, &err));
        REQUIRE(client.connect(m_name, &err));

        std::optional<ipc::Reply> again;

        const auto keepAgain = [&](ipc::Reply r)
        {
            again = std::move(r);
        };

        client.call("echo", Json::parse(R"({"n":2})").value(), keepAgain);

        const auto hasAnswerAgain = [&]
        {
            return again.has_value();
        };

        m_loop->runUntil(hasAnswerAgain, 5000);
        REQUIRE(again);
        UPDRAFT_COMPARE(again->result["n"].asInt(), 2);
    }

    // A client hears who serves the socket from the operating system, and says nothing to the wrong one.
    void clientsCheckWhoServes()
    {
        using ipc::Peer;
        const std::string system = base::AppPaths::ipcSocketName(base::AppPaths::Scope::System);
        const std::string user = base::AppPaths::ipcSocketName(base::AppPaths::Scope::User);
        Peer me;
        Peer root;
        Peer other;
        me.known = me.sameUser = root.known = root.admin = other.known = true;

        for (const std::string& name : { system, ipc::Client::deskName(system) })
        {
            REQUIRE(ipc::ServerCheck::refusal(name, root).empty());
            REQUIRE(!ipc::ServerCheck::refusal(name, me)
                         .empty()); // a program of the user's where the system's agent should be
            REQUIRE(!ipc::ServerCheck::refusal(name, other).empty());
        }

        for (const std::string& name : { user, ipc::Client::deskName(user), std::string("custom") })
        {
            REQUIRE(ipc::ServerCheck::refusal(name, me).empty());
            REQUIRE(!ipc::ServerCheck::refusal(name, other).empty());
            REQUIRE(!ipc::ServerCheck::refusal(name, Peer{}).empty());
        }

        int calls = 0;
        std::vector<Peer> seen;

        const auto authorizer = [&](const std::string&, const Peer& p)
        {
            ++calls;
            seen.push_back(p);
            return std::string();
        };

        m_server->setAuthorizer(authorizer);

        std::string err;
        ipc::AsyncClient client(m_loop->reactor());

        const auto serverLookup = [&](std::intptr_t)
        {
            return other;
        };

        client.setServerLookup(serverLookup);
        REQUIRE(!client.connect(m_name, &err));
        REQUIRE_MESSAGE(err.find("another user") != std::string::npos, err);

        ipc::Client currentClient;

        const auto otherServer = [&](std::intptr_t)
        {
            return other;
        };

        currentClient.setServerLookup(otherServer);
        REQUIRE(!currentClient.connect(m_name, 1000, &err));
        REQUIRE(!currentClient.connected());

        const auto done = []
        {
            return false;
        };

        m_loop->runUntil(done, 50);
        UPDRAFT_COMPARE(calls, 0);
        client.setServerLookup(&Peer::server); // and the real answer, for a server of this very process
        REQUIRE_MESSAGE(client.connect(m_name, &err), err);
        REQUIRE((client.server().known && (client.server().sameUser || client.server().admin) &&
                 !client.server().user.empty())); // with an administrator's rights Windows gives a pipe to the group
        m_server->setAuthorizer({});
    }

    void strangersAndCrowdsAreHungUpOn()
    {
        bool welcome = false;

        const auto admission = [&](const ipc::Peer&)
        {
            return welcome ? std::string() : std::string("no");
        };

        m_server->setAdmission(admission, 3, 10);

        std::vector<std::unique_ptr<ipc::AsyncClient>> clients;
        int closed = 0;

        const auto connect = [&]
        {
            auto client = std::make_unique<ipc::AsyncClient>(m_loop->reactor());

            const auto onClosed = [&]
            {
                ++closed;
            };

            client->onClosed(onClosed);

            bool connected = false; // on Windows one at a time waits to be taken

            const auto done = [&]
            {
                return connected = connected || client->connect(m_name, nullptr);
            };

            m_loop->runUntil(done, 5000);
            REQUIRE(connected);
            clients.push_back(std::move(client));
        };

        for (int i = 0; i < 12; ++i)
        {
            connect(); // within the listen backlog
        }

        const auto areTwelveClosed = [&]
        {
            return closed == 12;
        };

        m_loop->runUntil(areTwelveClosed, 5000);
        UPDRAFT_COMPARE(closed, 12);
        UPDRAFT_COMPARE(m_server->clientCount(), std::size_t(0));
        welcome = true;
        clients.clear();

        for (int i = 0; i < 6; ++i)
        {
            connect();
        }

        const auto areAllClosed = [&]
        {
            return closed == 15;
        };

        m_loop->runUntil(areAllClosed, 5000);
        UPDRAFT_COMPARE(m_server->clientCount(), std::size_t(3)); // each user has a share, no more

        // Strangers take every place there is; whoever owns the machine still gets in.
        clients.clear();

        const auto hasNoClient = [&]
        {
            return m_server->clientCount() == 0;
        };

        m_loop->runUntil(hasNoClient, 5000);

        int who = 0;
        bool owner = false;

        const auto peerLookup = [&](std::intptr_t)
        {
            ipc::Peer peer;
            peer.known = true;
            peer.admin = owner;
            peer.user = owner ? "root" : "user" + std::to_string(++who);

            return peer;
        };

        m_server->setPeerLookup(peerLookup);
        m_server->setAdmission({}, 3, 4, true);
        closed = 0;

        for (int i = 0; i < 6; ++i)
        {
            connect();
        }

        const auto areTwoClosed = [&]
        {
            return closed == 2;
        };

        m_loop->runUntil(areTwoClosed, 5000);
        UPDRAFT_COMPARE(m_server->clientCount(), std::size_t(4));
        owner = true;

        for (int i = 0; i < 5; ++i)
        {
            connect();
        }

        const auto hasNineClients = [&]
        {
            return m_server->clientCount() == 9;
        };

        m_loop->runUntil(hasNineClients, 5000);
        UPDRAFT_COMPARE(m_server->clientCount(), std::size_t(9));
        m_server->setPeerLookup(&ipc::Peer::of);
        m_server->setAdmission({}, 0, 0);
    }

    void bareNamesInSharedFoldersAreRefused()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("pipes have no folder");
#else
        const char* before = std::getenv("TMPDIR");
        const std::string kept = before ? before : "";

        ::setenv("TMPDIR", "/tmp", 1);
        REQUIRE(!ipc::ServerCheck::nameProblem("updraft").empty());
        REQUIRE(ipc::ServerCheck::nameProblem("/tmp/updraft").empty()); // said in full: the owner's own choice

        const ::updraft::test::TempDir own;

        ::setenv("TMPDIR", own.path().c_str(), 1);
        REQUIRE(ipc::ServerCheck::nameProblem("updraft").empty());

        if (before)
        {
            ::setenv("TMPDIR", kept.c_str(), 1);
        }
        else
        {
            ::unsetenv("TMPDIR");
        }
#endif
    }

#ifdef _WIN32
    // The pipe of a machine-wide agent: an ordinary client works,
    // and nobody but the system may add an instance of it.
    void windowsPipeRights()
    {
        const std::string name = m_name + "-wide";
        const std::string path = "\\\\.\\pipe\\" + name;

        const auto handler = [](const std::string&, const Json&)
        {
            return ipc::Reply::ok(Json().set("n", 1));
        };

        ipc::Server wide(m_loop->reactor(), handler);
        std::string err;

        REQUIRE_MESSAGE(wide.listen(name, true, &err), err);

        ipc::AsyncClient client(m_loop->reactor());

        REQUIRE_MESSAGE(client.connect(name, &err), err);

        std::optional<ipc::Reply> reply;

        const auto body = [&](ipc::Reply x)
        {
            reply = std::move(x);
        };

        client.call("echo", Json::Object(), body);

        const auto done = [&]
        {
            return reply.has_value();
        };

        m_loop->runUntil(done, 5000);
        REQUIRE((reply && !reply->failed()));

        // The rights themselves: authenticated users may read and write, and lack FILE_CREATE_PIPE_INSTANCE.
        const HANDLE handle = CreateFileA(path.c_str(), ipc::Client::kPipeAccess, 0, nullptr, OPEN_EXISTING,
                                          SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);

        REQUIRE(handle != INVALID_HANDLE_VALUE);

        PACL dacl = nullptr;
        PSECURITY_DESCRIPTOR sd = nullptr;

        REQUIRE(GetSecurityInfo(handle, SE_KERNEL_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, &dacl, nullptr,
                                &sd) == ERROR_SUCCESS);

        bool found = false;

        for (DWORD i = 0; i < dacl->AceCount; ++i)
        {
            ACCESS_ALLOWED_ACE* ace = nullptr;

            REQUIRE(GetAce(dacl, i, reinterpret_cast<void**>(&ace)));

            if (!IsWellKnownSid(reinterpret_cast<PSID>(&ace->SidStart), WinAuthenticatedUserSid))
            {
                continue;
            }

            found = true;
            UPDRAFT_COMPARE(ace->Mask & 0x4u, 0u);
            UPDRAFT_COMPARE(ace->Mask & 0x3u, 0x3u);
        }

        REQUIRE(found);
        LocalFree(sd);
        CloseHandle(handle);

        if (!client.server().admin)
        {
            UPDRAFT_SKIP("run with administrator rights to try the rest");
        }

        // As a process without administrator rights, try to add an instance. (Opening it with GENERIC_WRITE works: for
        // a client, Windows ignores that right.)
        HANDLE token = nullptr;
        HANDLE limited = nullptr;
        BYTE sid[SECURITY_MAX_SID_SIZE];
        DWORD size = sizeof sid;

        REQUIRE(CreateWellKnownSid(WinBuiltinAdministratorsSid, nullptr, sid, &size));
        REQUIRE(OpenProcessToken(GetCurrentProcess(),
                                 TOKEN_DUPLICATE | TOKEN_QUERY | TOKEN_IMPERSONATE | TOKEN_ASSIGN_PRIMARY, &token));

        std::vector<BYTE> user(1024); // the pipe's owner may be the account itself, whose rights are full

        REQUIRE(GetTokenInformation(token, TokenUser, user.data(), DWORD(user.size()), &size));

        SID_AND_ATTRIBUTES drop[] =
        {
            {
                sid,
                0
            },
            {
                reinterpret_cast<TOKEN_USER*>(user.data())->User.Sid,
                0
            }
        };

        REQUIRE(CreateRestrictedToken(token, DISABLE_MAX_PRIVILEGE, 2, drop, 0, nullptr, 0, nullptr, &limited));

        HANDLE as = nullptr;

        REQUIRE(DuplicateTokenEx(limited, TOKEN_IMPERSONATE | TOKEN_QUERY, nullptr, SecurityImpersonation,
                                 TokenImpersonation, &as));
        REQUIRE(SetThreadToken(nullptr, as));

        const HANDLE another = CreateNamedPipeA(path.c_str(), PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE,
                                                PIPE_UNLIMITED_INSTANCES, 0, 0, 0, nullptr);
        const DWORD why = GetLastError();

        RevertToSelf();

        for (const HANDLE x : { token, limited, as })
        {
            CloseHandle(x);
        }

        REQUIRE(another == INVALID_HANDLE_VALUE);
        UPDRAFT_COMPARE(why, DWORD(ERROR_ACCESS_DENIED));
    }

    // A pipe this ordinary user made, under the name of the machine-wide agent: refused by its owner alone.
    void windowsPipeOfTheWrongAccountIsRefused()
    {
        const std::string system = base::AppPaths::ipcSocketName(base::AppPaths::Scope::System) + "-desk";

        const auto handler = [](const std::string&, const Json&)
        {
            return ipc::Reply::ok();
        };

        ipc::Server fake(m_loop->reactor(), handler);
        std::string err;

        if (!fake.listen(system, false, &err))
        {
            UPDRAFT_SKIP("an agent runs here");
        }

        ipc::AsyncClient client(m_loop->reactor());
        const bool connected = client.connect(system, &err);

        if (client.server().admin)
        {
            UPDRAFT_SKIP("this test runs with administrator rights, so its pipe is the system's");
        }

        REQUIRE(!connected);
        REQUIRE_MESSAGE(err.find("not served by the system") != std::string::npos, err);
    }
#endif

    // A line from the server longer than kMaxLine closes the connection rather than growing the buffer.
    void asyncClientDropsAnOverlongLine()
    {
        ipc::AsyncClient client(m_loop->reactor());
        bool closed = false;

        const auto onClosed = [&]
        {
            closed = true;
        };

        client.onClosed(onClosed);
        REQUIRE(client.connect(m_name, nullptr));

        std::optional<ipc::Reply> echo;

        const auto body = [&](ipc::Reply r)
        {
            echo = std::move(r);
        };

        client.call("echo", Json::Object(), body);

        const auto done = [&]
        {
            return echo.has_value();
        };

        m_loop->runUntil(done,
                         5000); // connected and known to the server

        Json big = Json::Object();

        big.set("pad", std::string(ipc::kMaxLine, 'x'));
        m_server->broadcast("huge", big);

        const auto isClosed = [&]
        {
            return closed;
        };

        m_loop->runUntil(isClosed, 5000);
        REQUIRE(closed);
    }

    // A callback may destroy the client, with more lines waiting behind the one it handles.
    void asyncClientMayBeDestroyedFromItsCallbacks()
    {
        auto client = std::make_unique<ipc::AsyncClient>(m_loop->reactor());
        int events = 0;

        const auto name = [&](const std::string&, const Json&)
        {
            ++events;
            client.reset();
        };

        client->onEvent(name);
        REQUIRE(client->connect(m_name, nullptr));

        const auto body = [](ipc::Reply) {};

        client->call("notify", Json::Object(), body);

        const auto ignoreAnswer = [](ipc::Reply) {};

        client->call("notify", Json::Object(), ignoreAnswer);

        const auto done = [&]
        {
            return !client;
        };

        m_loop->runUntil(done, 5000);
        REQUIRE(!client);
        UPDRAFT_COMPARE(events, 1);

        const auto never = []
        {
            return false;
        };

        m_loop->runUntil(never,
                         50); // the rest arrives at nobody
    }
};
