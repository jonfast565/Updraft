// ipc::Server on both reactors it runs on (io::EventLoop in updraftd, io::QtReactor in the tray app), against the std
// blocking client (updraftctl), the Qt client (the agent window) and raw sockets that misbehave.
#include "updraft/io/EventLoop.h"
#include "updraft/io/QtReactor.h"
#include "updraft/ipc/Client.h"
#include "updraft/ipc/Server.h"
#include "updraft/ipc_qt/QtIpc.h"

#include <QtTest>

#include <atomic>
#include <thread>

#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

using namespace updraft;
using namespace std::chrono_literals;
using base::Json;

namespace {

// A reactor and a way to run it until something holds.
class Loop {
public:
    virtual ~Loop() = default;
    virtual io::Reactor &reactor() = 0;
    virtual void runUntil(const std::function<bool()> &done, int ms) = 0;
};

class QtLoop final : public Loop {
public:
    io::Reactor &reactor() override { return m_reactor; }
    void runUntil(const std::function<bool()> &done, int ms) override
    {
        QElapsedTimer t;
        t.start();
        while (!done() && t.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }

private:
    io::QtReactor m_reactor;
};

class StdLoop final : public Loop {
public:
    io::Reactor &reactor() override { return m_loop; }
    void runUntil(const std::function<bool()> &done, int ms) override
    {
        const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
        std::function<void()> tick = [&] {
            if (done() || std::chrono::steady_clock::now() > end) return m_loop.stop();
            m_loop.after(5ms, tick);
        };
        m_loop.post(tick);
        m_loop.run();
    }

private:
    io::EventLoop m_loop;
};

// A raw client socket, for peers that do what the real clients never would.
class RawSocket {
public:
    explicit RawSocket(const std::string &path)
    {
        m_fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
        sockaddr_un a{};
        a.sun_family = AF_UNIX;
        std::memcpy(a.sun_path, path.c_str(), path.size() + 1);
        m_ok = ::connect(m_fd, reinterpret_cast<sockaddr *>(&a), sizeof a) == 0;
#ifdef SO_NOSIGPIPE
        const int one = 1;
        ::setsockopt(m_fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
    }
    ~RawSocket() { ::close(m_fd); }
    bool ok() const { return m_ok; }
    bool write(const std::string &s) { return ::send(m_fd, s.data(), s.size(), 0) == ssize_t(s.size()); }
    int fd() const { return m_fd; }

private:
    int m_fd = -1;
    bool m_ok = false;
};

} // namespace

class TstIpcServer : public QObject {
    Q_OBJECT
    std::unique_ptr<Loop> m_loop;
    std::unique_ptr<ipc::Server> m_server;
    std::string m_name;

    static std::unique_ptr<Loop> makeLoop()
    {
        QFETCH_GLOBAL(QString, reactor);
        if (reactor == "qt") return std::make_unique<QtLoop>();
        return std::make_unique<StdLoop>();
    }

    // The server answers on this thread's loop, so the blocking client runs aside.
    template <typename F>
    auto served(F f)
    {
        std::optional<decltype(f())> out;
        std::atomic<bool> done = false;
        std::thread worker([&] { out.emplace(f()); done = true; });
        m_loop->runUntil([&] { return done.load(); }, 15000);
        worker.join();
        return std::move(*out);
    }

    ipc::Reply handle(const std::string &method, const Json &params)
    {
        if (method == "echo") return ipc::Reply::ok(params);
        if (method == "notify") {
            m_server->broadcast("ping", Json::parse(R"({"n":1})").value());
            return ipc::Reply::ok();
        }
        if (method == "later") {
            m_loop->reactor().after(50ms, [this] { m_server->broadcast("finished", Json::parse(R"({"ok":true})").value()); });
            return ipc::Reply::ok();
        }
        return ipc::Reply::fail("unknown method");
    }

private slots:
    void initTestCase_data()
    {
        QTest::addColumn<QString>("reactor");
        QTest::newRow("eventloop") << QStringLiteral("eventloop");
        QTest::newRow("qt") << QStringLiteral("qt");
    }

