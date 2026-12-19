// libs/ipc: the protocol, and the std blocking client against the Qt server that the agent window's tests still use.
#include "updraft/ipc/Client.h"
#include "updraft/ipc_qt/QtIpc.h"

#include <QLocalSocket>
#include <QtTest>

#include <atomic>
#include <thread>

using namespace updraft;
using base::Json;

class TstIpc : public QObject {
    Q_OBJECT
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

private slots:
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
        QVERIFY2(m_server->listen(m_name, false, &err), qPrintable(err));
    }
    void cleanupTestCase() { m_server.reset(); }

    void protocolRoundTrips()
    {
        const auto req = ipc::Protocol::parseRequest(ipc::Protocol::request(7, "status", Json::parse(R"({"a":1})").value()));
        QVERIFY(req);
        QCOMPARE(req->method, std::string("status"));
        QCOMPARE(req->id->asInt(), 7);
        QCOMPARE(req->params["a"].asInt(), 1);
        for (const char *bad : {"", "[]", "{}", R"({"method":1})", R"({"method":"x","params":[]})", "{not json"})
            QVERIFY2(!ipc::Protocol::parseRequest(bad), bad);
        QCOMPARE(ipc::Protocol::response(std::nullopt, ipc::Reply::fail("no")), std::string(R"({"error":"no"})") + "\n");   // no id stays no id
        QCOMPARE(ipc::Protocol::response(Json(nullptr), ipc::Reply::ok()), std::string(R"({"id":null,"result":{}})") + "\n");
        QCOMPARE(ipc::Protocol::parseIncoming(R"({"id":2,"error":5})").reply.error, std::string("malformed error reply"));
        QCOMPARE(ipc::Protocol::parseIncoming(R"({"id":2.5,"result":{}})").kind, ipc::Incoming::Kind::Ignored);
        QCOMPARE(ipc::Protocol::parseIncoming(R"({"event":"e","params":{"x":1}})").kind, ipc::Incoming::Kind::Event);
        QVERIFY(!ipc::Reply::fail("").error.empty());   // an empty error never reads as success
    }

    void splitterRefusesOverlongLines()
    {
        ipc::LineSplitter s;
        std::vector<std::string> lines;
        QVERIFY(s.feed("a\nb", &lines));
        QCOMPARE(lines, (std::vector<std::string>{"a"}));
        QVERIFY(s.feed("c\n\n", &lines));
        QCOMPARE(lines, (std::vector<std::string>{"a", "bc", ""}));
        QVERIFY(!s.feed(std::string(ipc::kMaxLine + 1, 'x'), &lines));
        ipc::LineSplitter t;
        QVERIFY(!t.feed(std::string(ipc::kMaxLine + 1, 'x') + "\n", &lines));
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
        QCOMPARE(ok, std::string("y"));
        QCOMPARE(failed, std::string("unknown method"));
        QCOMPARE(events, (std::vector<std::string>{"ping"}));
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
        QCOMPARE(outcome, ipc::Client::Wait::Done);
    }

    void stdClientSeesTheServerGo()
    {
        const QString name = m_name + "-gone";
        auto server = std::make_unique<ipc_qt::IpcServer>([](const QString &, const QJsonObject &) { return ipc_qt::Reply::ok(); });
        QVERIFY(server->listen(name, false, nullptr));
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
        QCOMPARE(*outcome, ipc::Client::Wait::Closed);
        QCOMPARE(served([&] { ipc::Client c; return c.connect(name.toStdString(), 200, nullptr); }), false);
    }

    void qtServerDropsOverlongLinesAndAnswersMalformedOnes()
    {
        QLocalSocket rude;
        rude.connectToServer(m_name);
        QVERIFY(rude.waitForConnected(2000));
        rude.write("{\"id\":1}\n");
        QTRY_VERIFY(rude.bytesAvailable() > 0 || rude.waitForReadyRead(50));
        QCOMPARE(rude.readLine().trimmed(), QByteArray(R"({"error":"malformed request"})"));
        rude.write(QByteArray(int(ipc::kMaxLine) + 2, 'x'));
        QTRY_COMPARE_WITH_TIMEOUT(rude.state(), QLocalSocket::UnconnectedState, 5000);
    }

    void socketPathsResolveLikeQt()
    {
        QCOMPARE(ipc::Client::socketPath("/var/run/x.sock"), std::string("/var/run/x.sock"));
        QCOMPARE(QString::fromStdString(ipc::Client::socketPath("bare")), QDir::cleanPath(QDir::tempPath() + "/bare"));
        QCOMPARE(QString::fromStdString(ipc::Client::socketPath(m_name.toStdString())), m_server->name());
    }
};

QTEST_GUILESS_MAIN(TstIpc)
#include "tst_ipc.moc"
