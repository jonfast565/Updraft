#include "SortingQuickWorld.h"

#include <QVariant>

using namespace updraft;
using namespace updraft::fleet_ui;

void SortingQuickWorld::go()
{
    machine(kHall, "Hall", 4);
    machine(kDesk, "Desk", 400);
    machine(kLobby, "Lobby", 3);
    enterTwice("alice");

    const std::string token = client.token();

    put("/admin/machine-categories", "categories",
        json(
            R"([{"id":"role","name":"Role","values":[{"id":"kiosk","name":"Kiosk"},{"id":"desk","name":"Front desk"}]},{"id":"site","name":"Site","values":[{"id":"berlin","name":"Berlin"}]},{"id":"department","name":"Department","values":[]}])"),
        token);
    put("/admin/smart-groups", "groups",
        json(
            R"([{"id":"full","name":"Low on space","where":"disk.free < 10 GB # soon full"},{"id":"roomy","name":"Roomy","where":"disk.free > 100 GB"}])"),
        token);

    const auto answer = s.call("POST", "/admin/machine-categories/values", token,
                               json(R"({"machines":["0123456789abcdef","fedcba9876543210"],"set":{"role":"kiosk"}})"));

    REQUIRE_MESSAGE(answer.status == 200, answer.text);
    desk()->setPlace(ConsoleDesk::Machines);
    sorting()->load();
    client.refresh();
    UPDRAFT_TRY(sorting()->categories().value("role.kiosk") && sorting()->groups().all().size() == 2 &&
                    machines()->total() == 3,
                10000);
    UPDRAFT_TRY_COMPARE(sorting()->machines("role.kiosk"), 2, 10000);
    machines()->setValue("role", "role.kiosk"); // the list from before they had it may still be there
    UPDRAFT_TRY_COMPARE(int(shown().size()), 2, 10000);
    machines()->clearFilters();
}

QStringList SortingQuickWorld::shown() const
{
    QStringList out;

    for (const QString& id : { kHall, kDesk, kLobby })
    {
        if (machines()->list()->rowOf(id) >= 0)
        {
            out << id;
        }
    }

    return out;
}

QStringList SortingQuickWorld::filters() const
{
    QStringList out;

    for (const QVariant& f : machines()->filters())
    {
        out << f.toMap().value("text").toString();
    }

    return out;
}
