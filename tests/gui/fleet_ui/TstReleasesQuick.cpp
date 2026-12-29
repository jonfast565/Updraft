// Where the releases of a package come from, in the Qt Quick console: chosen in its form, followed on its page, and the
// server's token for GitHub in Settings. Against a real in-process fleet server and support/FakeGitHub.h.
// UPDRAFT_SCREENSHOTS=<dir> saves it in light and dark mode.
#include "support/FakeGitHub.h"
#include "updraft/publish/ManifestBuilder.h"
#include "World.h"

using namespace updraft;
using namespace updraft::fleet_ui;
using base::Fs;
using base::Json;
using test::QuickLook;

class TstReleasesQuick : public QObject
{
    // GitHub is there before the server that asks it.
    struct Hub
    {
        test::FakeGitHub github;

        Hub() { REQUIRE(github.start()); }
    };

    struct World : Hub, test::World
    {
        World()
            : test::World(github.baseUrl().toString())
        {}

        void publish(const std::string& version, const std::string& key, bool whole = true)
        {
            const std::string file = path(("app-" + version + ".msi").c_str());
            const std::string content(300'000, version.back());

            REQUIRE(Fs::writeFileAtomic(file, content));

            publish::ManifestInput in;
            in.product = "notes";
            in.version = version;

            publish::ExternalInput input;
            input.platform = "windows-x64";
            input.file = file;
            input.installer.type = InstallerSpec::Type::Msi;

            in.externals.push_back(input);

            const auto built = publish::ManifestBuilder::build(in, key);

            REQUIRE_MESSAGE(built, built.error().message);
            github.addAsset("acme", "notes", "v" + version, "manifest.json", built->json);
            github.addAsset("acme", "notes", "v" + version, "manifest.json.sig", built->signature);

            if (whole)
            {
                github.addAsset("acme", "notes", "v" + version, "app-" + version + ".msi", content);
            }
        }

        void check()
        {
            click("checkReleases");
            UPDRAFT_TRY(!catalog()->checking(), 15000);
        }
    };

public:
    void followedFromTheFormToTheLibrary()
    {
        World world;
        PackageForm* form = world.catalog()->form();

        world.publish("2.1.0", world.alex);
        world.go();
        world.click("offerPackage");
        UPDRAFT_TRY(QuickLook::item(world.w(), "idField"), 5000);
        world.type("idField", "notes");
        form->setPage(PackageForm::Source);
        UPDRAFT_COMPARE(form->place(), int(PackageForm::Server));
        UPDRAFT_COMPARE(form->origin(), int(PackageForm::Uploaded));
        QuickLook::settle();
        REQUIRE(!QuickLook::item(world.w(), "repoField"));
        UPDRAFT_COMPARE(form->whyNot(), QString());
        world.look("releases-00-uploaded");
        form->setOrigin(PackageForm::Followed);
        UPDRAFT_TRY(QuickLook::item(world.w(), "repoField"), 5000);
        UPDRAFT_COMPARE(form->whyNot(), QString("Name the GitHub repository."));
        world.type("repoField", "acme");
        REQUIRE(form->problems().contains("repo"));
        world.look("releases-01-wrong");
        world.type("repoField", "acme/notes");
        UPDRAFT_COMPARE(form->whyNot(), QString());
        world.look("releases-02-followed");
        form->save();
        world.approve();
        UPDRAFT_TRY_MESSAGE(world.store()->catalog().find("notes"), qPrintable(form->refused()), 10000);
        UPDRAFT_COMPARE(Grant::parse(world.package("notes").grant, nullptr)->repo, std::string("acme/notes"));

        // it is fetched without another click
        UPDRAFT_TRY_COMPARE(world.catalog()->releaseLine(), QString("2.1.0 is in the library"), 15000);
        UPDRAFT_TRY(!world.catalog()->checking(), 5000);
        UPDRAFT_COMPARE(world.catalog()->releaseTone(), int(ui_style::Tone::Success));
        REQUIRE(world.catalog()->looked().startsWith("Looked at "));
        UPDRAFT_COMPARE(world.catalog()->standing(), QString("Not rolled out yet"));
        UPDRAFT_COMPARE(world.catalog()->whyNotSend(), QString("No version of it is rolled out yet."));
        world.look("releases-03-in-the-library");

        world.publish("2.2.0", world.alex);
        world.check();
        UPDRAFT_TRY_COMPARE(world.catalog()->releaseLine(), QString("2.2.0 is in the library"), 5000);
        UPDRAFT_COMPARE(world.catalog()->library()->versions("notes"), (QStringList{ "2.2.0", "2.1.0" }));

        // the repository of another package is offered for the next one
        world.catalog()->offer("viewer");
        UPDRAFT_COMPARE(form->repositories(), QStringList{ "acme/notes" });
        form->close();

        // and back: what is typed in the hidden field does not count
        world.catalog()->edit();
        form->setOrigin(PackageForm::Uploaded);
        REQUIRE(form->grants());
        form->save();
        world.approve();
        UPDRAFT_TRY(world.catalog()->repository().isEmpty(), 10000);
        UPDRAFT_TRY(Grant::parse(world.package("notes").grant, nullptr)->repo.empty(), 10000);
    }

