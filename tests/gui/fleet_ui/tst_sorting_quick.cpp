// Categories of machines and smart groups on the Machines page of the Qt Quick console, against a real in-process fleet server.
// UPDRAFT_SCREENSHOTS=<dir> saves it in light and dark mode.
#include "../support/FleetPeople.h"

using namespace updraft;
using namespace updraft::fleet_ui;
using base::Json;
using test::AccountsServer;
using test::FleetPeople;
using test::QuickLook;

namespace
{

const QString kHall = "0123456789abcdef", kDesk = "fedcba9876543210", kLobby = "1234123412341234";

struct World : FleetPeople
{
    MachinesDesk* machines() const { return desk()->machines(); }

    FleetSorting* sorting() const { return core.sorting(); }

    void machine(const QString& id, const std::string& label, int free) const
    {
        report(R"({"type":"telemetry","machine":")" + id.toStdString() +
               R"(","platform":"macos-arm64","agent":"1.2.0","label":")" + label +
               R"(","host_groups":["lab"],"facts":{"disk.free_gb":)" + std::to_string(free) + "}}");
    }

    static Json json(const char* text)
    {
        std::string why;
        const auto j = Json::parse(text, &why);
        REQUIRE_MESSAGE(j, why);
        return *j;
    }

    void put(const std::string& path, const char* name, const Json& list, const std::string& token)
    {
        const auto a = s.call("PUT", path, token,
                              Json().set(name, list).set("revision", s.call("GET", path, token).body["revision"]));
        REQUIRE_MESSAGE(a.status == 200, a.text);
    }

    // Three machines, two categories with values and two smart groups. Alice has a second factor from here on.
    void go()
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
        const auto a = s.call("POST", "/admin/machine-categories/values", token,
                              json(R"({"machines":["0123456789abcdef","fedcba9876543210"],"set":{"role":"kiosk"}})"));
        REQUIRE_MESSAGE(a.status == 200, a.text);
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

    QStringList shown() const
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

    QStringList filters() const
    {
        QStringList out;

        for (const QVariant& f : machines()->filters())
        {
            out << f.toMap().value("text").toString();
        }

        return out;
    }
};

} // namespace

class TstSortingQuick : public QObject
{
public:
    void machinesAreFoundByTheirCategory()
    {
        World world;
        world.go();
        UPDRAFT_TRY_COMPARE(world.machines()->detail()->tags(), QStringList(), 1000);
        world.machines()->setValue("role", "role.kiosk");
        UPDRAFT_COMPARE(world.shown(), (QStringList{ kHall, kDesk }));
        UPDRAFT_COMPARE(world.filters(), QStringList{ "Role: Kiosk" });
        world.machines()->setValue("role", "-");
        UPDRAFT_COMPARE(world.shown(), QStringList{ kLobby });
        UPDRAFT_COMPARE(world.filters(), QStringList{ "Role: Not set" });
        world.machines()->setValue("site", "site.berlin");
        UPDRAFT_COMPARE(world.shown(), QStringList());
        UPDRAFT_COMPARE(world.filters(), (QStringList{ "Role: Not set", "Site: Berlin" }));
        world.machines()->clearFilter("category:role");
        UPDRAFT_COMPARE(world.filters(), QStringList{ "Site: Berlin" });
        world.machines()->clearFilters();
        UPDRAFT_COMPARE(int(world.shown().size()), 3);
        REQUIRE(!world.machines()->tags().contains("role.kiosk"));      // it has a filter of its own
        UPDRAFT_COMPARE(int(world.machines()->categories().size()), 2); // one without values has nothing to choose
    }

    // With what was typed, both have to hold; a comment in it does not swallow the rest.
    void aSmartGroupAndAConditionGoTogether()
    {
        World world;
        world.go();
        world.machines()->setSmartGroup("full");
        UPDRAFT_TRY_COMPARE(world.shown(), (QStringList{ kHall, kLobby }), 10000);
        UPDRAFT_COMPARE(world.filters(), QStringList{ "Smart group: Low on space" });
        world.machines()->find("disk.free < 4 GB", true);
        UPDRAFT_TRY_COMPARE(world.shown(), QStringList{ kLobby }, 10000);
        world.machines()->clearFilter("condition");
        UPDRAFT_TRY_COMPARE(world.shown(), (QStringList{ kHall, kLobby }), 10000);
        // somebody changes what the group means, and then takes it away
        const std::string token = world.client.token();
        world.put("/admin/smart-groups", "groups",
                  World::json(R"([{"id":"full","name":"Low on space","where":"disk.free < 4 GB"}])"), token);
        world.sorting()->load();
        UPDRAFT_TRY_COMPARE(world.shown(), QStringList{ kLobby }, 10000);
        world.put("/admin/smart-groups", "groups", Json(Json::Array{}), token);
        world.sorting()->load();
        UPDRAFT_TRY_COMPARE(world.shown().size(), 3, 10000);
        UPDRAFT_COMPARE(world.machines()->smartGroup(), QString());
    }

