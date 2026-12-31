// The catalogue and the categories on the Software page of the Qt Quick console, against a real in-process fleet server
// that signs, and once with a folder where only a person's key does. UPDRAFT_SCREENSHOTS=<dir> saves it in light and
// dark mode.
#include "updraft/fleet_forms/FleetSorting.h"
#include "updraft/fleet_forms/PackagesForm.h"
#include "updraft/pictures/Picture.h"
#include "World.h"

using namespace updraft;
using namespace updraft::fleet_ui;
using base::Fs;
using base::Json;
using software_ui::SoftwareShelf;
using test::QuickLook;
using World = test::World;

namespace
{

std::string png()
{
    pictures::Picture picture(64, 64);

    for (int y = 0; y < 64; ++y)
    {
        for (int x = 0; x < 64; ++x)
        {
            picture.set(x, y, 220, std::uint8_t(x * 4), 60, 255);
        }
    }

    return picture.toPng();
}

}

class TstCatalogueQuick : public QObject
{
public:
    // What a new package needs: a product, and the key of somebody who may grant it. The server signs the rest.
    void aPackageIsOffered()
    {
        World world;

        world.go();
        UPDRAFT_COMPARE(int(world.catalog()->shelf()->state()), int(SoftwareShelf::Empty));
        world.look("catalogue-00-empty");
        world.click("offerPackage");

        PackageForm* form = world.catalog()->form();

        UPDRAFT_TRY(QuickLook::item(world.w(), "idField"), 5000);
        UPDRAFT_COMPARE(form->ids(), (QStringList{ "notes", "viewer" })); // what the machines have
        UPDRAFT_COMPARE(form->whyNot(), QString("Say which product it is."));
        REQUIRE(!form->problems().contains("name")); // it may be left empty: the product's name is taken
        REQUIRE(!QuickLook::item(world.w(), "removePicture"));
        world.type("idField", "no spaces");
        REQUIRE(form->problems().contains("id"));
        world.type("idField", "notes");
        UPDRAFT_COMPARE(form->values().value("name").toString(), QString("notes")); // until it gets one of its own
        world.type("name", "Notes");
        world.type("homepage", "notes");
        REQUIRE(form->problems().contains("homepage"));
        UPDRAFT_COMPARE(form->whyNot(), QString("Something above is not right."));
        world.look("catalogue-01-wrong");
        world.type("homepage", "https://example.com/notes");
        world.type("tags", "office, Editor!");
        REQUIRE(form->problems().contains("tags"));
        world.type("tags", "office, editor");
        world.type("summary", "Writes things down");
        world.type("publisher", "Acme");
        REQUIRE(Fs::writeFileAtomic(world.path("notes.png"), png()));
        form->takePicture(QString::fromStdString(world.path("notes.png")));
        UPDRAFT_COMPARE(form->pictureProblem(), QString());
        REQUIRE(!form->picture().isNull());
        REQUIRE(QuickLook::item(world.w(), "removePicture"));
        form->setCategory(int(form->categories().indexOf("Productivity"))); // a new catalogue starts with some
        world.look("catalogue-02-about");
        form->setPage(PackageForm::Who);
        world.look("catalogue-03-who");
        form->setPage(PackageForm::Source);
        form->set("vendor", true);
        form->set("hosts", "dl.example.com\nBad Host");
        REQUIRE(form->problems().contains("hosts"));
        world.look("catalogue-04-may-run");
        form->set("vendor", false);
        UPDRAFT_COMPARE(form->whyNot(), QString());
        UPDRAFT_COMPARE(form->verb(), QString("Approve…"));
        form->save();
        world.approve();
        UPDRAFT_TRY_MESSAGE(world.store()->catalog().find("notes"), qPrintable(form->refused()), 10000);

        const auto& package = world.package("notes");

        UPDRAFT_COMPARE(package.name, std::string("Notes"));
        UPDRAFT_COMPARE(package.tags, (std::vector<std::string>{ "office", "editor" }));
        REQUIRE((!package.icon.empty() && !package.iconPlain.empty()));
        UPDRAFT_TRY(!QuickLook::item(world.w(), "idField"), 5000); // it is closed, and the package is chosen
        UPDRAFT_COMPARE(world.catalog()->chosen(), QString("notes"));
        UPDRAFT_COMPARE(world.catalog()->standing(), QString("No version yet"));
        REQUIRE(!world.catalog()->whyNotSend().isEmpty());
        UPDRAFT_TRY(!world.catalog()->picture().isNull(), 5000); // read back from where it was published
        world.look("catalogue-05-chosen");
    }

