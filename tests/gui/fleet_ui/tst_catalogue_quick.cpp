// The catalogue and the categories on the Software page of the Qt Quick console, against a real in-process fleet server that signs, and once
// with a folder where only a person's key does. UPDRAFT_SCREENSHOTS=<dir> saves it in light and dark mode.
#include "../../support/TestFleet.h"
#include "../../support/ThisComputer.h"
#include "../support/FleetPeople.h"
#include "updraft/base/Fs.h"
#include "updraft/certs/RenewalRound.h"
#include "updraft/pictures/Picture.h"

using namespace updraft;
using namespace updraft::fleet_ui;
using base::Fs;
using base::Json;
using software_ui::SoftwareShelf;
using test::AccountsServer;
using test::FleetPeople;
using test::QuickLook;

namespace {

struct Fleet {
    QTemporaryDir files;
    test::TestFleet fleet;
    std::string alex = fleet.person("alex", {"grant", "software", "release", "policy", "command:install"}, "Alex from IT");
    test::ThisComputer here{fleet};
    std::string path(const char *name) const { return files.filePath(name).toStdString(); }
    void serve(AccountsServer &s) const
    {
        REQUIRE((Fs::makeDirs(path("updates")) && Fs::writeFileAtomic(path("root.pem"), fleet.root.front().pem())));
        REQUIRE((Fs::writeFileAtomic(path("updates/trust.json"), fleet.json()) && Fs::writeFileAtomic(path("updates/trust.json.sig"), fleet.sig())));
        s.options().updates.folder = path("updates");
        s.options().rootFile = path("root.pem");
        s.options().signer = {"server-berlin", path("signer")};
        s.options().repository.on = true;
    }
};

struct World : Fleet, FleetPeople {
    Publishing publishing;
    SoftwareDesk *software() const { return desk()->software(); }
    CatalogDesk *catalog() const { return software()->catalog(); }
    CatalogStore *store() const { return catalog()->store(); }
    SortingDesk *sorting() const { return software()->sorting(); }

    World() : FleetPeople([this](AccountsServer &s) { serve(s); })
    {
        std::string why;
        REQUIRE_MESSAGE(keys::KeyRing::shared().add(alex, &why), why);
        core.follow(&publishing);
        desk()->setPublishing(&publishing);
        desk()->setPlace(ConsoleDesk::Software);
    }
    void machine(int i, const std::string &products) const
    {
        report(R"({"type":"state","machine":"00000000000000)" + std::to_string(10 + i) + R"(","platform":"macos-arm64","agent":"1.2.0","products":[)" + products + "]}");
    }
    static std::string product(const std::string &name, const std::string &version) { return R"({"product":")" + name + R"(","installed":")" + version + R"(","channel":"stable","install_mode":"auto"})"; }
    // The root says that this server may sign.
    void admit()
    {
        s.add("ada", accounts::Role::Admin);
        const std::string token = s.token("ada");
        s.enrol(token);
        std::string why;
        const auto r = certs::RenewalRound::parse(s.call("GET", "/admin/requests", token).body, &why);
        REQUIRE_MESSAGE(r, why);
        auto e = r->edit(*certs::Issuer::with(fleet.root.back(), fleet.rootPair.secretKey, &why), certs::Certificate::trustIn(fleet.root.front()), &why);
        REQUIRE_MESSAGE(e, why);
        const auto from = std::chrono::floor<std::chrono::seconds>(base::Time::now()) - std::chrono::minutes(5);
        UPDRAFT_COMPARE(e->add(r->requests.at(0).request(), {Account::Kind::Service, "Berlin", {"policy", "settings", "software"}, {}}, {from, from + std::chrono::hours(24 * 90)}), std::string());
        const auto next = e->finish(base::Time::now(), &why);
        REQUIRE_MESSAGE(next, why);
        const auto a = s.call("POST", "/admin/trust", token, r->answer(*next, r->roots));
        REQUIRE_MESSAGE(a.status == 200, a.text);
    }
    void go(const QString &who = "alice")
    {
        admit();
        machine(0, product("notes", "2.1.0") + "," + product("viewer", "1.0.0"));
        machine(1, product("notes", "2.0.0"));
        if (who == u"alice") enterTwice(who); else enter(who);
        UPDRAFT_TRY(publishing.byServer(), 10000);
        UPDRAFT_TRY_COMPARE(int(store()->state()), int(CatalogStore::Ready), 10000);
        UPDRAFT_TRY_COMPARE(catalog()->shelf()->state() == SoftwareShelf::Loading, false, 5000);
    }
    void sign() const
    {
        UPDRAFT_TRY(QuickLook::item(w(), "signSheet") || !desk()->signing()->title().isEmpty(), 5000);
        UPDRAFT_COMPARE(desk()->signing()->whyNot(), QString());
        desk()->signing()->sign();
    }
    void offer(const QString &id, const QVariantMap &more = {}) const
    {
        PackageForm *f = catalog()->form();
        catalog()->offer(id);
        for (auto it = more.cbegin(); it != more.cend(); ++it) f->set(it.key(), it.value());
        UPDRAFT_COMPARE(f->whyNot(), QString());
        f->save();
        sign();
        UPDRAFT_TRY_MESSAGE(store()->catalog().find(id.toStdString()), qPrintable(f->refused()), 10000);
    }
    const Catalog::Package &package(const char *id) const
    {
        const auto *p = store()->catalog().find(id);
        REQUIRE(p);
        return *p;
    }
};

std::string png()
{
    pictures::Picture p(64, 64);
    for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x) p.set(x, y, 220, std::uint8_t(x * 4), 60, 255);
    return p.toPng();
}

} // namespace

