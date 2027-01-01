// The list of fleet servers: adding, naming and removing them, whether each can be reached, and going from one to
// another, against two real in-process servers. UPDRAFT_SCREENSHOTS=<dir> saves the dialog in light and dark mode.
#include "SessionQuickWorld.h"
#include "updraft/fleet_client/SavedSession.h"
#include "updraft/fleet_forms/KnownServers.h"
#include "updraft/fleet_forms/Recent.h"
#include "updraft/fleet_ui/FoundServers.h"
#include "updraft/fleet_ui/ServersDesk.h"
#include "updraft/model/KeyFingerprint.h"

#include <QSettings>

using namespace updraft;
using namespace updraft::fleet_ui;
using accounts::Role;
using fleet_client::SavedSession;
using test::QuickLook;

class TstServersQuick
{
    // The console with settings of its own, and a second server.
    struct World : SessionQuickWorld
    {
        QSettings settings{ dir.filePath("console.ini"), QSettings::IniFormat };
        test::AccountsServer other{ dir.filePath("other.sqlite").toStdString() };

        World()
        {
            Recent::setSettings(&settings);
            other.start();
            other.add("olga", Role::Operator);
        }

        ~World() { Recent::setSettings(nullptr); }

        ServersDesk* list() const { return desk()->servers(); }

        QUrl otherUrl() const { return QUrl(QString::fromStdString(other.base())); }

        QString state(const QUrl& url) const { return cell(url, "reach"); }

        QString cell(const QUrl& url, const char* role) const
        {
            const int row = list()->servers()->rowOf(url.toString());

            return row < 0 ? QString() : list()->servers()->rows()[row].value(role).toString();
        }

        bool shows(const char* name) const { return QuickLook::item(w(), name) != nullptr; }

        void openList() const
        {
            list()->begin();
            UPDRAFT_TRY(shows("serverList"), 5000);
            test::Wait::wait(60);
        }
    };

public:
    void addedNamedAndRemoved()
    {
        World world;

        world.openList();
        REQUIRE((world.shows("noServers") && !QuickLook::enabled(world.w(), "yes")));
        world.click("addServer");
        UPDRAFT_TRY(world.shows("serverName"), 5000);
        world.type("serverName", "Main office");
        world.type("serverAddressField", "http://fleet.example.com");
        REQUIRE((!world.list()->addressProblem().isEmpty() && !QuickLook::enabled(world.w(), "yes")));
        world.look("servers-1-form");
        world.type("serverAddressField", world.url().toString());
        world.click("yes");
        UPDRAFT_TRY(world.shows("serverList"), 5000);
        UPDRAFT_TRY_COMPARE(world.state(world.url()), QStringLiteral("Reachable"), 10000);

        const QUrl silent("http://127.0.0.1:1");

        KnownServers::put({ silent, "Test bench" });
        KnownServers::put({ world.otherUrl(), "Branch" });
        world.click("no");
        UPDRAFT_TRY(!world.shows("serverList"), 5000);
        world.openList();
        UPDRAFT_TRY_COMPARE(world.state(silent), QStringLiteral("Not reachable"), 10000);
        UPDRAFT_TRY_COMPARE(world.state(world.otherUrl()), QStringLiteral("Reachable"), 10000);
        REQUIRE(world.cell(silent, "tone") != world.cell(world.url(), "tone"));
        world.look("servers-2-list");

        world.list()->choose(silent.toString());
        world.click("editServer");
        UPDRAFT_COMPARE(QuickLook::text(world.w(), "serverName"), QStringLiteral("Test bench"));
        world.type("serverName", "main OFFICE");
        UPDRAFT_COMPARE(world.list()->nameProblem(), QStringLiteral("Another server has this name."));
        world.type("serverName", "Bench");
        world.type("serverAddressField", world.url().toString());
        UPDRAFT_COMPARE(world.list()->addressProblem(), QStringLiteral("It is on the list already."));
        world.type("serverAddressField", silent.toString());
        world.click("yes");
        UPDRAFT_COMPARE(world.cell(silent, "name"), QStringLiteral("Bench"));

        SavedSession::keep(world.kept, silent.toEncoded().toStdString(), "made-up");
        world.click("removeServer");
        UPDRAFT_COMPARE(world.list()->servers()->count(), 2);
        REQUIRE(!SavedSession::token(world.kept, silent.toEncoded().toStdString()));
    }