    // Its pages are of different heights: the tabs stay under the pointer, and a sheet opens in the middle.
    void theTabsStayWhereTheyAre()
    {
        World world;

        world.go();
        world.click("offerPackage");

        const auto item = [&](const char* name)
        {
            return QuickLook::item(world.w(), name);
        };

        const auto tabs = [&]
        {
            return item("packagePages")->mapToScene({ 0, 0 }).y();
        };

        UPDRAFT_TRY(item("idField"), 5000);

        const auto foot = [&]
        {
            return world.w()->height() - item("yes")->mapToScene({ 0, item("yes")->height() }).y();
        };

        UPDRAFT_TRY_MESSAGE(std::abs(tabs() - foot()) < 60,
                            qPrintable(QStringLiteral("%1 above, %2 below").arg(tabs()).arg(foot())), 5000);
        QTest::qWait(400); // it is open

        const double at = tabs();
        const double below = foot();

        world.catalog()->form()->setPage(PackageForm::Source);
        UPDRAFT_TRY(foot() > below + 40, 5000);
        UPDRAFT_COMPARE(tabs(), at);
        world.catalog()->form()->setPage(PackageForm::About);
        UPDRAFT_TRY(std::abs(foot() - below) < 1, 5000);
        UPDRAFT_COMPARE(tabs(), at);
    }

    // Text is changed by whoever is signed in as an admin with a second factor; the grant stays the one that is there.
    void textNeedsNoKey()
    {
        World world;

        world.go();
        world.offer("notes", { { "name", "Notes" }, { "summary", "Old" } });

        const std::string grant = world.package("notes").grant;
        PackageForm* form = world.catalog()->form();

        world.catalog()->shelf()->select("notes");
        world.click("editPackage");
        UPDRAFT_COMPARE(form->whyNot(), QString("Nothing is different yet."));
        form->set("summary", "New");
        form->set("approval", true);
        UPDRAFT_COMPARE(form->verb(), QString("Save"));
        form->save();
        UPDRAFT_TRY(world.store()->catalog().find("notes")->summary == "New" &&
                        world.store()->catalog().find("notes")->approval,
                    10000);
        UPDRAFT_COMPARE(world.package("notes").grant, grant);
        UPDRAFT_TRY(!form->grants(), 1000);

        world.catalog()->withdraw(); // this is a grant again
        world.approve();
        UPDRAFT_TRY(world.catalog()->withdrawn(), 10000);
        UPDRAFT_COMPARE(world.catalog()->whyNotSend(), QString("It is withdrawn."));
        world.look("catalogue-06-withdrawn");
        world.catalog()->edit();
        REQUIRE(form->grants()); // offering it again needs a new one
        form->close();
        world.catalog()->remove();
        UPDRAFT_TRY(QuickLook::item(world.w(), "yes"), 5000);
        world.desk()->sure()->yes();
        UPDRAFT_TRY(!world.store()->catalog().find("notes"), 10000);
    }

