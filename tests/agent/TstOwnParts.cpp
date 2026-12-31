// Updraft's other programs on a machine, kept up to date by its agent: the window, the console and the server
// (OwnParts).
#include "AgentFixture.h"
#include "Fixture.h"
#include "OwnPartsMachine.h"
#include "OwnPartsRunning.h"
#include "updraft/agent/ConsoleNeeds.h"
#include "updraft/agent/SoftwarePortal.h"
#include "updraft/agent_install/OwnParts.h"
#include "updraft/agent_run/OpenPrograms.h"
#include "updraft/agent_sessions/SessionApp.h"
#include "updraft/base/Fs.h"
#include "updraft/uds/Registry.h"

#include <filesystem>

using updraft::base::Fs;
namespace fs = std::filesystem;

class TstOwnParts
{
public:
    void whereTheyAre()
    {
        OwnPartsMachine machine(OwnParts::kConsole);

        const auto where = [&](const char* id)
        {
            return OwnParts::place(*OwnParts::find(id), machine.cfg);
        };

        CHECK_EQ(where(OwnParts::kWindow)->dir, machine.cfg.ownUpdate.dir + "/window");
        CHECK_EQ(where(OwnParts::kConsole)->dir, machine.cfg.system.appDirAdmin + "/updraft-fleet");
        CHECK_EQ(where(OwnParts::kServer)->dir, machine.cfg.system.appDirAdmin + "/updraft-fleet-server");
        CHECK(!where(OwnParts::kConsole)->here());
        REQUIRE(writeFile(machine.dir() + "/version", "1.2.0\n"));
        CHECK_EQ(where(OwnParts::kConsole)->version, "1.2.0");
        REQUIRE(writeFile(machine.dir() + "/version", "newest")); // not a version: as if there were none
        CHECK(!where(OwnParts::kConsole)->here());
        machine.cfg.scope = Scope::User;
        CHECK(!where(OwnParts::kConsole));
        CHECK(!where(OwnParts::kServer));
        CHECK(OwnParts::find("updraft") == nullptr);
    }

    void onWindowsTheRegistrySays()
    {
        OwnPartsMachine machine(OwnParts::kConsole);
        machine.cfg.platform = "windows-x64";

        const auto where = [&](const char* id)
        {
            return OwnParts::place(*OwnParts::find(id), machine.cfg);
        };

        CHECK(!where(OwnParts::kWindow)); // it comes with the agent

        std::string why;
        const auto registry = updraft::uds::Registry::open(machine.cfg.system.sysRoot, &why);

        REQUIRE_MESSAGE(registry, why);

        const auto say = [&](const char* key, const std::string& value)
        {
            REQUIRE(registry->set("HKLM\\Software\\Updraft Fleet", key, { "sz", value }, &why));
        };

        CHECK(!where(OwnParts::kConsole)->here());
        say("InstallDir", "C:\\Updraft Fleet");
        say("Version", "1.2.0");
        CHECK_EQ(where(OwnParts::kConsole)->dir, "C:\\Updraft Fleet");
        CHECK_EQ(where(OwnParts::kConsole)->version, "1.2.0");
        CHECK(!where(OwnParts::kConsole)->msi);
        say("InstalledBy", "msi");
        CHECK(where(OwnParts::kConsole)->msi);
    }

    // One that somebody installed by hand is found, and gets the next version.
    void oneThatIsHereIsKeptUpToDate()
    {
        OwnPartsMachine machine(OwnParts::kConsole);

        machine.byHand("1.0.0");
        machine.release("2.0.0");
        machine.f.setPolicy(1, "2.0.0");
        machine.start();
        CHECK_EQ(machine.at("version"), "1.0.0\n"); // nobody granted it
        machine.f.offer(machine.id(), Fixture::release());
        REQUIRE(runUntilIdle(*machine.e));
        CHECK_EQ(machine.at("version"), "2.0.0");
        CHECK_EQ(machine.installed(), "2.0.0");
        machine.start();
        CHECK_EQ(machine.installed(), "2.0.0");
    }

    void oneThatIsNotHereStaysAway()
    {
        OwnPartsMachine machine(OwnParts::kConsole);

        machine.release("2.0.0");
        machine.f.setPolicy(1, "2.0.0");
        machine.f.offer(machine.id(), Fixture::release());
        machine.start();
        CHECK(!fs::exists(machine.dir()));

        std::string why;

        REQUIRE_MESSAGE(machine.e->install(machine.id(), "2.0.0", &why), why); // somebody chose it

        const auto done = [&]
        {
            return !machine.e->busy();
        };

        REQUIRE(updraft::test::Wait::waitFor(done, 30000));
        CHECK_EQ(machine.at("version"), "2.0.0"); // where it is looked for from then on
    }

