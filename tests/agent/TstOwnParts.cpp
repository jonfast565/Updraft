// Updraft's other programs on a machine, kept up to date by its agent: the window, the console and the server
// (OwnParts).
#include "AgentFixture.h"
#include "Fixture.h"
#include "OwnPartsMachine.h"
#include "OwnPartsRunning.h"
#include "updraft/agent/OpenPrograms.h"
#include "updraft/agent/OwnParts.h"
#include "updraft/agent/SessionApp.h"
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
        OwnPartsMachine m(OwnParts::kConsole);
        const auto where = [&](const char* id)
        {
            return OwnParts::place(*OwnParts::find(id), m.cfg);
        };

        CHECK_EQ(where(OwnParts::kWindow)->dir, m.cfg.ownUpdate.dir + "/window");
        CHECK_EQ(where(OwnParts::kConsole)->dir, m.cfg.system.appDirAdmin + "/updraft-fleet");
        CHECK_EQ(where(OwnParts::kServer)->dir, m.cfg.system.appDirAdmin + "/updraft-fleet-server");
        CHECK(!where(OwnParts::kConsole)->here());
        REQUIRE(writeFile(m.dir() + "/version", "1.2.0\n"));
        CHECK_EQ(where(OwnParts::kConsole)->version, "1.2.0");
        REQUIRE(writeFile(m.dir() + "/version", "newest")); // not a version: as if there were none
        CHECK(!where(OwnParts::kConsole)->here());
        m.cfg.scope = Scope::User;
        CHECK(!where(OwnParts::kConsole));
        CHECK(!where(OwnParts::kServer));
        CHECK(OwnParts::find("updraft") == nullptr);
    }

    void onWindowsTheRegistrySays()
    {
        OwnPartsMachine m(OwnParts::kConsole);
        m.cfg.platform = "windows-x64";
        const auto where = [&](const char* id)
        {
            return OwnParts::place(*OwnParts::find(id), m.cfg);
        };

        CHECK(!where(OwnParts::kWindow)); // it comes with the agent
        std::string why;
        const auto registry = updraft::uds::Registry::open(m.cfg.system.sysRoot, &why);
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
        OwnPartsMachine m(OwnParts::kConsole);
        m.byHand("1.0.0");
        m.release("2.0.0");
        m.f.setPolicy(1, "2.0.0");
        m.start();
        CHECK_EQ(m.at("version"), "1.0.0\n"); // nobody granted it
        m.f.offer(m.id(), Fixture::release());
        REQUIRE(runUntilIdle(*m.e));
        CHECK_EQ(m.at("version"), "2.0.0");
        CHECK_EQ(m.installed(), "2.0.0");
        m.start();
        CHECK_EQ(m.installed(), "2.0.0");
    }

    void oneThatIsNotHereStaysAway()
    {
        OwnPartsMachine m(OwnParts::kConsole);
        m.release("2.0.0");
        m.f.setPolicy(1, "2.0.0");
        m.f.offer(m.id(), Fixture::release());
        m.start();
        CHECK(!fs::exists(m.dir()));
        std::string why;
        REQUIRE_MESSAGE(m.e->install(m.id(), "2.0.0", &why), why); // somebody chose it
        const auto done = [&]
        {
            return !m.e->busy();
        };

        REQUIRE(updraft::test::Wait::waitFor(done, 30000));
        CHECK_EQ(m.at("version"), "2.0.0"); // where it is looked for from then on
    }

    void theOwnersNo()
    {
        OwnPartsMachine m(OwnParts::kConsole);
        m.byHand("1.0.0");
        m.release("2.0.0");
        m.f.setPolicy(1, "2.0.0");
        m.f.offer(m.id(), Fixture::release());
        m.cfg.ownUpdate.enabled = false;
        m.start();
        CHECK_EQ(m.at("version"), "1.0.0\n");
    }

    void anOpenOneWaits()
    {
        OwnPartsMachine m(OwnParts::kConsole);
        m.byHand("1.0.0");
        m.release("2.0.0");
        m.f.setPolicy(1, "2.0.0");
        m.f.offer(m.id(), Fixture::release());

        {
            const OwnPartsRunning open(m.program(), false);
            UPDRAFT_TRY(OpenPrograms::under(m.dir()), 5000);
            m.start();
            CHECK_EQ(m.held(), "in-use");
            CHECK_EQ(m.at("version"), "1.0.0\n");
        }

        UPDRAFT_TRY_COMPARE(m.installed(), std::string("2.0.0"), 20000);
        CHECK_EQ(m.at("version"), "2.0.0");
        CHECK_EQ(m.opened, 0); // whoever closed the console opens it again
    }

    // The window closes itself for its update, so it comes back by itself.
    void theWindowComesBack()
    {
        OwnPartsMachine m(OwnParts::kWindow);
        m.byHand("1.0.0");
        m.release("2.0.0");
        m.f.setPolicy(1, "2.0.0");
        m.f.offer(m.id(), Fixture::release());

        {
            const OwnPartsRunning open(m.program(), false);
            UPDRAFT_TRY(OpenPrograms::under(m.dir()), 5000);
            m.start();
            CHECK_EQ(m.held(), "in-use");
        }

        UPDRAFT_TRY_COMPARE(m.installed(), std::string("2.0.0"), 20000);
        UPDRAFT_TRY_COMPARE(m.opened, 1, 10000);
        m.start();
        CHECK_EQ(m.opened, 1);
    }

    void aServerThatDoesNotStayUpGoesBack()
    {
        OwnPartsMachine m(OwnParts::kServer);
        m.byHand("1.0.0");
        m.release("1.0.0");
        m.release("2.0.0");
        m.release("3.0.0", "0"); // ends as soon as it is started
        m.f.offer(m.id(), Fixture::release());
        const OwnPartsRunning service(m.program(), true);
        UPDRAFT_TRY(OpenPrograms::under(m.dir()), 5000);
        m.f.setPolicy(1, "2.0.0");
        m.start();
        CHECK_EQ(m.installed(), "2.0.0");
        m.f.setPolicy(2, "3.0.0");
        REQUIRE(runUntilIdle(*m.e));
        UPDRAFT_TRY_COMPARE(m.installed(), std::string("2.0.0"), 20000);
        CHECK_EQ(m.at("version"), "2.0.0");
        CHECK_EQ(m.at("bin/lasts"), "60000");
        REQUIRE(runUntilIdle(*m.e)); // the next check does not try it again
        CHECK_EQ(m.installed(), "2.0.0");
        CHECK_EQ(m.at("version"), "2.0.0");
    }

    // Its files are here, but nobody made a service of it: there is nothing to wait for.
    void aServerThatDidNotRun()
    {
        OwnPartsMachine m(OwnParts::kServer);
        m.byHand("1.0.0");
        m.release("2.0.0", "0");
        m.f.setPolicy(1, "2.0.0");
        m.f.offer(m.id(), Fixture::release());
        m.start();
        CHECK_EQ(m.installed(), "2.0.0");
        CHECK_EQ(m.e->portalRemove(m.id()),
                 "required"); // whoever sits there doesn't take the server from the whole fleet
        CHECK_EQ(m.installed(), "2.0.0");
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
UPDRAFT_CASE(TstOwnParts, theOwnersNo)
UPDRAFT_CASE(TstOwnParts, anOpenOneWaits)
UPDRAFT_CASE(TstOwnParts, theWindowComesBack)
UPDRAFT_CASE(TstOwnParts, aServerThatDoesNotStayUpGoesBack)
UPDRAFT_CASE(TstOwnParts, aServerThatDidNotRun)
UPDRAFT_CASE(TstOwnParts, theWindowIsFoundBesideTheAgent)