class TstCatalogueQuick : public QObject {
public:
    // What a new package needs: a product, and the key of somebody who may grant it. The server signs the rest.
    void aPackageIsOffered()
    {
        World w;
        w.go();
        UPDRAFT_COMPARE(int(w.catalog()->shelf()->state()), int(SoftwareShelf::Empty));
        w.look("catalogue-00-empty");
        w.click("offerPackage");
        PackageForm *f = w.catalog()->form();
        UPDRAFT_TRY(QuickLook::item(w.w(), "idField"), 5000);
        UPDRAFT_COMPARE(f->ids(), (QStringList{"notes", "viewer"}));      // what the machines have
        UPDRAFT_COMPARE(f->whyNot(), QString("Say which product it is."));
        REQUIRE(!QuickLook::item(w.w(), "removePicture"));
        w.type("idField", "no spaces");
        REQUIRE(f->problems().contains("id"));
        w.type("idField", "notes");
        UPDRAFT_COMPARE(f->values().value("name").toString(), QString("notes"));   // until it gets one of its own
        w.type("name", "Notes");
        w.type("homepage", "notes");
        REQUIRE(f->problems().contains("homepage"));
        UPDRAFT_COMPARE(f->whyNot(), QString("Something above is not right."));
        w.look("catalogue-01-wrong");
        w.type("homepage", "https://example.com/notes");
        w.type("tags", "office, Editor!");
        REQUIRE(f->problems().contains("tags"));
        w.type("tags", "office, editor");
        w.type("summary", "Writes things down");
        w.type("publisher", "Acme");
        REQUIRE(Fs::writeFileAtomic(w.path("notes.png"), png()));
        f->takePicture(QString::fromStdString(w.path("notes.png")));
        UPDRAFT_COMPARE(f->pictureProblem(), QString());
        REQUIRE(!f->picture().isNull());
        REQUIRE(QuickLook::item(w.w(), "removePicture"));
        f->setCategory(int(f->categories().indexOf("Productivity")));     // a new catalogue starts with some
        w.look("catalogue-02-about");
        f->setPage(PackageForm::Who);
        w.look("catalogue-03-who");
        f->setPage(PackageForm::Source);
        f->set("vendor", true);
        f->set("hosts", "dl.example.com\nBad Host");
        REQUIRE(f->problems().contains("hosts"));
        w.look("catalogue-04-may-run");
        f->set("vendor", false);
        UPDRAFT_COMPARE(f->whyNot(), QString());
        UPDRAFT_COMPARE(f->verb(), QString("Sign…"));
        f->save();
        w.sign();
        UPDRAFT_TRY_MESSAGE(w.store()->catalog().find("notes"), qPrintable(f->refused()), 10000);
        const auto &p = w.package("notes");
        UPDRAFT_COMPARE(p.name, std::string("Notes"));
        UPDRAFT_COMPARE(p.tags, (std::vector<std::string>{"office", "editor"}));
        REQUIRE((!p.icon.empty() && !p.iconPlain.empty()));
        UPDRAFT_TRY(!QuickLook::item(w.w(), "idField"), 5000);            // it is closed, and the package is chosen
        UPDRAFT_COMPARE(w.catalog()->chosen(), QString("notes"));
        UPDRAFT_COMPARE(w.catalog()->standing(), QString("No version yet"));
        REQUIRE(!w.catalog()->whyNotSend().isEmpty());
        UPDRAFT_TRY(!w.catalog()->picture().isNull(), 5000);              // read back from where it was published
        w.look("catalogue-05-chosen");
    }