    void whatCanNotBeUsedIsSaid()
    {
        World world;
        const std::string sam = world.fleet.person("sam", { "policy" });

        world.publish("1.0.0", sam);
        world.go();
        world.offer("notes");
        world.catalog()->edit();
        world.catalog()->form()->setOrigin(PackageForm::Followed);
        world.catalog()->form()->set("repo", "acme/notes");
        world.catalog()->form()->save();
        world.approve();
        UPDRAFT_TRY(world.catalog()->releaseLine().startsWith("1.0.0 can't be used."), 15000);
        UPDRAFT_COMPARE(world.catalog()->releaseTone(), int(ui_style::Tone::Danger));
        world.look("releases-04-not-approved");
        world.publish("1.1.0", world.alex, false);
        world.check();
        UPDRAFT_TRY(world.catalog()->releaseLine().startsWith("1.1.0 isn't ready."), 5000);
        world.look("releases-05-not-ready");
        world.github.failNext = 1;
        world.check();
        UPDRAFT_TRY(world.catalog()->releaseLine().startsWith("GitHub could not be read"), 5000);
    }

    void aViewerOnlyLooks()
    {
        World world;

        world.go("vera");
        REQUIRE(!world.catalog()->whyNotCheck().isEmpty());
    }

    // A folder names no repository, and GitHub always one.
    void byWhereTheyArePublished()
    {
        World world;
        PackageForm* form = world.catalog()->form();

        world.go();

        publish::Destination to;
        to.kind = publish::Destination::Kind::Folder;
        to.folder = world.path("site");

        REQUIRE(Fs::makeDirs(to.folder));
        world.publishing.setDestination(to);
        UPDRAFT_TRY_COMPARE(int(world.store()->state()), int(CatalogStore::Ready), 10000);
        world.catalog()->offer("notes");
        form->setPage(PackageForm::Source);
        UPDRAFT_COMPARE(form->place(), int(PackageForm::Folder));
        QuickLook::settle();
        REQUIRE((!QuickLook::item(world.w(), "repoField") && !QuickLook::item(world.w(), "packageOrigin")));
        UPDRAFT_COMPARE(form->whyNot(), QString());
        form->close();
        world.offer("viewer", { { "repo", "acme/viewer" } }); // as updraftctl put it there
        world.catalog()->form()->begin("viewer", true);
        form->set("vendor", true);
        form->save();
        world.approve();
        UPDRAFT_TRY(Grant::parse(world.package("viewer").grant, nullptr)->vendor.has_value(), 10000);
        UPDRAFT_COMPARE(Grant::parse(world.package("viewer").grant, nullptr)->repo, std::string("acme/viewer"));

        to = {};
        to.kind = publish::Destination::Kind::GitHub;
        to.repo = "acme/policy";
        to.api = world.github.baseUrl().toString();
        world.publishing.setDestination(to);
        world.catalog()->offer("notes");
        UPDRAFT_COMPARE(form->place(), int(PackageForm::GitHub));
        REQUIRE(form->named());
        form->set("repo", "acme/notes");
        REQUIRE(!form->problems().contains("repo"));
    }

    void theServersToken()
    {
        World world;
        GitHubTokenForm* form = world.desk()->settings()->github();

        world.go();
        world.desk()->openSettings("server");
        UPDRAFT_TRY_COMPARE(form->line(), QString("Not set"), 5000);
        REQUIRE(!QuickLook::item(world.w(), "removeGitHubToken"));
        world.look("releases-06-settings");
        world.click("changeGitHubToken");
        UPDRAFT_TRY(QuickLook::item(world.w(), "githubToken"), 5000);
        world.type("githubToken", "two words");
        REQUIRE(!QuickLook::enabled(world.w(), "yes"));
        world.look("releases-07-token");
        world.type("githubToken", "made-up-for-this-test");
        world.click("yes");
        UPDRAFT_TRY_COMPARE(form->line(), QString("Set"), 5000);
        UPDRAFT_TRY(!QuickLook::item(world.w(), "githubToken"), 5000);
        world.click("removeGitHubToken");
        UPDRAFT_TRY(QuickLook::item(world.w(), "yes"), 5000);
        world.look("releases-08-remove");
        world.desk()->sure()->yes();
        UPDRAFT_TRY_COMPARE(form->line(), QString("Not set"), 5000);
    }

    void theTokenNeedsAnAdmin()
    {
        World world;

        world.go("oscar");
        world.desk()->openSettings("server");
        UPDRAFT_TRY(QuickLook::item(world.w(), "changeGitHubToken"), 5000);
        REQUIRE(!QuickLook::enabled(world.w(), "changeGitHubToken"));
        REQUIRE(!world.desk()->settings()->github()->whyNot().isEmpty());
    }

    // A new release is chosen, not typed.
    void aRolloutKnowsTheLibrary()
    {
        PlanForm form;
        rollout::Plan plan;

        const auto library = [](const QString& product)
        {
            return product == u"notes" ? QStringList{ "3.0.0", "2.0.0" } : QStringList();
        };

        const auto nothing = [](const rollout::Plan&) {};

        form.setLibrary(library);
        form.ask({}, plan, nothing);
        form.setProduct("notes");
        UPDRAFT_COMPARE(form.versions(), (QStringList{ "3.0.0", "2.0.0" }));
        form.setProduct("viewer");
        UPDRAFT_COMPARE(form.versions(), QStringList());
    }
};

UPDRAFT_CASE(TstReleasesQuick, followedFromTheFormToTheLibrary)
UPDRAFT_CASE(TstReleasesQuick, whatCanNotBeUsedIsSaid)
UPDRAFT_CASE(TstReleasesQuick, aViewerOnlyLooks)
UPDRAFT_CASE(TstReleasesQuick, byWhereTheyArePublished)
UPDRAFT_CASE(TstReleasesQuick, theServersToken)
UPDRAFT_CASE(TstReleasesQuick, theTokenNeedsAnAdmin)
UPDRAFT_CASE(TstReleasesQuick, aRolloutKnowsTheLibrary)