    // It has no version here: the machine's package manager knows that. One command carries one name.
    void aSystemPackageIsSentByItsName()
    {
        World world;

        world.go();

        const auto offer = [&](const char* id, std::initializer_list<const char*> managers, const char* last)
        {
            PackageForm* form = world.catalog()->form();

            world.catalog()->offer(id);
            form->setKind(PackageForm::System);

            for (const char* m : managers)
            {
                form->set(m, id);
            }

            form->set("brew", last);
            form->save();
            world.approve();
            UPDRAFT_TRY_MESSAGE(world.store()->catalog().find(id), qPrintable(form->refused()), 10000);
            world.catalog()->shelf()->select(id);
        };

        offer("tree", { "apt", "pkgman" }, "tree");
        UPDRAFT_COMPARE(world.catalog()->whyNotSend(), QString());
        world.catalog()->send();
        UPDRAFT_COMPARE(world.desk()->sending()->action(), QString("packages"));

        auto* form = world.desk()->sending()->formOf<PackagesForm>();

        UPDRAFT_COMPARE(form->names()->chosen(), QStringList{ "tree" });
        world.desk()->sending()->close();
        offer("fd", { "apt" }, "fd-find");
        UPDRAFT_COMPARE(world.catalog()->whyNotSend(),
                        QString("Package managers call it different names. Assign it instead."));
    }

    // The package that the fleet uses but nobody offers yet.
    void whatIsInstalledCanBeOffered()
    {
        World world;

        world.go();
        world.software()->setView(SoftwareDesk::Installed);
        world.click("row-viewer");
        REQUIRE(!world.software()->offered());
        world.look("catalogue-07-installed");
        world.click("offerProduct");
        UPDRAFT_COMPARE(world.catalog()->form()->values().value("id").toString(), QString("viewer"));
        world.catalog()->form()->set("name", "The viewer");
        world.catalog()->form()->save();
        world.approve();
        UPDRAFT_TRY(world.software()->offered(), 10000);
        UPDRAFT_COMPARE(world.software()->view(), int(SoftwareDesk::Catalogue));
        world.software()->setView(SoftwareDesk::Installed);
        UPDRAFT_COMPARE(world.software()->name(), QString("The viewer")); // by its name from now on
    }

    void bothViewsAndTheFilters()
    {
        World world;

        world.go();
        world.offer("notes", { { "name", "Notes" }, { "publisher", "Acme" }, { "tags", "office" } });
        world.offer("atlas", { { "name", "Atlas" }, { "publisher", "Maps Ltd" }, { "approval", true } });
        world.catalog()->close();

        SoftwareShelf* shelf = world.catalog()->shelf();

        UPDRAFT_TRY_COMPARE(shelf->rowCount(), 2, 5000);
        world.look("catalogue-08-icons");
        world.click("asList");
        UPDRAFT_COMPARE(shelf->rowCount(), 2);
        REQUIRE((QuickLook::item(world.w(), "package:notes") && QuickLook::item(world.w(), "package:atlas")));
        world.look("catalogue-09-list");
        shelf->setSearch("office"); // a tag is found too
        UPDRAFT_COMPARE(shelf->rowCount(), 1);
        shelf->clearFilters();
        shelf->setPublisher(int(shelf->publishers().indexOf("Maps Ltd")));
        UPDRAFT_COMPARE(shelf->rowCount(), 1);
        UPDRAFT_COMPARE(shelf->keyAt(0), QString("atlas"));
        world.w()->resize(800, 480);
        world.click("package:atlas");
        world.look("catalogue-10-smallest");
        world.catalog()->edit();
        UPDRAFT_TRY(QuickLook::item(world.w(), "idField"), 5000);
        world.look("catalogue-11-smallest-sheet");
    }

    void whoMayNotIsTold()
    {
        World world;

        world.go("oscar");
        REQUIRE(!QuickLook::enabled(world.w(), "offerPackage"));
        REQUIRE(!world.catalog()->whyNot().isEmpty());
        world.desk()->signOut();
        UPDRAFT_TRY(QuickLook::item(world.w(), "state"), 5000);
        REQUIRE((QuickLook::item(world.w(), "addSoftware") && QuickLook::enabled(world.w(), "openIde")));
        UPDRAFT_COMPARE(world.desk()->signInWords(), QString("Sign in to see your software."));
        world.look("catalogue-12-signed-out");
        world.software()->setView(SoftwareDesk::Categories);
        REQUIRE((QuickLook::item(world.w(), "state") && !QuickLook::item(world.w(), "sorting") &&
                 !QuickLook::item(world.w(), "newSorting")));
    }