    void valuesAreSetOnSeveralMachines()
    {
        World world;
        world.go();
        world.machines()->list()->chooseAll();
        world.machines()->editAbout();
        UPDRAFT_TRY(QuickLook::item(world.w(), "value-role"), 5000);
        UPDRAFT_COMPARE(QuickLook::item(world.w(), "value-role")->property("currentText").toString(),
                        QString("Different"));
        UPDRAFT_COMPARE(QuickLook::item(world.w(), "value-site")->property("currentText").toString(),
                        QString("Not set"));
        REQUIRE(!QuickLook::item(world.w(), "tag-role.kiosk")); // not once more among the tags
        REQUIRE(!QuickLook::enabled(world.w(), "yes"));
        world.look("sorting-1-values");
        world.machines()->about()->setValue("role", 3); // Different, Not set, Kiosk, Front desk
        world.machines()->about()->setValue("site", 1);
        world.type("newTag", "vip");
        QTest::keyClick(world.w(), Qt::Key_Return);
        world.click("yes");
        UPDRAFT_TRY_COMPARE(world.sorting()->machines("role.desk"), 3, 10000);
        UPDRAFT_COMPARE(world.sorting()->machines("role.kiosk"), 0);
        UPDRAFT_TRY_COMPARE(world.machines()->tags(), QStringList{ "vip" }, 10000);
        world.machines()->list()->choose(kHall);
        UPDRAFT_COMPARE(world.machines()->detail()->tags(), (QStringList{ "Role: Front desk", "Site: Berlin", "vip" }));
        world.look("sorting-2-machine");
        // a value typed as a tag is refused where it is typed
        world.machines()->editAbout();
        REQUIRE(!world.machines()->about()->tagProblem("role.kiosk").isEmpty());
    }

    void withoutASecondFactorTheValuesStay()
    {
        World world;
        world.go();
        world.desk()->signOut();
        UPDRAFT_TRY(!world.sorting()->known(), 5000);
        world.enter("oscar");
        UPDRAFT_TRY_COMPARE(world.machines()->total(), 3, 10000);
        UPDRAFT_TRY(world.sorting()->known(), 10000);
        world.machines()->list()->choose(kHall);
        world.machines()->editAbout();
        UPDRAFT_TRY(QuickLook::item(world.w(), "value-role"), 5000);
        REQUIRE(!QuickLook::enabled(world.w(), "value-role"));
        REQUIRE(QuickLook::text(world.w(), "whyNotValues").contains("admin"));
        world.type("newTag", "vip");
        QTest::keyClick(world.w(), Qt::Key_Return);
        world.click("yes");
        UPDRAFT_TRY_COMPARE(world.machines()->detail()->tags(), (QStringList{ "Role: Kiosk", "vip" }),
                            10000); // and the value is still there
    }

    void theFiltersFitASmallWindow()
    {
        World world;
        world.go();
        world.w()->resize(800, 480);
        world.click("filters");
        UPDRAFT_TRY(QuickLook::item(world.w(), "categoryValue"), 5000);
        REQUIRE(QuickLook::item(world.w(), "smartGroup"));
        world.look("sorting-3-filters-small");

        for (const char* name : { "category", "categoryValue", "smartGroup", "condition" })
        {
            const QQuickItem* i = QuickLook::item(world.w(), name);
            REQUIRE_MESSAGE(i, name);
            REQUIRE_MESSAGE(QRectF(0, 0, 800, 480).contains(i->mapRectToScene(i->boundingRect())), name);
        }

        world.machines()->setValue("role", "role.kiosk");
        world.machines()->setSmartGroup("full");
        UPDRAFT_TRY_COMPARE(world.shown(), QStringList{ kHall }, 10000);
        world.look("sorting-4-chosen-small");
    }
};

UPDRAFT_CASE(TstSortingQuick, machinesAreFoundByTheirCategory)
UPDRAFT_CASE(TstSortingQuick, aSmartGroupAndAConditionGoTogether)
UPDRAFT_CASE(TstSortingQuick, valuesAreSetOnSeveralMachines)
UPDRAFT_CASE(TstSortingQuick, withoutASecondFactorTheValuesStay)
UPDRAFT_CASE(TstSortingQuick, theFiltersFitASmallWindow)