    // A computer that can't show the console doesn't get it, whoever asks; one with a desktop later may.
    void notWithoutADesktop()
    {
        OwnPartsMachine machine(OwnParts::kConsole);
        const std::string desktop = machine.cfg.system.sysRoot + "/usr/share/xsessions";

        updraft::base::Fs::removeTree(desktop);
        machine.release("2.0.0");
        machine.f.setPolicy(1, "2.0.0");
        machine.f.offer(machine.id(), Fixture::release());
        machine.start();

        std::string why;

        CHECK(!machine.e->install(machine.id(), "2.0.0", &why));
        CHECK_MESSAGE(updraft::base::Text::contains(why, "no-desktop"), why);
        REQUIRE(runUntilIdle(*machine.e));
        CHECK(!fs::exists(machine.dir()));

        updraft::base::Fs::makeDirs(desktop);
        REQUIRE(runUntilIdle(*machine.e));
        REQUIRE_MESSAGE(machine.e->install(machine.id(), "2.0.0", &why), why);
    }

    void whatTheConsoleNeeds()
    {
        const auto lacks = [](const char* platform, const char* version, const char* library, bool desktop)
        {
            return ConsoleNeeds::lacks({ platform, version, library, desktop });
        };

        CHECK_EQ(lacks("windows-x64", "10.0.17763", "", true), "");
        CHECK_EQ(lacks("windows-x64", "10.0.17134", "", true), "old-system");
        CHECK_EQ(lacks("windows-x64", "", "", true), "old-system"); // nobody knows
        CHECK_EQ(lacks("windows-arm64", "10.0.26100", "", false), "no-desktop");
        CHECK_EQ(lacks("linux-x64", "", "99.1", true), "");
        CHECK_EQ(lacks("linux-x64", "", "99.1", false), "no-desktop");
        CHECK_EQ(lacks("macos-arm64", "99.0", "", true), "");

        // the installers go by the same version
        {
            const std::string source = UPDRAFT_SOURCE_DIR;
            const std::string need = ConsoleNeeds::kWindows;

            CHECK(
                updraft::base::Text::contains(readAll(source + "/installer/updraft-fleet.uds.in"), "windows>=" + need));
            CHECK(updraft::base::Text::contains(readAll(source + "/installer/updraft.wxs"),
                                                "WINBUILD &gt;= " + need.substr(need.rfind('.') + 1) + ")"));
        }
    }

    void serverCoreHasNoDesktop()
    {
        OwnPartsMachine machine(OwnParts::kConsole);
        std::string why;
        const auto registry = updraft::uds::Registry::open(machine.cfg.system.sysRoot, &why);

        REQUIRE_MESSAGE(registry, why);

        const auto say = [&](const char* name, const char* value)
        {
            REQUIRE(
                registry->set("HKLM\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", name, { "sz", value }, &why));
            return ConsoleNeeds::lacks(ConsoleNeeds::look("windows-x64", machine.cfg.system));
        };

        CHECK_EQ(say("CurrentBuildNumber", "26100"), "no-desktop"); // nobody knows its kind
        CHECK_EQ(say("InstallationType", "Server Core"), "no-desktop");
        CHECK_EQ(say("InstallationType", "Server"), "");
        CHECK_EQ(say("InstallationType", "Client"), "");
        CHECK_EQ(say("CurrentBuildNumber", "17134"), "old-system");
    }

    void theOwnersNo()
    {
        OwnPartsMachine machine(OwnParts::kConsole);

        machine.byHand("1.0.0");
        machine.release("2.0.0");
        machine.f.setPolicy(1, "2.0.0");
        machine.f.offer(machine.id(), Fixture::release());
        machine.cfg.ownUpdate.enabled = false;
        machine.start();
        CHECK_EQ(machine.at("version"), "1.0.0\n");
    }

    void anOpenOneWaits()
    {
        OwnPartsMachine machine(OwnParts::kConsole);

        machine.byHand("1.0.0");
        machine.release("2.0.0");
        machine.f.setPolicy(1, "2.0.0");
        machine.f.offer(machine.id(), Fixture::release());

        {
            const OwnPartsRunning open(machine.program(), false);

            UPDRAFT_TRY(OpenPrograms::under(machine.dir()), 5000);
            machine.start();
            CHECK_EQ(machine.held(), "in-use");
            CHECK_EQ(machine.at("version"), "1.0.0\n");
        }

        UPDRAFT_TRY_COMPARE(machine.installed(), std::string("2.0.0"), 20000);
        CHECK_EQ(machine.at("version"), "2.0.0");
        CHECK_EQ(machine.opened, 0); // whoever closed the console opens it again
    }