    // With a folder instead of a server that signs, a person's key signs all of it.
    void withoutAServerThatApproves()
    {
        World world;

        world.publishing.setDestination({}); // chosen by a person: the server's own signing does not change it
        world.enterTwice("alice");
        REQUIRE(!world.publishing.byServer());
        UPDRAFT_COMPARE(int(world.store()->state()), int(CatalogStore::Nowhere));
        world.look("catalogue-13-nowhere");
        REQUIRE_MESSAGE(world.catalog()->emptyText().endsWith("in Settings, Publishing."),
                        qPrintable(world.catalog()->emptyText()));
        world.click("emptyAction"); // and it leads there
        UPDRAFT_COMPARE(world.desk()->place(), int(ConsoleDesk::Settings));
        UPDRAFT_COMPARE(world.desk()->settings()->chosen(), QString("publishing"));
        world.desk()->setPlace(ConsoleDesk::Software);

        publish::Destination to;
        to.kind = publish::Destination::Kind::Folder;
        to.folder = world.path("site");
        to.path = "channels.json";

        REQUIRE(Fs::makeDirs(to.folder));
        world.publishing.setDestination(to);
        UPDRAFT_TRY_COMPARE(int(world.store()->state()), int(CatalogStore::Ready), 10000);
        world.offer("notes", { { "name", "Notes" } });

        const auto json = Fs::readFile(world.path("site/catalog.json"), 1 << 20);
        const auto sig = Fs::readFile(world.path("site/catalog.json.sig"), 1 << 20);

        REQUIRE((json && sig));
        UPDRAFT_COMPARE(
            world.fleet.trust().vouched(DocumentKind::Catalog, Right::kSoftware, *json, *sig, base::Time::now()),
            std::string());
        world.catalog()->form()->begin("notes", true);
        world.catalog()->form()->set("summary", "Text");
        UPDRAFT_COMPARE(world.catalog()->form()->verb(), QString("Approve…")); // here text needs a key as well

        // somebody else publishes meanwhile: theirs is not written over
        REQUIRE(Fs::writeFileAtomic(world.path("site/catalog.json"), *json + "\n"));
        world.catalog()->form()->save();
        world.approve();
        UPDRAFT_TRY(!world.catalog()->form()->refused().isEmpty(), 10000);
        UPDRAFT_COMPARE(*Fs::readFile(world.path("site/catalog.json"), 1 << 20), *json + "\n");
        UPDRAFT_TRY(!world.store()->doubt().isEmpty(), 10000); // what is there now has no signature that fits
        world.catalog()->form()->close();
    }

