#include "SessionQuickWorld.h"

#include "updraft/fleet_forms/SessionController.h"

#include "../support/FleetPeople.h"
#include "updraft/console_core/ConsoleCore.h"

#include <QSettings>

#include <thread>

using namespace updraft;
using namespace updraft::fleet_ui;

SessionQuickWorld::SessionQuickWorld(const std::function<void(test::AccountsServer&)>& setUp)
    : test::FleetPeople(setUp)
{
    core.session()->setStore(&kept);

    const auto onNotice = [this](const QString& text)
    {
        said << text;
    };

    QObject::connect(&core, &ConsoleCore::notice, &core, onNotice);
}

void SessionQuickWorld::useBrowser(bool follow)
{
    auto open = [this, follow](const QUrl& u)
    {
        opened.push_back(u);

        if (follow && u.path() == u"/authorize")
        {
            auto work = [url = u.toEncoded().toStdString()]
            {
                browse(url);
            };

            browser = std::thread(std::move(work));
        }

        return true;
    };

    core.session()->setBrowser(std::move(open));
}

void SessionQuickWorld::browse(const std::string& url)
{
    std::string to;
    io::EventLoop loop;
    io::CurlHttpClient http(loop);
    io::HttpClient::Handlers handlers;

    handlers.onResponse = [&](const io::HttpResponse& r)
    {
        to = r.header("Location");
        return true;
    };

    handlers.onDone = [&](const base::Error*)
    {
        loop.stop();
    };

    io::HttpRequest request;
    request.url = url;
    const auto call = http.send(request, std::move(handlers));

    loop.run();
    test::Fetch::run("GET", to, "");
}

void SessionQuickWorld::again(const QString& user) const
{
    test::Wait::wait(60);
    type("user", user);
    type("password", test::AccountsServer::kPassword);
    click("yes");
    UPDRAFT_TRY(client.connected() && desk()->account().startsWith(user), 10000);
    UPDRAFT_TRY(!test::QuickLook::item(w(), "password"), 5000);
}

void SessionQuickWorld::end(const std::string& user)
{
    const auto endSessions = [&]
    {
        auto& store = s.server().accounts().store();

        store.endSessions(store.byName(user)->id);
    };

    s.server().exclusively(endSessions);
}

QJsonArray SessionQuickWorld::rule()
{
    return { QJsonObject{ { "id", "disk" }, { "title", "Disk" }, { "fact", "disk.free_gb" }, { "op", "present" } } };
}