    // The window closes itself for its update, so it comes back by itself.
    void theWindowComesBack()
    {
        OwnPartsMachine machine(OwnParts::kWindow);

        machine.byHand("1.0.0");
        machine.release("2.0.0");
        machine.f.setPolicy(1, "2.0.0");
        machine.f.offer(machine.id(), Fixture::release());

        {
            const OwnPartsRunning open(machine.program(), false);

            UPDRAFT_TRY(OpenPrograms::under(machine.dir()), 5000);
            machine.start();
            CHECK_EQ(machine.held(), "in-use");
        }

        UPDRAFT_TRY_COMPARE(machine.installed(), std::string("2.0.0"), 20000);
        UPDRAFT_TRY_COMPARE(machine.opened, 1, 10000);
        machine.start();
        CHECK_EQ(machine.opened, 1);
    }

    void aServerThatDoesNotStayUpGoesBack()
    {
        OwnPartsMachine machine(OwnParts::kServer);

        machine.byHand("1.0.0");
        machine.release("1.0.0");
        machine.release("2.0.0");
        machine.release("3.0.0", "0"); // ends as soon as it is started
        machine.f.offer(machine.id(), Fixture::release());

        const OwnPartsRunning service(machine.program(), true);

        UPDRAFT_TRY(OpenPrograms::under(machine.dir()), 5000);
        machine.f.setPolicy(1, "2.0.0");
        machine.start();
        CHECK_EQ(machine.installed(), "2.0.0");
        machine.f.setPolicy(2, "3.0.0");
        REQUIRE(runUntilIdle(*machine.e));
        UPDRAFT_TRY_COMPARE(machine.installed(), std::string("2.0.0"), 20000);
        CHECK_EQ(machine.at("version"), "2.0.0");
        CHECK_EQ(machine.at("bin/lasts"), "60000");
        REQUIRE(runUntilIdle(*machine.e)); // the next check does not try it again
        CHECK_EQ(machine.installed(), "2.0.0");
        CHECK_EQ(machine.at("version"), "2.0.0");
    }

    // Its files are here, but nobody made a service of it: there is nothing to wait for.
    void aServerThatDidNotRun()
    {
        OwnPartsMachine machine(OwnParts::kServer);

        machine.byHand("1.0.0");
        machine.release("2.0.0", "0");
        machine.f.setPolicy(1, "2.0.0");
        machine.f.offer(machine.id(), Fixture::release());
        machine.start();
        CHECK_EQ(machine.installed(), "2.0.0");
        CHECK_EQ(machine.e->portal().remove(machine.id()),
                 "required"); // whoever sits there doesn't take the server from the whole fleet
        CHECK_EQ(machine.installed(), "2.0.0");
    }

    void theWindowIsFoundBesideTheAgent()
    {
#ifdef __linux__
        updraft::test::TempDir d;

        REQUIRE(writeFile(d.path() + "/window/bin/updraft", "x"));
        fs::create_directories(d.path() + "/bin");
        CHECK_EQ(SessionApp::program(d.path() + "/bin"), Fs::cleanPath(d.path() + "/window/bin/updraft"));
#else
        UPDRAFT_SKIP("it is a package of its own on Linux and Mac only");
#endif
    }
};

UPDRAFT_CASE(TstOwnParts, whereTheyAre)
UPDRAFT_CASE(TstOwnParts, onWindowsTheRegistrySays)
UPDRAFT_CASE(TstOwnParts, oneThatIsHereIsKeptUpToDate)
UPDRAFT_CASE(TstOwnParts, oneThatIsNotHereStaysAway)
UPDRAFT_CASE(TstOwnParts, notWithoutADesktop)
UPDRAFT_CASE(TstOwnParts, whatTheConsoleNeeds)
UPDRAFT_CASE(TstOwnParts, serverCoreHasNoDesktop)
UPDRAFT_CASE(TstOwnParts, theOwnersNo)
UPDRAFT_CASE(TstOwnParts, anOpenOneWaits)
UPDRAFT_CASE(TstOwnParts, theWindowComesBack)
UPDRAFT_CASE(TstOwnParts, aServerThatDoesNotStayUpGoesBack)
UPDRAFT_CASE(TstOwnParts, aServerThatDidNotRun)
UPDRAFT_CASE(TstOwnParts, theWindowIsFoundBesideTheAgent)
