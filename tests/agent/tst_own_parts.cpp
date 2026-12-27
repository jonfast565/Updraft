// Updraft's other programs on a machine, kept up to date by its agent: the window, the console and the server (OwnParts).
#include "AgentFixture.h"
#include "updraft/agent/OpenPrograms.h"
#include "updraft/agent/OwnParts.h"
#include "updraft/agent/PendingRelease.h"
#include "updraft/agent/SessionApp.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/uds/Registry.h"

#include <atomic>
#include <filesystem>
#include <thread>

using updraft::base::Fs;
using updraft::base::Process;
namespace fs = std::filesystem;

namespace
{

// A Linux machine with a system agent. The packages only copy files, so it can be played on every system.
struct Machine
{
    Fixture f;
    AgentConfig cfg;
    std::unique_ptr<TestEngine> e;
    int opened = 0;
    static constexpr const char* kPlatform = "linux-x64";

    explicit Machine(const std::string& part)
    {
        REQUIRE(f.init());
        f.product = part;
        cfg = f.config();
        cfg.products.clear();
        cfg.scope = Scope::System;
        cfg.platform = kPlatform;
        cfg.allowForeignTarget = true;
        cfg.ownUpdate.dir = f.root + "/opt/updraft";
        cfg.ownUpdate.confirmMs = 1500;
        cfg.ownUpdate.timeoutMs = 6000;
    }

    std::string id() const { return f.product; }

    std::string dir() const { return OwnParts::place(*OwnParts::find(f.product), cfg)->dir; }

    std::string at(const std::string& file) const { return readAll(dir() + "/" + file); }

    // `lasts`: what the package's stand-in for a service is told (own_part_stand_in.cpp)
    void release(const std::string& version, const std::string& lasts = "60000")
    {
        std::string why;
        f.sectionExtra = "  FileWrite \"$INSTDIR/version\" \"$VERSION\"\n";
        const auto p = f.makePackage(version, { { "lasts", lasts } }, &why, kPlatform);
        REQUIRE_MESSAGE(!p.pkg.empty(), why);
        const std::string manifest = "{\"product\":\"" + id() + "\",\"version\":\"" + version +
                                     "\",\"released\":\"2026-12-01T10:00:00Z\",\"artifacts\":[{\"platform\":\"" +
                                     kPlatform + "\",\"asset\":\"" + p.asset +
                                     "\",\"size\":" + std::to_string(p.pkg.size()) + ",\"sha256\":\"" + p.sha + "\"}]}",
                          tag = "v" + version;
        f.gh.addAsset("acme", "app", tag, p.asset, p.pkg);
        f.gh.addAsset("acme", "app", tag, "manifest.json", manifest);
        f.gh.addAsset("acme", "app", tag, "manifest.json.sig",
                      std::string(Signatures::file(DocumentKind::Release, std::string_view(manifest),
                                                   std::string_view(f.keys.secretKey))));
    }

    // As if somebody had put it there by hand, with a program in it.
    void byHand(const std::string& version)
    {
        REQUIRE(writeFile(dir() + "/version", version + "\n"));
        REQUIRE(writeFile(dir() + "/bin/lasts", "60000"));
        fs::copy_file(Fs::path(UPDRAFT_STAND_IN), Fs::path(program()), fs::copy_options::overwrite_existing);
    }

    std::string program() const { return dir() + "/bin/" + Fs::utf8(Fs::path(UPDRAFT_STAND_IN).filename()); }

    TestEngine& start()
    {
        e.reset();
        e = std::make_unique<TestEngine>(cfg);
        e->setOpenAppInterval(std::chrono::milliseconds(100));
        e->setWindowOpener(
            [this]
            {
                ++opened;
                return std::string();
            });
        std::string why;
        REQUIRE_MESSAGE(e->start(&why), why);
        REQUIRE(runUntilIdle(*e));
        return *e;
    }

    std::string installed() const { return f.installed(e->db(), id()); }

    std::string held() const { return PendingRelease::load(e->db(), id()).reason(); }
};

// The part's program, open for as long as this lives. As a service it is started again when it ends, and when it was updated.
class Running
{
public:
    Running(std::string program, bool service)
        : m_thread(
              [this, program = std::move(program), service]
              {
                  run(program, service);
              })
    {}

    ~Running()
    {
        m_stop = true;
        m_thread.join();
    }

private:
    void run(const std::string& program, bool service)
    {
        const std::string told = program.substr(0, program.find_last_of('/')) + "/lasts";
        do
        {
            const std::string before = readAll(told);
            Process::Options o;
            o.cancelled = [&]
            {
                return m_stop.load() || (service && readAll(told) != before);
            };

            Process::run(program, {}, o);
        } while (service && !m_stop);
    }

    std::atomic<bool> m_stop{ false };
    std::thread m_thread;
};

} // namespace

class TstOwnParts
{
public:
    void whereTheyAre()
    {
        Machine m(OwnParts::kConsole);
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
        Machine m(OwnParts::kConsole);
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
        Machine m(OwnParts::kConsole);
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
        Machine m(OwnParts::kConsole);
        m.release("2.0.0");
        m.f.setPolicy(1, "2.0.0");
        m.f.offer(m.id(), Fixture::release());
        m.start();
        CHECK(!fs::exists(m.dir()));
        std::string why;
        REQUIRE_MESSAGE(m.e->install(m.id(), "2.0.0", &why), why); // somebody chose it
        REQUIRE(updraft::test::Wait::waitFor(
            [&]
            {
                return !m.e->busy();
            },
            30000));
        CHECK_EQ(m.at("version"), "2.0.0"); // where it is looked for from then on
    }

    void theOwnersNo()
    {
        Machine m(OwnParts::kConsole);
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
        Machine m(OwnParts::kConsole);
        m.byHand("1.0.0");
        m.release("2.0.0");
        m.f.setPolicy(1, "2.0.0");
        m.f.offer(m.id(), Fixture::release());

        {
            const Running open(m.program(), false);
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
        Machine m(OwnParts::kWindow);
        m.byHand("1.0.0");
        m.release("2.0.0");
        m.f.setPolicy(1, "2.0.0");
        m.f.offer(m.id(), Fixture::release());

        {
            const Running open(m.program(), false);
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
        Machine m(OwnParts::kServer);
        m.byHand("1.0.0");
        m.release("1.0.0");
        m.release("2.0.0");
        m.release("3.0.0", "0"); // ends as soon as it is started
        m.f.offer(m.id(), Fixture::release());
        const Running service(m.program(), true);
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
        Machine m(OwnParts::kServer);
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