    void init()
    {
        m_loop = makeLoop();
        m_name = "updraft-tst-ipcs-" + std::to_string(QCoreApplication::applicationPid());
        m_server = std::make_unique<ipc::Server>(m_loop->reactor(), [this](const std::string &m, const Json &p) { return handle(m, p); });
        std::string err;
        QVERIFY2(m_server->listen(m_name, false, &err), err.c_str());
    }

    void cleanup()
    {
        m_server.reset();
        m_loop.reset();
    }

    void stdClientCalls()
    {
        const auto [ok, failed, events] = served([this] {
            ipc::Client c;
            if (!c.connect(m_name, 2000, nullptr)) return std::tuple{std::string("no connection"), std::string(), std::vector<std::string>{}};
            std::vector<std::string> seen;
            c.onEvent([&](const std::string &name, const Json &) { seen.push_back(name); });
            const ipc::Reply echo = c.call("echo", Json::parse(R"({"x":"y"})").value());
            const ipc::Reply bad = c.call("nope");
            c.call("notify");   // the event comes before the reply on the same connection
            return std::tuple{echo.failed() ? echo.error : echo.result["x"].asString(), bad.error, seen};
        });
        QCOMPARE(ok, std::string("y"));
        QCOMPARE(failed, std::string("unknown method"));
        QCOMPARE(events, (std::vector<std::string>{"ping"}));
    }

    void stdClientWaitsForEvents()
    {
        const auto outcome = served([this] {
            ipc::Client c;
            c.connect(m_name, 2000, nullptr);
            bool finished = false;
            c.onEvent([&](const std::string &name, const Json &p) { finished = name == "finished" && p["ok"].asBool(); });
            c.call("later");
            return c.wait([&] { return finished; }, 5000);
        });
        QCOMPARE(outcome, ipc::Client::Wait::Done);
    }

    // What the agent window does against updraftd.
    void qtClientCallsAndHearsEvents()
    {
        QFETCH_GLOBAL(QString, reactor);
        if (reactor != "qt") QSKIP("the Qt client runs on a Qt loop");
        ipc_qt::IpcClient c;
        QStringList seen;
        connect(&c, &ipc_qt::IpcClient::event, this, [&](const QString &name, const QJsonObject &) { seen << name; });
        c.connectTo(QString::fromStdString(m_name));
        QVERIFY(c.waitConnected(2000));
        std::optional<ipc_qt::Reply> echo;
        c.call("echo", {{"x", "y"}}, [&](ipc_qt::Reply r) { echo = std::move(r); });
        c.call("notify", {}, [](ipc_qt::Reply) {});
        QTRY_VERIFY(echo && seen.contains("ping"));
        QCOMPARE(echo->result.value("x").toString(), QStringLiteral("y"));
    }

    void authorizerSeesTheRealPeer()
    {
        std::optional<ipc::Peer> seen;
        m_server->setAuthorizer([&](const std::string &method, const ipc::Peer &p) {
            seen = p;
            return method == "echo" ? std::string() : "'" + method + "' needs administrator rights";
        });
        const auto [allowed, refused] = served([this] {
            ipc::Client c;
            c.connect(m_name, 2000, nullptr);
            return std::pair{c.call("echo").failed(), c.call("notify").error};
        });
        QVERIFY(!allowed);
        QCOMPARE(refused, std::string("'notify' needs administrator rights"));
        QVERIFY(seen && seen->known && seen->sameUser);
        QCOMPARE(seen->uid, std::int64_t(::geteuid()));
    }

    void socketHasItsModeFromTheStart()
    {
        struct stat st{};
        QCOMPARE(::lstat(m_server->path().c_str(), &st), 0);
        QVERIFY(S_ISSOCK(st.st_mode));
        QCOMPARE(int(st.st_mode & 0777), 0700);
        ipc::Server group(m_loop->reactor(), [](const std::string &, const Json &) { return ipc::Reply::ok(); });
        QVERIFY(group.listen(m_name + "-group", true, nullptr));
        QCOMPARE(::lstat(group.path().c_str(), &st), 0);
        QCOMPARE(int(st.st_mode & 0777), 0770);
        // nothing of the private directory it was bound in is left behind
        const QDir dir(QString::fromStdString(m_server->path()).section('/', 0, -2));
        QVERIFY(dir.entryList({".updraft-*"}, QDir::AllEntries | QDir::Hidden).isEmpty());
    }

