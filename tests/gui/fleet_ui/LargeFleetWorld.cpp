#include "LargeFleetWorld.h"

#include "support/AdminSession.h"

#include "../support/QtKeys.h"
#include "../support/QtTestUtil.h"
#include "../support/QuickLook.h"
#include "LargeFleet.h"
#include "support/Test.h"
#include "support/TestHttpServer.h"
#include "updraft/console_core/JoinDesk.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/fleet_ui/FleetWindow.h"
#include "updraft/keys/KeyRing.h"

#include <QElapsedTimer>
#include <QJsonDocument>

#include <cstdio>

using namespace updraft;
using namespace updraft::fleet_ui;

LargeFleetWorld::LargeFleetWorld()
    : server(
          [this](const auto& c, const test::TestHttpServer::Request& r)
          {
              answer(c, r);
          })
{
    keys::KeyRing::use(std::make_unique<keys::KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
    answers["/admin/machines"] = LargeFleet::machines("2026-12-25T10:00:00Z").dump();
    answers["/admin/commands"] = LargeFleet::commands().dump();
    answers["/admin/jobs"] = LargeFleet::jobs().dump();
    answers["/admin/enrollment"] = LargeFleet::enrollment().dump();
    answers["/admin/compliance"] = R"({"machines":1000,"rules":[]})";
    answers["/admin/fleet"] = R"({"products":[]})";
    answers["/admin/rules"] = R"({"rules":[]})";
    REQUIRE(server.start());
    made = std::make_unique<FleetWindow>(&core);
    made->show();
    REQUIRE(client
                .setSession(QUrl(QStringLiteral("http://127.0.0.1:%1").arg(server.port())),
                            ::updraft::test::AdminSession::get())
                .isEmpty());
    core.session()->identify();
    client.refresh();
    UPDRAFT_TRY_COMPARE(desk()->machines()->total(), LargeFleet::kMachines, 60000);
    core.joinDesk()->load();
    UPDRAFT_TRY_COMPARE(int(core.joinDesk()->machines().size()), LargeFleet::kMachines, 60000);
    rest();
}

void LargeFleetWorld::answer(const std::shared_ptr<test::TestHttpServer::Connection>& c,
                             const test::TestHttpServer::Request& r)
{
    const std::string path = r.target.substr(0, r.target.find('?'));

    ++requests;
    ++asked[path];

    if (path.starts_with("/admin/machines/"))
    {
        ++details;
    }

    const auto it = answers.find(path);
    std::string body = it == answers.end() ? "{}" : it->second;

    if (path.starts_with("/admin/machines/"))
    {
        body = base::Json()
                   .set("id", path.substr(16))
                   .set("facts", base::Json(base::Json::Object{}))
                   .set("findings", base::Json(base::Json::Array{}))
                   .dump();
    }

    const int status = path == "/admin/live" ? 404 : down ? 503 : 200;

    if (const auto where = r.target.find("?where="); where != std::string::npos)
    {
        body = base::Json()
                   .set("where",
                        QUrl::fromPercentEncoding(QByteArray::fromStdString(r.target.substr(where + 7))).toStdString())
                   .set("machines", base::Json(base::Json::Array{ base::Json().set("id", LargeFleet::id(3)) }))
                   .dump();
    }

    c->write(test::TestHttpServer::statusLine(status) + "Content-Type: application/json\r\nContent-Length: " +
             std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
    c->close();
}

int LargeFleetWorld::cost(const char* name, const std::function<void()>& what) const
{
    const auto before = client.converted();
    QElapsedTimer timer;

    timer.start();
    what();
    test::QuickLook::settle();

    const int n = int(client.converted() - before);

    if (qEnvironmentVariableIsSet("UPDRAFT_TIMES"))
    {
        std::printf("%-34s %6lld ms  %5d conversions\n", name, static_cast<long long>(timer.elapsed()), n);
    }

    std::fflush(stdout);
    return n;
}