    // Text is changed by whoever is signed in as an admin with a second factor; the grant stays the one that is there.
    void textNeedsNoKey()
    {
        World w;
        w.go();
        w.offer("notes", {{"name", "Notes"}, {"summary", "Old"}});
        const std::string grant = w.package("notes").grant;
        PackageForm *f = w.catalog()->form();
        w.catalog()->shelf()->select("notes");
        w.click("editPackage");
        UPDRAFT_COMPARE(f->whyNot(), QString("Nothing is different yet."));
        f->set("summary", "New");
        f->set("approval", true);
        UPDRAFT_COMPARE(f->verb(), QString("Save"));
        f->save();
        UPDRAFT_TRY(w.store()->catalog().find("notes")->summary == "New" && w.store()->catalog().find("notes")->approval, 10000);
        UPDRAFT_COMPARE(w.package("notes").grant, grant);
        UPDRAFT_TRY(!f->grants(), 1000);

        w.catalog()->withdraw();                                          // this is a grant again
        w.sign();
        UPDRAFT_TRY(w.catalog()->withdrawn(), 10000);
        UPDRAFT_COMPARE(w.catalog()->whyNotSend(), QString("It is withdrawn."));
        w.look("catalogue-06-withdrawn");
        w.catalog()->edit();
        REQUIRE(f->grants());                                             // offering it again needs a new one
        f->close();
        w.catalog()->remove();
        UPDRAFT_TRY(QuickLook::item(w.w(), "yes"), 5000);
        w.desk()->sure()->yes();
        UPDRAFT_TRY(!w.store()->catalog().find("notes"), 10000);
    }

    // The package that the fleet uses but nobody offers yet.
    void whatIsInstalledCanBeOffered()
    {
        World w;
        w.go();
        w.software()->setView(SoftwareDesk::Installed);
        w.click("row-viewer");
        REQUIRE(!w.software()->offered());
        w.look("catalogue-07-installed");
        w.click("offerProduct");
        UPDRAFT_COMPARE(w.catalog()->form()->values().value("id").toString(), QString("viewer"));
        w.catalog()->form()->set("name", "The viewer");
        w.catalog()->form()->save();
        w.sign();
        UPDRAFT_TRY(w.software()->offered(), 10000);
        UPDRAFT_COMPARE(w.software()->view(), int(SoftwareDesk::Catalogue));
        w.software()->setView(SoftwareDesk::Installed);
        UPDRAFT_COMPARE(w.software()->name(), QString("The viewer"));     // by its name from now on
    }

    void bothViewsAndTheFilters()
    {
        World w;
        w.go();
        w.offer("notes", {{"name", "Notes"}, {"publisher", "Acme"}, {"tags", "office"}});
        w.offer("atlas", {{"name", "Atlas"}, {"publisher", "Maps Ltd"}, {"approval", true}});
        w.catalog()->close();
        SoftwareShelf *shelf = w.catalog()->shelf();
        UPDRAFT_TRY_COMPARE(shelf->rowCount(), 2, 5000);
        w.look("catalogue-08-icons");
        w.click("asList");
        UPDRAFT_COMPARE(shelf->rowCount(), 2);
        REQUIRE((QuickLook::item(w.w(), "package:notes") && QuickLook::item(w.w(), "package:atlas")));
        w.look("catalogue-09-list");
        shelf->setSearch("office");                                       // a tag is found too
        UPDRAFT_COMPARE(shelf->rowCount(), 1);
        shelf->clearFilters();
        shelf->setPublisher(int(shelf->publishers().indexOf("Maps Ltd")));
        UPDRAFT_COMPARE(shelf->rowCount(), 1);
        UPDRAFT_COMPARE(shelf->keyAt(0), QString("atlas"));
        w.w()->resize(800, 480);
        w.click("package:atlas");
        w.look("catalogue-10-smallest");
        w.catalog()->edit();
        UPDRAFT_TRY(QuickLook::item(w.w(), "idField"), 5000);
        w.look("catalogue-11-smallest-sheet");
    }

    void whoMayNotIsTold()
    {
        World w;
        w.go("oscar");
        REQUIRE(!QuickLook::enabled(w.w(), "offerPackage"));
        REQUIRE(!w.catalog()->whyNot().isEmpty());
        w.desk()->signOut();
        UPDRAFT_TRY(QuickLook::item(w.w(), "state"), 5000);
        REQUIRE((QuickLook::item(w.w(), "addSoftware") && QuickLook::enabled(w.w(), "openIde")));
        w.look("catalogue-12-signed-out");
        w.software()->setView(SoftwareDesk::Categories);
        REQUIRE((QuickLook::item(w.w(), "state") && !QuickLook::item(w.w(), "sorting") && !QuickLook::item(w.w(), "newSorting")));
    }