    // One on this network that nobody typed: it is listed with what is known of it, and can be chosen.
    void foundOnThisNetwork()
    {
        keys::KnownFleet known{ std::string() };
        std::string found;
        const auto root = base::Crypto::generateKeyPair().secretKey;

        const auto ask = [&](const discover::Question& question, const discover::Seeker::Enough&,
                             const discover::Seeker::Stop&) -> std::vector<discover::Answer>
        {
            const discover::Answer::About about
            {
                KeyFingerprint::of(std::string(32, 'k')),
                "Example Ltd",
                { found, {}, {} }
            };

            const auto answer = discover::Answer::parse(discover::Answer::make(question, about, root));

            return answer ? std::vector{ *answer } : std::vector<discover::Answer>();
        };

        const auto make = [&]
        {
            return std::make_shared<fleet_find::FleetFinder>(std::string(), known, ask);
        };

        FoundServers::setMake(make);

        World world;

        found = world.other.base();
        world.openList();
        UPDRAFT_TRY_COMPARE(world.cell(world.otherUrl(), "name"), QStringLiteral("Example Ltd"), 5000);
        REQUIRE(world.cell(world.otherUrl(), "line").startsWith(u"Not proven"));
        UPDRAFT_TRY_COMPARE(world.state(world.otherUrl()), QStringLiteral("Reachable"), 10000);
        world.list()->choose(world.otherUrl().toString());
        REQUIRE((!world.list()->whyNotRemove().isEmpty() && world.list()->whyNotSignIn().isEmpty()));
        world.look("servers-3-found");
        FoundServers::setMake({});
    }

    // Nothing of the one stays when the console goes to the other, and a kept sign-in is used.
    void fromOneToTheOther()
    {
        World world;

        world.enter("alice");
        world.report(
            R"({"type":"state","machine":"0000000000000010","platform":"macos-arm64","agent":"1.2.0","host_groups":[],"products":[]})");
        world.client.refresh();
        UPDRAFT_TRY(world.client.machines().size() == 1, 10000);
        UPDRAFT_COMPARE(KnownServers::all().size(), 1); // it went on the list by itself
        KnownServers::put({ world.otherUrl(), "Branch" });

        world.openList();
        UPDRAFT_COMPARE(world.list()->whyNotRemove(), QStringLiteral("It is in use."));
        world.list()->choose(world.otherUrl().toString());
        world.click("yes");
        UPDRAFT_TRY(world.shows("password"), 5000); // no sign-in is kept: it asks, and the first one is still in use
        UPDRAFT_COMPARE(world.client.server(), world.url());
        test::Wait::wait(60);
        world.type("user", "olga");
        world.type("password", test::AccountsServer::kPassword);
        world.click("yes");
        UPDRAFT_TRY(world.client.connected() && world.desk()->account().startsWith("olga"), 10000);
        UPDRAFT_COMPARE(world.client.server(), world.otherUrl());
        UPDRAFT_COMPARE(world.client.machines().size(), 0);
        UPDRAFT_COMPARE(world.desk()->server(), QStringLiteral("Branch"));
        UPDRAFT_TRY(!world.shows("password"), 5000);

        world.openList();
        world.list()->choose(world.url().toString());
        world.list()->signIn();
        UPDRAFT_COMPARE(world.client.machines().size(), 0); // not before this server said so
        UPDRAFT_TRY(world.client.connected() && world.desk()->account().startsWith("alice"), 10000);
        UPDRAFT_TRY(world.client.machines().size() == 1, 10000);
        REQUIRE(!world.shows("password"));
    }

    void aServerOnThisComputerIsOnIt()
    {
        World world;
        const QString here = world.url().toString();

        const auto find = [&here]
        {
            return QStringList{ here };
        };

        SignInModel::setFind(find);
        world.openList();
        UPDRAFT_COMPARE(world.cell(world.url(), "name"), QStringLiteral("This computer"));
        UPDRAFT_COMPARE(world.list()->whyNotRemove(), QStringLiteral("It runs on this computer."));
        SignInModel::setFind({});
    }
};

UPDRAFT_CASE(TstServersQuick, addedNamedAndRemoved)
UPDRAFT_CASE(TstServersQuick, foundOnThisNetwork)
UPDRAFT_CASE(TstServersQuick, fromOneToTheOther)
UPDRAFT_CASE(TstServersQuick, aServerOnThisComputerIsOnIt)
