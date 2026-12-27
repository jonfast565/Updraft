#pragma once
// ipc::Server cases, on each reactor a suite names (io::EventLoop in updraftd here, io::QtReactor in the tray app in
// tests/gui/ipc/tst_qt_ipc), against the std blocking client (updraftctl) and raw sockets that misbehave.
#include "updraft/io/EventLoop.h"
#include "updraft/ipc/AsyncClient.h"
#include "updraft/ipc/Client.h"
#include "updraft/base/AppPaths.h"
#include "updraft/ipc/Server.h"
#include "updraft/ipc/ServerCheck.h"

#include "Test.h"

#include <algorithm>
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
#include "Files.h"
#include "TextOps.h"
#include "Utility.h"
#include <string>

using namespace updraft;
using namespace std::chrono_literals;
using base::Json;

namespace updraft::test::ipc_cases
{

// A reactor and a way to run it until something holds.
class Loop
{
public:
    virtual ~Loop() = default;
    virtual io::Reactor& reactor() = 0;
    virtual void runUntil(const std::function<bool()>& done, int ms) = 0;
};

class StdLoop final : public Loop
{
public:
    io::Reactor& reactor() override { return m_loop; }

    void runUntil(const std::function<bool()>& done, int ms) override
    {
        const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
        std::function<void()> tick = [&]
        {
            if (done() || std::chrono::steady_clock::now() > end)
            {
                return m_loop.stop();
            }

            m_loop.after(5ms, tick);
        };

        m_loop.post(tick);
        m_loop.run();
    }

private:
    io::EventLoop m_loop;
};

// A raw client connection (a Unix socket, or a named pipe on Windows), for peers that do what the real clients never would.
class RawSocket
{
public:
#ifdef _WIN32
    explicit RawSocket(const std::string& path, DWORD access = GENERIC_READ | GENERIC_WRITE)
    {
        m_h = CreateFileA(path.c_str(), access, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    }

    ~RawSocket()
    {
        if (ok())
        {
            CloseHandle(m_h);
        }
    }

    bool ok() const { return m_h != INVALID_HANDLE_VALUE; }

    bool write(const std::string& s)
    {
        DWORD n = 0;
        return WriteFile(m_h, s.data(), DWORD(s.size()), &n, nullptr) && n == s.size();
    }

    // What has arrived, without waiting.
    std::string readSome()
    {
        DWORD avail = 0;

        if (!PeekNamedPipe(m_h, nullptr, 0, nullptr, &avail, nullptr) || avail == 0)
        {
            return {};
        }

        std::string b(avail, '\0');
        DWORD n = 0;

        if (!ReadFile(m_h, b.data(), avail, &n, nullptr))
        {
            return {};
        }

        b.resize(n);
        return b;
    }

    HANDLE handle() const { return m_h; }

private:
    HANDLE m_h = INVALID_HANDLE_VALUE;
#else
    explicit RawSocket(const std::string& path)
    {
        m_fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
        sockaddr_un a{};
        a.sun_family = AF_UNIX;
        std::memcpy(a.sun_path, path.c_str(), path.size() + 1);
        m_ok = ::connect(m_fd, reinterpret_cast<sockaddr*>(&a), sizeof a) == 0;
#ifdef SO_NOSIGPIPE
        const int one = 1;
        ::setsockopt(m_fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
    }

    ~RawSocket() { ::close(m_fd); }

    bool ok() const { return m_ok; }

    bool write(const std::string& s) { return ::send(m_fd, s.data(), s.size(), 0) == ssize_t(s.size()); }

    std::string readSome()
    {
        char buf[256];
        const ssize_t n = ::recv(m_fd, buf, sizeof buf, MSG_DONTWAIT);
        return n > 0 ? std::string(buf, std::size_t(n)) : std::string();
    }

private:
    int m_fd = -1;
    bool m_ok = false;
#endif
};

#ifdef _WIN32
// A pipe's access list in SDDL form, read through a client handle; "" when it cannot be read.
class PipeAcl
{
public:
    static std::string of(const std::string& path)
    {
        const RawSocket c(path, READ_CONTROL | GENERIC_READ);
        PACL dacl = nullptr;
        PSECURITY_DESCRIPTOR sd = nullptr;

        if (!c.ok() || GetSecurityInfo(c.handle(), SE_KERNEL_OBJECT,
                                       DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, nullptr,
                                       nullptr, &dacl, nullptr, &sd) != ERROR_SUCCESS)
        {
            return {};
        }

        LPSTR text = nullptr;
        std::string out;

        if (ConvertSecurityDescriptorToStringSecurityDescriptorA(sd, SDDL_REVISION_1, DACL_SECURITY_INFORMATION, &text,
                                                                 nullptr))
        {
            out = text;
        }

        LocalFree(text);
        LocalFree(sd);
        return out;
    }
};
#endif

// The reactors a suite runs the cases on; each suite defines these.
class Loops
{
public:
    static std::vector<std::string> names();
    static std::unique_ptr<Loop> make(const std::string& name);
};

} // namespace updraft::test::ipc_cases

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
        std::thread worker(
            [&]
            {
                out.emplace(f());
                done = true;
            });
        m_loop->runUntil(
            [&]
            {
                return done.load();
            },
            15000);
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
            m_loop->reactor().after(50ms,
                                    [this]
                                    {
                                        m_server->broadcast("finished", Json::parse(R"({"ok":true})").value());
                                    });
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
        m_server = std::make_unique<ipc::Server>(m_loop->reactor(),
                                                 [this](const std::string& m, const Json& p)
                                                 {
                                                     return handle(m, p);
                                                 });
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
        const auto [ok, failed, events] = served(
            [this]
            {
                ipc::Client c;

                if (!c.connect(m_name, 2000, nullptr))
                {
                    return std::tuple{ std::string("no connection"), std::string(), std::vector<std::string>{} };
                }

                std::vector<std::string> seen;
                c.onEvent(
                    [&](const std::string& name, const Json&)
                    {
                        seen.push_back(name);
                    });
                const ipc::Reply echo = c.call("echo", Json::parse(R"({"x":"y"})").value());
                const ipc::Reply bad = c.call("nope");
                c.call("notify"); // the event comes before the reply on the same connection
                return std::tuple{ echo.failed() ? echo.error : echo.result["x"].asString(), bad.error, seen };
            });
        UPDRAFT_COMPARE(ok, std::string("y"));
        UPDRAFT_COMPARE(failed, std::string("unknown method"));
        UPDRAFT_COMPARE(events, (std::vector<std::string>{ "ping" }));
    }