    // With a folder instead of a server that signs, a person's key signs all of it.
    void withoutAServerThatSigns()
    {
        World w;
        w.enterTwice("alice");
        REQUIRE(!w.publishing.byServer());
        UPDRAFT_COMPARE(int(w.store()->state()), int(CatalogStore::Nowhere));
        w.look("catalogue-13-nowhere");
        publish::Destination to;
        to.kind = publish::Destination::Kind::Folder;
        to.folder = w.path("site");
        to.path = "channels.json";
        REQUIRE(Fs::makeDirs(to.folder));
        w.publishing.setDestination(to);
        UPDRAFT_TRY_COMPARE(int(w.store()->state()), int(CatalogStore::Ready), 10000);
        w.offer("notes", {{"name", "Notes"}});
        const auto json = Fs::readFile(w.path("site/catalog.json"), 1 << 20), sig = Fs::readFile(w.path("site/catalog.json.sig"), 1 << 20);
        REQUIRE((json && sig));
        UPDRAFT_COMPARE(w.fleet.trust().vouched(DocumentKind::Catalog, Right::kSoftware, *json, *sig, base::Time::now()), std::string());
        w.catalog()->form()->begin("notes", true);
        w.catalog()->form()->set("summary", "Text");
        UPDRAFT_COMPARE(w.catalog()->form()->verb(), QString("Sign…"));   // here text needs a key as well
        // somebody else publishes meanwhile: theirs is not written over
        REQUIRE(Fs::writeFileAtomic(w.path("site/catalog.json"), *json + "\n"));
        w.catalog()->form()->save();
        w.sign();
        UPDRAFT_TRY(!w.catalog()->form()->refused().isEmpty(), 10000);
        UPDRAFT_COMPARE(*Fs::readFile(w.path("site/catalog.json"), 1 << 20), *json + "\n");
        UPDRAFT_TRY(!w.store()->doubt().isEmpty(), 10000);                // what is there now has no signature that fits
        w.catalog()->form()->close();
    }

    // ---- what sorts it

    void softwareIsSorted()
    {
        World w;
        w.go();
        w.offer("notes", {{"name", "Notes"}});
        w.software()->setView(SoftwareDesk::Categories);
        SortingForm *f = w.sorting()->form();
        w.click("newSorting");
        w.click("newSoftwareCategory");
        UPDRAFT_TRY(QuickLook::item(w.w(), "sortingTitle"), 5000);
        UPDRAFT_COMPARE(f->whyNot(), QString("Give it a name."));
        w.type("sortingTitle", "Office work");
        w.look("categories-01-new");
        w.click("yes");
        UPDRAFT_TRY(w.store()->catalog().category("office-work"), 10000);
        UPDRAFT_TRY(!QuickLook::item(w.w(), "sortingTitle"), 5000);
        UPDRAFT_TRY_COMPARE(w.sorting()->name(), QString("Office work"), 5000);
        f->begin(SortingForm::Software);
        f->setName("office WORK");
        UPDRAFT_COMPARE(f->nameProblem(), QString("There is one with this name."));
        f->setName("Text");
        f->setParentAt(int(f->parents().indexOf("Office work")));
        f->save();
        UPDRAFT_TRY(w.store()->catalog().category("text") && w.store()->catalog().category("text")->parent == "office-work", 10000);
        w.sorting()->choose("software:office-work");
        UPDRAFT_COMPARE(w.sorting()->whyNotRemove(), QString("It has categories under it."));

        f->begin(SortingForm::Collection);
        f->setName("New here");
        f->packages()->toggle("notes");
        f->save();
        UPDRAFT_TRY(w.sorting()->list()->rowOf("collection:new-here") >= 0, 10000);
        UPDRAFT_TRY_COMPARE(w.sorting()->holds()->count(), 1, 5000);
        w.click("held-notes");                                            // goes there
        UPDRAFT_COMPARE(w.software()->view(), int(SoftwareDesk::Catalogue));
        UPDRAFT_COMPARE(w.catalog()->chosen(), QString("notes"));
        w.software()->setView(SoftwareDesk::Categories);
        w.sorting()->remove();
        UPDRAFT_TRY(QuickLook::item(w.w(), "yes"), 5000);
        w.desk()->sure()->yes();
        UPDRAFT_TRY(w.store()->catalog().collections.empty(), 10000);
        REQUIRE(w.store()->catalog().find("notes"));
    }

