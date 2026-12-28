// Categories of machines and smart groups on the Machines page of the Qt Quick console, against a real in-process fleet
// server. UPDRAFT_SCREENSHOTS=<dir> saves it in light and dark mode.
#include "SortingQuickWorld.h"

using namespace updraft;
using base::Json;
using test::QuickLook;

class TstSortingQuick : public QObject
{
public:
    void machinesAreFoundByTheirCategory()
    {
        SortingQuickWorld world;

        world.go();
        UPDRAFT_TRY_COMPARE(world.machines()->detail()->tags(), QStringList(), 1000);
        world.machines()->setValue("role", "role.kiosk");
        UPDRAFT_COMPARE(world.shown(), (QStringList{ SortingQuickWorld::kHall, SortingQuickWorld::kDesk }));
        UPDRAFT_COMPARE(world.filters(), QStringList{ "Role: Kiosk" });
        world.machines()->setValue("role", "-");
        UPDRAFT_COMPARE(world.shown(), QStringList{ SortingQuickWorld::kLobby });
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
        SortingQuickWorld world;

        world.go();
        world.machines()->setSmartGroup("full");
        UPDRAFT_TRY_COMPARE(world.shown(), (QStringList{ SortingQuickWorld::kHall, SortingQuickWorld::kLobby }), 10000);
        UPDRAFT_COMPARE(world.filters(), QStringList{ "Smart group: Low on space" });
        world.machines()->find("disk.free < 4 GB", true);
        UPDRAFT_TRY_COMPARE(world.shown(), QStringList{ SortingQuickWorld::kLobby }, 10000);
        world.machines()->clearFilter("condition");
        UPDRAFT_TRY_COMPARE(world.shown(), (QStringList{ SortingQuickWorld::kHall, SortingQuickWorld::kLobby }), 10000);

        // somebody changes what the group means, and then takes it away
        const std::string token = world.client.token();

        world.put("/admin/smart-groups", "groups",
                  SortingQuickWorld::json(R"([{"id":"full","name":"Low on space","where":"disk.free < 4 GB"}])"),
                  token);
        world.sorting()->load();
        UPDRAFT_TRY_COMPARE(world.shown(), QStringList{ SortingQuickWorld::kLobby }, 10000);
        world.put("/admin/smart-groups", "groups", Json(Json::Array{}), token);
        world.sorting()->load();
        UPDRAFT_TRY_COMPARE(world.shown().size(), 3, 10000);
        UPDRAFT_COMPARE(world.machines()->smartGroup(), QString());
    }

    void valuesAreSetOnSeveralMachines()
    {
        SortingQuickWorld world;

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
        world.machines()->list()->choose(SortingQuickWorld::kHall);
        UPDRAFT_COMPARE(world.machines()->detail()->tags(), (QStringList{ "Role: Front desk", "Site: Berlin", "vip" }));
        world.look("sorting-2-machine");

        // a value typed as a tag is refused where it is typed
        world.machines()->editAbout();
        REQUIRE(!world.machines()->about()->tagProblem("role.kiosk").isEmpty());
    }

    void withoutASecondFactorTheValuesStay()
    {
        SortingQuickWorld world;

        world.go();
        world.desk()->signOut();
        UPDRAFT_TRY(!world.sorting()->known(), 5000);
        world.enter("oscar");
        UPDRAFT_TRY_COMPARE(world.machines()->total(), 3, 10000);
        UPDRAFT_TRY(world.sorting()->known(), 10000);
        world.machines()->list()->choose(SortingQuickWorld::kHall);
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
        SortingQuickWorld world;

        world.go();
        world.w()->resize(800, 480);
        world.click("filters");
        UPDRAFT_TRY(QuickLook::item(world.w(), "categoryValue"), 5000);
        REQUIRE(QuickLook::item(world.w(), "smartGroup"));
        world.look("sorting-3-filters-small");

        for (const char* name : { "category", "categoryValue", "smartGroup", "condition" })
        {
            const QQuickItem* item = QuickLook::item(world.w(), name);

            REQUIRE_MESSAGE(item, name);
            REQUIRE_MESSAGE(QRectF(0, 0, 800, 480).contains(item->mapRectToScene(item->boundingRect())), name);
        }

        world.machines()->setValue("role", "role.kiosk");
        world.machines()->setSmartGroup("full");
        UPDRAFT_TRY_COMPARE(world.shown(), QStringList{ SortingQuickWorld::kHall }, 10000);
        world.look("sorting-4-chosen-small");
    }
};

UPDRAFT_CASE(TstSortingQuick, machinesAreFoundByTheirCategory)
UPDRAFT_CASE(TstSortingQuick, aSmartGroupAndAConditionGoTogether)
UPDRAFT_CASE(TstSortingQuick, valuesAreSetOnSeveralMachines)
UPDRAFT_CASE(TstSortingQuick, withoutASecondFactorTheValuesStay)
UPDRAFT_CASE(TstSortingQuick, theFiltersFitASmallWindow)