    // A newer console is named on the overview, but only on the word of a policy that machines would take.
    void aNewerConsoleIsNamed()
    {
        World world;

        world.publishing.setDestination({});
        world.enterTwice("alice");

        publish::Destination to;
        to.kind = publish::Destination::Kind::Folder;
        to.folder = world.path("site");
        to.path = "channels.json";

        const auto write = [&](const std::string& version, bool approved)
        {
            const std::string json = R"({"serial":1,"products":{"updraft-fleet":{"channels":{"stable":{"version":")" +
                                     version + R"(","rollout_pct":100}}}}})";

            REQUIRE((publish::PolicyFile
            {
                json, Signatures::file(DocumentKind::Policy, json,
                                       approved ? world.alex : base::Crypto::generateKeyPair().secretKey)
            }
                         .write(to.folder + "/channels.json", nullptr)));
            world.store()->load();
        };

        REQUIRE(Fs::makeDirs(to.folder));
        write("99.0.0", false);
        world.publishing.setDestination(to);
        UPDRAFT_TRY_COMPARE(world.store()->versionOf("updraft-fleet"), QString("99.0.0"), 10000);
        UPDRAFT_COMPARE(world.desk()->overview()->news(), QString());
        write("99.1.0", true);
        UPDRAFT_TRY_COMPARE(world.desk()->overview()->news(), QString("Updraft Fleet 99.1.0 is available."), 10000);
        world.desk()->setPlace(ConsoleDesk::Overview);
        UPDRAFT_TRY(QuickLook::item(world.w(), "newerConsole"), 5000); // the overview shows once the machines are known
        world.look("overview-newer-console");
        write(OverviewModel::ownVersion().toStdString(), true);
        UPDRAFT_TRY_COMPARE(world.desk()->overview()->news(), QString(), 10000);
    }

    void softwareIsSorted()
    {
        World world;

        world.go();
        world.offer("notes", { { "name", "Notes" } });
        world.software()->setView(SoftwareDesk::Categories);

        SortingForm* form = world.sorting()->form();

        world.click("newSorting");
        world.click("newSoftwareCategory");
        UPDRAFT_TRY(QuickLook::item(world.w(), "sortingTitle"), 5000);
        UPDRAFT_COMPARE(form->whyNot(), QString("Give it a name."));
        world.type("sortingTitle", "Office work");
        world.look("categories-01-new");
        world.click("yes");
        UPDRAFT_TRY(world.store()->catalog().category("office-work"), 10000);
        UPDRAFT_TRY(!QuickLook::item(world.w(), "sortingTitle"), 5000);
        UPDRAFT_TRY_COMPARE(world.sorting()->name(), QString("Office work"), 5000);
        form->begin(SortingForm::Software);
        form->setName("office WORK");
        UPDRAFT_COMPARE(form->nameProblem(), QString("There is one with this name."));
        form->setName("Text");
        form->setParentAt(int(form->parents().indexOf("Office work")));
        form->save();
        UPDRAFT_TRY(world.store()->catalog().category("text") &&
                        world.store()->catalog().category("text")->parent == "office-work",
                    10000);
        world.sorting()->choose("software:office-work");
        UPDRAFT_COMPARE(world.sorting()->whyNotRemove(), QString("It has categories under it."));

        form->begin(SortingForm::Collection);
        form->setName("New here");
        form->packages()->toggle("notes");

        const auto olderAnswer = [&world]
        {
            emit world.store()->changed(); // one that was on its way: the list doesn't have the new one yet
        };

        QObject::connect(form, &SortingForm::finished, world.sorting(), olderAnswer, Qt::SingleShotConnection);
        form->save();
        UPDRAFT_TRY(world.sorting()->list()->rowOf("collection:new-here") >= 0, 10000);
        UPDRAFT_TRY_COMPARE(world.sorting()->holds()->count(), 1, 5000);
        world.click("held-notes"); // goes there
        UPDRAFT_COMPARE(world.software()->view(), int(SoftwareDesk::Catalogue));
        UPDRAFT_COMPARE(world.catalog()->chosen(), QString("notes"));
        world.software()->setView(SoftwareDesk::Categories);
        world.sorting()->remove();
        UPDRAFT_TRY(QuickLook::item(world.w(), "yes"), 5000);
        world.desk()->sure()->yes();
        UPDRAFT_TRY(world.store()->catalog().collections.empty(), 10000);
        REQUIRE(world.store()->catalog().find("notes"));
    }

    void machinesAreSorted()
    {
        World world;

        world.go();
        world.software()->setView(SoftwareDesk::Categories);

        FleetSorting* all = world.core.sorting();

        UPDRAFT_TRY(all->known() && world.sorting()->list()->rowOf("machines:role") >= 0,
                    10000); // the server starts with four

        const auto tagged = world.s.call("PUT", "/admin/machines/0000000000000010/about", world.client.token(),
                                         Json().set("tags", Json(Json::Array{ Json("role.kiosk") })));

        REQUIRE_MESSAGE(tagged.status == 200, tagged.text);
        all->load();
        UPDRAFT_TRY_COMPARE(all->loose().value("role.kiosk"), 1, 10000);
        world.sorting()->choose("machines:role");
        UPDRAFT_COMPARE(world.sorting()->nothing(), QString("It has no values yet."));
        world.click("editSorting");

        SortingForm* form = world.sorting()->form();

        UPDRAFT_COMPARE(int(form->loose().size()), 1);
        world.click("loose:kiosk"); // the tag becomes the value
        REQUIRE(form->loose().isEmpty());
        world.type("newValue", "Front desk");
        world.click("addValue");
        REQUIRE(!form->addValue("front DESK"));
        form->renameValue("kiosk", "Kiosk");
        world.look("categories-02-values");
        world.click("yes");
        UPDRAFT_TRY(all->isValue("role.kiosk") && all->isValue("role.front-desk"), 10000);
        UPDRAFT_TRY_COMPARE(world.sorting()->holds()->count(), 3, 5000); // and those without one
        UPDRAFT_TRY_COMPARE(world.sorting()->whyNotRemove(), QString("1 machine has a value of it."), 5000);
        world.look("categories-03-role");
        form->begin(SortingForm::Machines, "role");
        form->removeValue("kiosk"); // it is used
        UPDRAFT_COMPARE(form->values()->count(), 2);
        world.click("no");
        REQUIRE((!world.sorting()->canUp() && world.sorting()->canDown()));
        world.sorting()->move(1);
        UPDRAFT_TRY(all->categories().all().at(1).id == "role", 10000);
        world.click("held-role.kiosk");
        UPDRAFT_COMPARE(world.desk()->place(), int(ConsoleDesk::Machines));
        UPDRAFT_TRY_COMPARE(world.desk()->machines()->list()->rowCount(), 1, 10000);
    }

    void smartGroupsAreMade()
    {
        World world;

        world.go("oscar"); // an operator may: nothing is signed for them
        world.software()->setView(SoftwareDesk::Categories);
        UPDRAFT_TRY(world.core.sorting()->known(), 10000);
        REQUIRE(!world.sorting()->whyNotNew(SortingForm::Machines).isEmpty());
        world.click("newSorting");
        world.look("categories-04-menu");
        world.click("newSmartGroup");
        UPDRAFT_TRY(QuickLook::item(world.w(), "sortingTitle"), 5000);
        world.type("sortingTitle", "Low on space");

        SortingForm* form = world.sorting()->form();

        UPDRAFT_COMPARE(form->whyNot(), QString("Say which machines are in it."));
        world.type("ruleText", "disk.free <");
        REQUIRE(!form->whereProblem().isEmpty());
        world.type("ruleText", "disk.free < 10 GB");
        UPDRAFT_COMPARE(form->whereProblem(), QString());
        world.look("categories-05-smart");
        form->save();
        UPDRAFT_TRY(world.core.sorting()->groups().find("low-on-space"), 10000);
        UPDRAFT_TRY_COMPARE(world.sorting()->where(), QString("disk.free < 10 GB"), 5000);
        world.look("categories-06-group");
        world.click("showGroup");
        UPDRAFT_COMPARE(world.desk()->machines()->smartGroup(), QString("low-on-space"));
    }
};

UPDRAFT_CASE(TstCatalogueQuick, aPackageIsOffered)
UPDRAFT_CASE(TstCatalogueQuick, theTabsStayWhereTheyAre)
UPDRAFT_CASE(TstCatalogueQuick, textNeedsNoKey)
UPDRAFT_CASE(TstCatalogueQuick, aSystemPackageIsSentByItsName)
UPDRAFT_CASE(TstCatalogueQuick, whatIsInstalledCanBeOffered)
UPDRAFT_CASE(TstCatalogueQuick, bothViewsAndTheFilters)
UPDRAFT_CASE(TstCatalogueQuick, whoMayNotIsTold)
UPDRAFT_CASE(TstCatalogueQuick, withoutAServerThatApproves)
UPDRAFT_CASE(TstCatalogueQuick, aNewerConsoleIsNamed)
UPDRAFT_CASE(TstCatalogueQuick, softwareIsSorted)
UPDRAFT_CASE(TstCatalogueQuick, machinesAreSorted)
UPDRAFT_CASE(TstCatalogueQuick, smartGroupsAreMade)