    void staleSocketsAreReplacedOtherFilesAreNot()
    {
        const std::string path = m_server->path();
        m_server.reset();
        RawSocket probe(path);
        QVERIFY(!probe.ok());   // closing removed the socket
        // a socket file left behind by a daemon that died
        {
            const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
            sockaddr_un a{};
            a.sun_family = AF_UNIX;
            std::memcpy(a.sun_path, path.c_str(), path.size() + 1);
            QCOMPARE(::bind(fd, reinterpret_cast<sockaddr *>(&a), sizeof a), 0);
            ::close(fd);
        }
        ipc::Server again(m_loop->reactor(), [](const std::string &, const Json &) { return ipc::Reply::ok(); });
        std::string err;
        QVERIFY2(again.listen(m_name, false, &err), err.c_str());
        // a regular file is not the server's to delete
        const std::string other = path + "-file";
        QFile f(QString::fromStdString(other));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.close();
        ipc::Server refused(m_loop->reactor(), [](const std::string &, const Json &) { return ipc::Reply::ok(); });
        QVERIFY(!refused.listen(other, false, &err));
        QVERIFY2(err.find("not a socket") != std::string::npos, err.c_str());
        QVERIFY(f.exists());
        f.remove();
    }

    void malformedIsAnsweredOverlongIsDropped()
    {
        RawSocket rude(m_server->path());
        QVERIFY(rude.ok());
        QVERIFY(rude.write("{\"id\":1}\n"));
        std::string got;
        m_loop->runUntil([&] {
            char buf[256];
            const ssize_t n = ::recv(rude.fd(), buf, sizeof buf, MSG_DONTWAIT);
            if (n > 0) got.append(buf, std::size_t(n));
            return got.find('\n') != std::string::npos;
        }, 5000);
        QCOMPARE(got, std::string(R"({"error":"malformed request"})") + "\n");
        m_loop->runUntil([&] { return m_server->clientCount() == 1; }, 2000);
        std::thread writer([&] { rude.write(std::string(ipc::kMaxLine + 2, 'x')); });
        m_loop->runUntil([&] { return m_server->clientCount() == 0; }, 5000);
        writer.join();
        QCOMPARE(m_server->clientCount(), std::size_t(0));
    }

    // A peer that connects and never reads must not make the daemon hold every event for it.
    void aPeerThatStopsReadingIsDropped()
    {
        RawSocket idle(m_server->path());
        QVERIFY(idle.ok());
        m_loop->runUntil([&] { return m_server->clientCount() == 1; }, 2000);
        QCOMPARE(m_server->clientCount(), std::size_t(1));
        const Json big = Json::parse("{\"pad\":\"" + std::string(ipc::kMaxLine / 2, 'p') + "\"}").value();
        for (int i = 0; i < 64 && m_server->clientCount() == 1; ++i) {
            m_server->broadcast("noise", big);
            m_loop->runUntil([] { return false; }, 5);
        }
        QCOMPARE(m_server->clientCount(), std::size_t(0));
    }

    void stdClientSeesTheServerGo()
    {
        std::atomic<bool> connected = false;
        std::optional<ipc::Client::Wait> outcome;
        std::thread worker([&] {
            ipc::Client c;
            connected = c.connect(m_name, 2000, nullptr) && !c.call("echo").failed();
            outcome = c.wait([] { return false; }, 5000);
        });
        m_loop->runUntil([&] { return connected.load(); }, 5000);
        QVERIFY(connected);
        m_server.reset();
        worker.join();
        QCOMPARE(*outcome, ipc::Client::Wait::Closed);
    }
};

QTEST_GUILESS_MAIN(TstIpcServer)
#include "tst_ipc_server.moc"