    void machinesAreSorted()
    {
        World w;
        w.go();
        w.software()->setView(SoftwareDesk::Categories);
        FleetSorting *all = w.core.sorting();
        UPDRAFT_TRY(all->known() && w.sorting()->list()->rowOf("machines:role") >= 0, 10000);   // the server starts with four
        const auto tagged = w.s.call("PUT", "/admin/machines/0000000000000010/about", w.client.token(), Json().set("tags", Json(Json::Array{Json("role.kiosk")})));
        REQUIRE_MESSAGE(tagged.status == 200, tagged.text);
        all->load();
        UPDRAFT_TRY_COMPARE(all->loose().value("role.kiosk"), 1, 10000);
        w.sorting()->choose("machines:role");
        UPDRAFT_COMPARE(w.sorting()->nothing(), QString("It has no values yet."));
        w.click("editSorting");
        SortingForm *f = w.sorting()->form();
        UPDRAFT_COMPARE(int(f->loose().size()), 1);
        w.click("loose:kiosk");                                           // the tag becomes the value
        REQUIRE(f->loose().isEmpty());
        w.type("newValue", "Front desk");
        w.click("addValue");
        REQUIRE(!f->addValue("front DESK"));
        f->renameValue("kiosk", "Kiosk");
        w.look("categories-02-values");
        w.click("yes");
        UPDRAFT_TRY(all->isValue("role.kiosk") && all->isValue("role.front-desk"), 10000);
        UPDRAFT_TRY_COMPARE(w.sorting()->holds()->count(), 3, 5000);      // and those without one
        UPDRAFT_TRY_COMPARE(w.sorting()->whyNotRemove(), QString("1 machine has a value of it."), 5000);
        w.look("categories-03-role");
        f->begin(SortingForm::Machines, "role");
        f->removeValue("kiosk");                                          // it is used
        UPDRAFT_COMPARE(f->values()->count(), 2);
        w.click("no");
        REQUIRE((!w.sorting()->canUp() && w.sorting()->canDown()));
        w.sorting()->move(1);
        UPDRAFT_TRY(all->categories().all().at(1).id == "role", 10000);
        w.click("held-role.kiosk");
        UPDRAFT_COMPARE(w.desk()->place(), int(ConsoleDesk::Machines));
        UPDRAFT_TRY_COMPARE(w.desk()->machines()->list()->rowCount(), 1, 10000);
    }

    void smartGroupsAreMade()
    {
        World w;
        w.go("oscar");                                                    // an operator may: nothing is signed for them
        w.software()->setView(SoftwareDesk::Categories);
        UPDRAFT_TRY(w.core.sorting()->known(), 10000);
        REQUIRE(!w.sorting()->whyNotNew(SortingForm::Machines).isEmpty());
        w.click("newSorting");
        w.look("categories-04-menu");
        w.click("newSmartGroup");
        UPDRAFT_TRY(QuickLook::item(w.w(), "sortingTitle"), 5000);
        w.type("sortingTitle", "Low on space");
        SortingForm *f = w.sorting()->form();
        UPDRAFT_COMPARE(f->whyNot(), QString("Say which machines are in it."));
        w.type("ruleText", "disk.free <");
        REQUIRE(!f->whereProblem().isEmpty());
        w.type("ruleText", "disk.free < 10 GB");
        UPDRAFT_COMPARE(f->whereProblem(), QString());
        w.look("categories-05-smart");
        f->save();
        UPDRAFT_TRY(w.core.sorting()->groups().find("low-on-space"), 10000);
        UPDRAFT_TRY_COMPARE(w.sorting()->where(), QString("disk.free < 10 GB"), 5000);
        w.look("categories-06-group");
        w.click("showGroup");
        UPDRAFT_COMPARE(w.desk()->machines()->smartGroup(), QString("low-on-space"));
    }
};

UPDRAFT_CASE(TstCatalogueQuick, aPackageIsOffered)
UPDRAFT_CASE(TstCatalogueQuick, textNeedsNoKey)
UPDRAFT_CASE(TstCatalogueQuick, whatIsInstalledCanBeOffered)
UPDRAFT_CASE(TstCatalogueQuick, bothViewsAndTheFilters)
UPDRAFT_CASE(TstCatalogueQuick, whoMayNotIsTold)
UPDRAFT_CASE(TstCatalogueQuick, withoutAServerThatSigns)
UPDRAFT_CASE(TstCatalogueQuick, softwareIsSorted)
UPDRAFT_CASE(TstCatalogueQuick, machinesAreSorted)
UPDRAFT_CASE(TstCatalogueQuick, smartGroupsAreMade)
