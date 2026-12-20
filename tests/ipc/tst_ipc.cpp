// libs/ipc: the protocol, and the std blocking client against the Qt server that the agent window's tests still use.
#include "updraft/ipc/Client.h"
#include "updraft/ipc_qt/QtIpc.h"

#include <QLocalSocket>
#include "Test.h"
#include <QtCore>

#include <atomic>
#include <thread>

using namespace updraft;
using base::Json;

class TstIpc : public QObject {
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

    void protocolRoundTrips()
    {
        const auto req = ipc::Protocol::parseRequest(ipc::Protocol::request(7, "status", Json::parse(R"({"a":1})").value()));
        REQUIRE(req);
        UPDRAFT_COMPARE(req->method, std::string("status"));
        UPDRAFT_COMPARE(req->id->asInt(), 7);
        UPDRAFT_COMPARE(req->params["a"].asInt(), 1);
        for (const char *bad : {"", "[]", "{}", R"({"method":1})", R"({"method":"x","params":[]})", "{not json"})
            REQUIRE_MESSAGE(!ipc::Protocol::parseRequest(bad), bad);
        UPDRAFT_COMPARE(ipc::Protocol::response(std::nullopt, ipc::Reply::fail("no")), std::string(R"({"error":"no"})") + "\n");   // no id stays no id
        UPDRAFT_COMPARE(ipc::Protocol::response(Json(nullptr), ipc::Reply::ok()), std::string(R"({"id":null,"result":{}})") + "\n");
        UPDRAFT_COMPARE(ipc::Protocol::parseIncoming(R"({"id":2,"error":5})").reply.error, std::string("malformed error reply"));
        UPDRAFT_COMPARE(ipc::Protocol::parseIncoming(R"({"id":2.5,"result":{}})").kind, ipc::Incoming::Kind::Ignored);
        UPDRAFT_COMPARE(ipc::Protocol::parseIncoming(R"({"event":"e","params":{"x":1}})").kind, ipc::Incoming::Kind::Event);
        REQUIRE(!ipc::Reply::fail("").error.empty());   // an empty error never reads as success
    }

    void splitterRefusesOverlongLines()
    {
        ipc::LineSplitter s;
        std::vector<std::string> lines;
        REQUIRE(s.feed("a\nb", &lines));
        UPDRAFT_COMPARE(lines, (std::vector<std::string>{"a"}));
        REQUIRE(s.feed("c\n\n", &lines));
        UPDRAFT_COMPARE(lines, (std::vector<std::string>{"a", "bc", ""}));
        REQUIRE(!s.feed(std::string(ipc::kMaxLine + 1, 'x'), &lines));
        ipc::LineSplitter t;
        REQUIRE(!t.feed(std::string(ipc::kMaxLine + 1, 'x') + "\n", &lines));
    }

    void stdClientCallsTheQtServer()
    {
        const auto [ok, failed, events] = served([this] {
            ipc::Client c;
            std::string err;
            if (!c.connect(m_name.toStdString(), 2000, &err)) qFatal("connect: %s", err.c_str());
            std::vector<std::string> seen;
            c.onEvent([&](const std::string &name, const Json &) { seen.push_back(name); });
            const ipc::Reply echo = c.call("echo", Json::parse(R"({"x":"y"})").value());
            const ipc::Reply bad = c.call("nope");
            c.call("notify");   // the event comes before the reply on the same connection
            return std::tuple{echo.failed() ? std::string() : echo.result["x"].asString(), bad.error, seen};
        });
        UPDRAFT_COMPARE(ok, std::string("y"));
        UPDRAFT_COMPARE(failed, std::string("unknown method"));
        UPDRAFT_COMPARE(events, (std::vector<std::string>{"ping"}));
    }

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

    void socketPathsResolveLikeQt()
    {
        UPDRAFT_COMPARE(ipc::Client::socketPath("/var/run/x.sock"), std::string("/var/run/x.sock"));
        UPDRAFT_COMPARE(QString::fromStdString(ipc::Client::socketPath("bare")), QDir::cleanPath(QDir::tempPath() + "/bare"));
        UPDRAFT_COMPARE(QString::fromStdString(ipc::Client::socketPath(m_name.toStdString())), m_server->name());
    }
};

UPDRAFT_CASE(TstIpc, protocolRoundTrips)
UPDRAFT_CASE(TstIpc, splitterRefusesOverlongLines)
UPDRAFT_CASE(TstIpc, stdClientCallsTheQtServer)
UPDRAFT_CASE(TstIpc, stdClientWaitsForEvents)
UPDRAFT_CASE(TstIpc, stdClientSeesTheServerGo)
UPDRAFT_CASE(TstIpc, qtServerDropsOverlongLinesAndAnswersMalformedOnes)
UPDRAFT_CASE(TstIpc, socketPathsResolveLikeQt)
