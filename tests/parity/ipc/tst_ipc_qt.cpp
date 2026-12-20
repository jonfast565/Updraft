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




    void socketPathsResolveLikeQt()
    {
        UPDRAFT_COMPARE(ipc::Client::socketPath("/var/run/x.sock"), std::string("/var/run/x.sock"));
        UPDRAFT_COMPARE(QString::fromStdString(ipc::Client::socketPath("bare")), QDir::cleanPath(QDir::tempPath() + "/bare"));
        UPDRAFT_COMPARE(QString::fromStdString(ipc::Client::socketPath(m_name.toStdString())), m_server->name());
    }
};

UPDRAFT_CASE(TstIpc, stdClientCallsTheQtServer)
UPDRAFT_CASE(TstIpc, socketPathsResolveLikeQt)
