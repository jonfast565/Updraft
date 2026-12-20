// The Qt side of libs/ipc: ipc::Server on io::QtReactor, as the tray app runs it (the cases are
// tests/ipc/IpcServerCases.h); the Qt client (the agent window) against it; and the std blocking client against the Qt
// server (ipc_qt) that the agent window's tests use.
#include "../../ipc/IpcServerCases.h"
#include "updraft/io/QtReactor.h"
#include "updraft/ipc_qt/QtIpc.h"

#include <QLocalSocket>
#include <QtCore>

namespace updraft::test::ipc_cases {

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

} // namespace updraft::test::ipc_cases

std::vector<std::string> Loops::names() { return {"qt"}; }
std::unique_ptr<Loop> Loops::make(const std::string &) { return std::make_unique<QtLoop>(); }

class TstQtIpcClient : public QObject, public TstIpcServer {
public:
    // What the agent window does against updraftd.
    void qtClientCallsAndHearsEvents()
    {
        UPDRAFT_FETCH(std::string, reactor);
        if (reactor != "qt") UPDRAFT_SKIP("the Qt client runs on a Qt loop");
        ipc_qt::IpcClient c;
        QStringList seen;
        connect(&c, &ipc_qt::IpcClient::event, this, [&](const QString &name, const QJsonObject &) { seen << name; });
        c.connectTo(QString::fromStdString(m_name));
        REQUIRE(c.waitConnected(2000));
        std::optional<ipc_qt::Reply> echo;
        c.call("echo", {{"x", "y"}}, [&](ipc_qt::Reply r) { echo = std::move(r); });
        c.call("notify", {}, [](ipc_qt::Reply) {});
        UPDRAFT_TRY(echo && seen.contains("ping"), 5000);
        UPDRAFT_COMPARE(echo->result.value("x").toString(), QStringLiteral("y"));
    }
};

class TstQtIpcServer : public QObject {
    std::unique_ptr<ipc_qt::IpcServer> m_server;
    QString m_name;
    std::atomic<int> m_calls = 0;

    // The Qt server answers from this thread's events, so the blocking client runs aside.
    template <typename F>
    static auto served(F f)
    {
        std::optional<decltype(f())> out;
        std::atomic<bool> done = false;
        std::thread worker([&] { out.emplace(f()); done = true; });
        while (!done) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        worker.join();
        return std::move(*out);
    }

public:
    void initTestCase()
    {
        m_name = QStringLiteral("updraft-tst-ipc-%1").arg(QCoreApplication::applicationPid());
        m_server = std::make_unique<ipc_qt::IpcServer>([this](const QString &method, const QJsonObject &params) {
            ++m_calls;
            if (method == "echo") return ipc_qt::Reply::ok(params);
            if (method == "notify") {
                m_server->broadcast("ping", {{"n", 1}});
                return ipc_qt::Reply::ok({{"sent", true}});
            }
            if (method == "later") {
                QTimer::singleShot(50, m_server.get(), [this] { m_server->broadcast("finished", {{"ok", true}}); });
                return ipc_qt::Reply::ok();
            }
            return ipc_qt::Reply::fail(QStringLiteral("unknown method"));
        });
        QString err;
        REQUIRE_MESSAGE(m_server->listen(m_name, false, &err), qPrintable(err));
    }
    void cleanupTestCase() { m_server.reset(); }

    void stdClientWaitsForEvents()
    {
        const auto outcome = served([this] {
            ipc::Client c;
            c.connect(m_name.toStdString(), 2000, nullptr);
            bool finished = false;
            c.onEvent([&](const std::string &name, const Json &p) { finished = name == "finished" && p["ok"].asBool(); });
            c.call("later");
            return c.wait([&] { return finished; }, 5000);
        });
        UPDRAFT_COMPARE(outcome, ipc::Client::Wait::Done);
    }

    void stdClientSeesTheServerGo()
    {
        const QString name = m_name + "-gone";
        auto server = std::make_unique<ipc_qt::IpcServer>([](const QString &, const QJsonObject &) { return ipc_qt::Reply::ok(); });
        REQUIRE(server->listen(name, false, nullptr));
        std::atomic<bool> connected = false;
        std::optional<ipc::Client::Wait> outcome;
        std::thread worker([&] {
            ipc::Client c;
            connected = c.connect(name.toStdString(), 2000, nullptr) && !c.call("x").failed();
            outcome = c.wait([] { return false; }, 5000);
        });
        while (!connected) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        server.reset();
        worker.join();
        UPDRAFT_COMPARE(*outcome, ipc::Client::Wait::Closed);
        UPDRAFT_COMPARE(served([&] { ipc::Client c; return c.connect(name.toStdString(), 200, nullptr); }), false);
    }

    void qtServerDropsOverlongLinesAndAnswersMalformedOnes()
    {
        QLocalSocket rude;
        rude.connectToServer(m_name);
        REQUIRE(rude.waitForConnected(2000));
        rude.write("{\"id\":1}\n");
        UPDRAFT_TRY(rude.bytesAvailable() > 0 || rude.waitForReadyRead(50), 5000);
        UPDRAFT_COMPARE(rude.readLine().trimmed(), QByteArray(R"({"error":"malformed request"})"));
        rude.write(QByteArray(int(ipc::kMaxLine) + 2, 'x'));
        UPDRAFT_TRY_COMPARE(rude.state(), QLocalSocket::UnconnectedState, 5000);
    }

};

UPDRAFT_CASE(TstQtIpcServer, stdClientWaitsForEvents)
UPDRAFT_CASE(TstQtIpcServer, stdClientSeesTheServerGo)
UPDRAFT_CASE(TstQtIpcServer, qtServerDropsOverlongLinesAndAnswersMalformedOnes)

UPDRAFT_CASE(TstIpcServer, stdClientCalls)
UPDRAFT_CASE(TstIpcServer, stdClientWaitsForEvents)
UPDRAFT_CASE(TstIpcServer, authorizerSeesTheRealPeer)
UPDRAFT_CASE(TstIpcServer, socketHasItsModeFromTheStart)
UPDRAFT_CASE(TstIpcServer, staleSocketsAreReplacedOtherFilesAreNot)
UPDRAFT_CASE(TstIpcServer, malformedIsAnsweredOverlongIsDropped)
UPDRAFT_CASE(TstIpcServer, aPeerThatStopsReadingIsDropped)
UPDRAFT_CASE(TstIpcServer, stdClientSeesTheServerGo)
UPDRAFT_CASE(TstIpcServer, asyncClientCallsAndHearsEvents)
UPDRAFT_CASE(TstIpcServer, asyncClientSeesTheServerGoAndReconnects)
UPDRAFT_CASE(TstIpcServer, asyncClientDropsAnOverlongLine)
UPDRAFT_CASE(TstIpcServer, asyncClientMayBeDestroyedFromItsCallbacks)
UPDRAFT_CASE(TstQtIpcClient, qtClientCallsAndHearsEvents)