    void stdClientWaitsForEvents()
    {
        const auto outcome = served(
            [this]
            {
                ipc::Client c;
                c.connect(m_name, 2000, nullptr);
                bool finished = false;
                c.onEvent(
                    [&](const std::string& name, const Json& p)
                    {
                        finished = name == "finished" && p["ok"].asBool();
                    });
                c.call("later");
                return c.wait(
                    [&]
                    {
                        return finished;
                    },
                    5000);
            });
        UPDRAFT_COMPARE(outcome, ipc::Client::Wait::Done);
    }

    void authorizerSeesTheRealPeer()
    {
        std::optional<ipc::Peer> seen;
        m_server->setAuthorizer(
            [&](const std::string& method, const ipc::Peer& p)
            {
                seen = p;
                return method == "echo" ? std::string() : "'" + method + "' needs administrator rights";
            });
        const auto [allowed, refused] = served(
            [this]
            {
                ipc::Client c;
                c.connect(m_name, 2000, nullptr);
                return std::pair{ c.call("echo").failed(), c.call("notify").error };
            });
        REQUIRE(!allowed);
        UPDRAFT_COMPARE(refused, std::string("'notify' needs administrator rights"));
        REQUIRE((seen && seen->known && seen->sameUser));
#ifndef _WIN32
        UPDRAFT_COMPARE(seen->uid, std::int64_t(::geteuid()));
#endif
    }

#ifdef _WIN32
    // The pipe's access list is set when it is created: SYSTEM and the owner, or also authenticated users (0x12019b: read
    // and write, without the right to add an instance of the pipe) for a daemon that serves every user.
    void socketHasItsModeFromTheStart()
    {
        const std::string mine = PipeAcl::of(m_server->path());
        UPDRAFT_COMPARE(mine, std::string("D:P(A;;FA;;;SY)(A;;FA;;;OW)"));
        ipc::Server group(m_loop->reactor(),
                          [](const std::string&, const Json&)
                          {
                              return ipc::Reply::ok();
                          });
        REQUIRE(group.listen(m_name + "-group", true, nullptr));
        ipc::AsyncClient c(m_loop->reactor());
        REQUIRE(c.connect(m_name + "-group", nullptr));
        const std::string owner =
            c.server().admin ? "RC" : "FA"; // an elevated agent's owner has nothing more than other users
        m_loop->runUntil(
            [&]
            {
                return WaitNamedPipeA(group.path().c_str(), 1) != 0;
            },
            5000);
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
        ipc::Server again(m_loop->reactor(),
                          [](const std::string&, const Json&)
                          {
                              return ipc::Reply::ok();
                          });
        std::string err;
        REQUIRE_MESSAGE(again.listen(m_name, false, &err), err.c_str());
        ipc::Server refused(m_loop->reactor(),
                            [](const std::string&, const Json&)
                            {
                                return ipc::Reply::ok();
                            });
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
        ipc::Server group(m_loop->reactor(),
                          [](const std::string&, const Json&)
                          {
                              return ipc::Reply::ok();
                          });
        REQUIRE(group.listen(m_name + "-group", true, nullptr));
        UPDRAFT_COMPARE(::lstat(group.path().c_str(), &st), 0);
        UPDRAFT_COMPARE(int(st.st_mode & 0777), 0770);
        // nothing of the private directory it was bound in is left behind (another suite's may be there for a moment)
        const ::updraft::test::Dir dir(::updraft::test::TextOps::section(m_server->path(), '/', 0, -2));
        REQUIRE(::updraft::test::Wait::until(
            [&]
            {
                return dir.entryList({ ".updraft-*" }, ::updraft::test::Dir::AllEntries | ::updraft::test::Dir::Hidden)
                    .empty();
            }));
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
            sockaddr_un a{};
            a.sun_family = AF_UNIX;
            std::memcpy(a.sun_path, path.c_str(), path.size() + 1);
            UPDRAFT_COMPARE(::bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof a), 0);
            ::close(fd);
        }

        ipc::Server again(m_loop->reactor(),
                          [](const std::string&, const Json&)
                          {
                              return ipc::Reply::ok();
                          });
        std::string err;
        REQUIRE_MESSAGE(again.listen(m_name, false, &err), err.c_str());
        // a regular file is not the server's to delete
        const std::string other = path + "-file";
        ::updraft::test::File f(other);
        REQUIRE(f.open(::updraft::test::File::WriteOnly));
        f.close();
        ipc::Server refused(m_loop->reactor(),
                            [](const std::string&, const Json&)
                            {
                                return ipc::Reply::ok();
                            });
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
        m_loop->runUntil(
            [&]
            {
                got += rude.readSome();
                return got.find('\n') != std::string::npos;
            },
            5000);
        UPDRAFT_COMPARE(got, std::string(R"({"error":"malformed request"})") + "\n");
        m_loop->runUntil(
            [&]
            {
                return m_server->clientCount() == 1;
            },
            2000);
        std::thread writer(
            [&]
            {
                rude.write(std::string(ipc::kMaxLine + 2, 'x'));
            });
        m_loop->runUntil(
            [&]
            {
                return m_server->clientCount() == 0;
            },
            5000);
        writer.join();
        UPDRAFT_COMPARE(m_server->clientCount(), std::size_t(0));
    }

    // A peer that connects and never reads must not make the daemon hold every event for it.
    void aPeerThatStopsReadingIsDropped()
    {
        RawSocket idle(m_server->path());
        REQUIRE(idle.ok());
        m_loop->runUntil(
            [&]
            {
                return m_server->clientCount() == 1;
            },
            2000);
        UPDRAFT_COMPARE(m_server->clientCount(), std::size_t(1));

        const Json big = Json::parse("{\"pad\":\"" + std::string(ipc::kMaxLine / 2, 'p') + "\"}").value();
        for (int i = 0; i < 64 && m_server->clientCount() == 1; ++i)
        {
            m_server->broadcast("noise", big);
            m_loop->runUntil(
                []
                {
                    return false;
                },
                5);
        }

        UPDRAFT_COMPARE(m_server->clientCount(), std::size_t(0));
    }

    void stdClientSeesTheServerGo()
    {
        std::atomic<bool> connected = false;
        std::optional<ipc::Client::Wait> outcome;
        std::thread worker(
            [&]
            {
                ipc::Client c;
                connected = c.connect(m_name, 2000, nullptr) && !c.call("echo").failed();
                outcome = c.wait(
                    []
                    {
                        return false;
                    },
                    5000);
            });
        m_loop->runUntil(
            [&]
            {
                return connected.load();
            },
            5000);
        REQUIRE(connected);
        m_server.reset();
        worker.join();
        UPDRAFT_COMPARE(*outcome, ipc::Client::Wait::Closed);
    }

    // The non-blocking client on the server's own loop, as the agent window runs it.
    void asyncClientCallsAndHearsEvents()
    {
        ipc::AsyncClient c(m_loop->reactor());
        std::vector<std::string> seen;
        c.onEvent(
            [&](const std::string& name, const Json&)
            {
                seen.push_back(name);
            });
        std::string err;
        REQUIRE_MESSAGE(c.connect(m_name, &err), err.c_str());
        std::optional<ipc::Reply> echo, unknown;
        c.call("echo", Json::parse(R"({"x":"y"})").value(),
               [&](ipc::Reply r)
               {
                   echo = std::move(r);
               });
        c.call("nonsense", Json::Object(),
               [&](ipc::Reply r)
               {
                   unknown = std::move(r);
               });
        c.call("notify", Json::Object(), [](ipc::Reply) {});
        const auto heard = [&](const char* n)
        {
            return std::find(seen.begin(), seen.end(), n) != seen.end();
        };

        m_loop->runUntil(
            [&]
            {
                return echo && unknown && heard("ping");
            },
            5000);
        REQUIRE((echo && unknown));
        UPDRAFT_COMPARE(echo->result["x"].asString(), std::string("y"));
        UPDRAFT_COMPARE(unknown->error, std::string("unknown method"));
        REQUIRE(heard("ping"));
        bool finished = false; // an event that comes later, on its own
        c.onEvent(
            [&](const std::string& name, const Json& p)
            {
                finished |= name == "finished" && p["ok"].asBool();
            });
        c.call("later", Json::Object(), [](ipc::Reply) {});
        m_loop->runUntil(
            [&]
            {
                return finished;
            },
            5000);
        REQUIRE(finished);
    }

    // The server goes with a call in flight: the call fails, onClosed runs once, and the client can connect again.
    void asyncClientSeesTheServerGoAndReconnects()
    {
        ipc::AsyncClient c(m_loop->reactor());
        int closed = 0;
        c.onClosed(
            [&]
            {
                ++closed;
            });
        REQUIRE(c.connect(m_name, nullptr));
        std::optional<ipc::Reply> echo;
        c.call("echo", Json::Object(),
               [&](ipc::Reply r)
               {
                   echo = std::move(r);
               });
        m_loop->runUntil(
            [&]
            {
                return echo.has_value();
            },
            5000);
        REQUIRE(echo);
        std::optional<ipc::Reply> lost;
        m_server.reset();
        c.call("echo", Json::Object(),
               [&](ipc::Reply r)
               {
                   lost = std::move(r);
               });
        m_loop->runUntil(
            [&]
            {
                return lost && closed;
            },
            5000);
        REQUIRE(lost);
        UPDRAFT_COMPARE(lost->error, std::string("connection closed"));
        UPDRAFT_COMPARE(closed, 1);
        REQUIRE(!c.connected());
        std::string err;
        REQUIRE(!c.connect(m_name, &err)); // nothing listens now
        REQUIRE(!err.empty());
        std::optional<ipc::Reply> refused; // a call on a closed client fails later, not inside call()
        c.call("echo", Json::Object(),
               [&](ipc::Reply r)
               {
                   refused = std::move(r);
               });
        REQUIRE(!refused);
        m_loop->runUntil(
            [&]
            {
                return refused.has_value();
            },
            5000);
        UPDRAFT_COMPARE(refused->error, std::string("connection closed"));
        m_server = std::make_unique<ipc::Server>(m_loop->reactor(),
                                                 [this](const std::string& m, const Json& p)
                                                 {
                                                     return handle(m, p);
                                                 });
        REQUIRE(m_server->listen(m_name, false, &err));
        REQUIRE(c.connect(m_name, &err));
        std::optional<ipc::Reply> again;
        c.call("echo", Json::parse(R"({"n":2})").value(),
               [&](ipc::Reply r)
               {
                   again = std::move(r);
               });
        m_loop->runUntil(
            [&]
            {
                return again.has_value();
            },
            5000);
        REQUIRE(again);
        UPDRAFT_COMPARE(again->result["n"].asInt(), 2);
    }

    // A client hears who serves the socket from the operating system, and says nothing to the wrong one.
    void clientsCheckWhoServes()
    {
        using ipc::Peer;
        const std::string system = base::AppPaths::ipcSocketName(base::AppPaths::Scope::System),
                          user = base::AppPaths::ipcSocketName(base::AppPaths::Scope::User);
        Peer me, root, other;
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
        m_server->setAuthorizer(
            [&](const std::string&, const Peer& p)
            {
                ++calls;
                seen.push_back(p);
                return std::string();
            });
        std::string err;
        ipc::AsyncClient a(m_loop->reactor());
        a.setServerLookup(
            [&](std::intptr_t)
            {
                return other;
            });
        REQUIRE(!a.connect(m_name, &err));
        REQUIRE_MESSAGE(err.find("another user") != std::string::npos, err);
        ipc::Client c;
        c.setServerLookup(
            [&](std::intptr_t)
            {
                return other;
            });
        REQUIRE(!c.connect(m_name, 1000, &err));
        REQUIRE(!c.connected());
        m_loop->runUntil(
            []
            {
                return false;
            },
            50);
        UPDRAFT_COMPARE(calls, 0);
        a.setServerLookup(&Peer::server); // and the real answer, for a server of this very process
        REQUIRE_MESSAGE(a.connect(m_name, &err), err);
        REQUIRE((a.server().known && (a.server().sameUser || a.server().admin) &&
                 !a.server().user.empty())); // with an administrator's rights Windows gives a pipe to the group
        m_server->setAuthorizer({});
    }

    void strangersAndCrowdsAreHungUpOn()
    {
        bool welcome = false;
        m_server->setAdmission(
            [&](const ipc::Peer&)
            {
                return welcome ? std::string() : std::string("no");
            },
            3, 10);
        std::vector<std::unique_ptr<ipc::AsyncClient>> clients;
        int closed = 0;
        const auto connect = [&]
        {
            auto c = std::make_unique<ipc::AsyncClient>(m_loop->reactor());
            c->onClosed(
                [&]
                {
                    ++closed;
                });
            bool connected = false; // on Windows one at a time waits to be taken
            m_loop->runUntil(
                [&]
                {
                    return connected = connected || c->connect(m_name, nullptr);
                },
                5000);
            REQUIRE(connected);
            clients.push_back(std::move(c));
        };

        for (int i = 0; i < 12; ++i)
        {
            connect(); // within the listen backlog
        }

        m_loop->runUntil(
            [&]
            {
                return closed == 12;
            },
            5000);
        UPDRAFT_COMPARE(closed, 12);
        UPDRAFT_COMPARE(m_server->clientCount(), std::size_t(0));
        welcome = true;
        clients.clear();

        for (int i = 0; i < 6; ++i)
        {
            connect();
        }

        m_loop->runUntil(
            [&]
            {
                return closed == 15;
            },
            5000);
        UPDRAFT_COMPARE(m_server->clientCount(), std::size_t(3)); // each user has a share, no more

        // Strangers take every place there is; whoever owns the machine still gets in.
        clients.clear();
        m_loop->runUntil(
            [&]
            {
                return m_server->clientCount() == 0;
            },
            5000);
        int who = 0;
        bool owner = false;
        m_server->setPeerLookup(
            [&](std::intptr_t)
            {
                ipc::Peer p;
                p.known = true;
                p.admin = owner;
                p.user = owner ? "root" : "user" + std::to_string(++who);
                return p;
            });
        m_server->setAdmission({}, 3, 4, true);
        closed = 0;

        for (int i = 0; i < 6; ++i)
        {
            connect();
        }

        m_loop->runUntil(
            [&]
            {
                return closed == 2;
            },
            5000);
        UPDRAFT_COMPARE(m_server->clientCount(), std::size_t(4));
        owner = true;

        for (int i = 0; i < 5; ++i)
        {
            connect();
        }

        m_loop->runUntil(
            [&]
            {
                return m_server->clientCount() == 9;
            },
            5000);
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
        const std::string name = m_name + "-wide", path = "\\\\.\\pipe\\" + name;
        ipc::Server wide(m_loop->reactor(),
                         [](const std::string&, const Json&)
                         {
                             return ipc::Reply::ok(Json().set("n", 1));
                         });
        std::string err;
        REQUIRE_MESSAGE(wide.listen(name, true, &err), err);
        ipc::AsyncClient c(m_loop->reactor());
        REQUIRE_MESSAGE(c.connect(name, &err), err);
        std::optional<ipc::Reply> r;
        c.call("echo", Json::Object(),
               [&](ipc::Reply x)
               {
                   r = std::move(x);
               });
        m_loop->runUntil(
            [&]
            {
                return r.has_value();
            },
            5000);
        REQUIRE((r && !r->failed()));

        // The rights themselves: authenticated users may read and write, and lack FILE_CREATE_PIPE_INSTANCE.
        const HANDLE h = CreateFileA(path.c_str(), ipc::Client::kPipeAccess, 0, nullptr, OPEN_EXISTING,
                                     SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
        REQUIRE(h != INVALID_HANDLE_VALUE);
        PACL dacl = nullptr;
        PSECURITY_DESCRIPTOR sd = nullptr;
        REQUIRE(GetSecurityInfo(h, SE_KERNEL_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, &dacl, nullptr,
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
        CloseHandle(h);

        if (!c.server().admin)
        {
            UPDRAFT_SKIP("run with administrator rights to try the rest");
        }

        // As a process without administrator rights, try to add an instance. (Opening it with GENERIC_WRITE works: for a client, Windows ignores that right.)
        HANDLE token = nullptr, limited = nullptr;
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
        ipc::Server fake(m_loop->reactor(),
                         [](const std::string&, const Json&)
                         {
                             return ipc::Reply::ok();
                         });
        std::string err;

        if (!fake.listen(system, false, &err))
        {
            UPDRAFT_SKIP("an agent runs here");
        }

        ipc::AsyncClient c(m_loop->reactor());
        const bool connected = c.connect(system, &err);

        if (c.server().admin)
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
        ipc::AsyncClient c(m_loop->reactor());
        bool closed = false;
        c.onClosed(
            [&]
            {
                closed = true;
            });
        REQUIRE(c.connect(m_name, nullptr));
        std::optional<ipc::Reply> echo;
        c.call("echo", Json::Object(),
               [&](ipc::Reply r)
               {
                   echo = std::move(r);
               });
        m_loop->runUntil(
            [&]
            {
                return echo.has_value();
            },
            5000); // connected and known to the server
        Json big = Json::Object();
        big.set("pad", std::string(ipc::kMaxLine, 'x'));
        m_server->broadcast("huge", big);
        m_loop->runUntil(
            [&]
            {
                return closed;
            },
            5000);
        REQUIRE(closed);
    }

    // A callback may destroy the client, with more lines waiting behind the one it handles.
    void asyncClientMayBeDestroyedFromItsCallbacks()
    {
        auto c = std::make_unique<ipc::AsyncClient>(m_loop->reactor());
        int events = 0;
        c->onEvent(
            [&](const std::string&, const Json&)
            {
                ++events;
                c.reset();
            });
        REQUIRE(c->connect(m_name, nullptr));
        c->call("notify", Json::Object(), [](ipc::Reply) {});
        c->call("notify", Json::Object(), [](ipc::Reply) {});
        m_loop->runUntil(
            [&]
            {
                return !c;
            },
            5000);
        REQUIRE(!c);
        UPDRAFT_COMPARE(events, 1);
        m_loop->runUntil(
            []
            {
                return false;
            },
            50); // the rest arrives at nobody
    }
};
