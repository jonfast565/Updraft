// The software portal on a machine: what its catalogue offers, choosing a package, keeping it up to date, taking it off
// again and asking for one. The agent and the update source are real; brew is a script in a temporary folder.
#include "AgentFixture.h"
#include "EventSpy.h"
#include "FakeBrew.h"
#include "Fixture.h"
#include "Shop.h"
#include "support/IpcSession.h"
#include "TestEngine.h"
#include "TestService.h"
#include "updraft/agent/Catalogue.h"
#include "updraft/agent/Chosen.h"
#include "updraft/agent/PortalEndpoint.h"
#include "updraft/agent/SoftwarePortal.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_install/OwnParts.h"
#include "updraft/agent_install/OwnUpdate.h"
#include "updraft/agent_install/Removal.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/client/PortalClient.h"
#include "updraft/ipc/Client.h"
#include "updraft/model/AssignedRecord.h"
#include "updraft/model/AssignedSoftware.h"
#include "updraft/pictures/IconFiles.h"
#include "updraft/swap/Phases.h"
#include "updraft/swap/SwapDir.h"
#include "updraft/uds/Registry.h"

#include <ctime>
#include <filesystem>
#include <set>
#ifndef _WIN32
#include <fcntl.h>
#include <sys/socket.h>
#endif

using updraft::base::Json;
using updraft::base::Text;
using updraft::base::Time;
namespace fs = std::filesystem;

class TstPortal
{
public:
    // Offered, chosen, kept up to date, taken off, and offered again: by itself nothing is ever installed.
    void aPackageFromEndToEnd()
    {
        Shop shop;

        shop.stock();
        shop.start();
        CHECK_EQ(shop.installed(), "");
        CHECK_EQ(shop.state(), "available");
        CHECK_EQ(shop.at()["version"].asString(), "1.0.0");
        CHECK_EQ(shop.removeWhy(), "not-installed");
        CHECK_EQ(shop.e->portal().install("acme-app"), "");
        CHECK_EQ(shop.state(), "working");
        CHECK_EQ(shop.e->portal().install("acme-app"), "working");
        shop.settle();
        CHECK_EQ(shop.file(), "one");
        CHECK_EQ(shop.state(), "installed");
        CHECK_EQ(shop.installWhy(), "installed");
        CHECK_EQ(shop.e->portal().package("acme-app")["by"].asString(), "person");

        shop.release("2.0.0", "two");
        shop.f.setPolicy(2, "2.0.0");
        shop.check();
        CHECK_EQ(shop.file(), "two"); // chosen software is kept up to date like any other
        shop.start();                 // and that outlives a restart
        CHECK_EQ(shop.installed(), "2.0.0");

        {
            EventSpy spy(*shop.e); // gone before the agent it listens to

            CHECK_EQ(shop.e->portal().remove("acme-app"), "");
            CHECK_EQ(shop.state(), "working");
            shop.settle();
            CHECK(spy.contains("softwareChanged"));
        }

        CHECK_EQ(shop.installed(), "");
        CHECK(!fs::exists(shop.f.instDir()));
        CHECK(!shop.e->db().product("acme-app"));
        CHECK(shop.at()["failed"].isNull());
        CHECK(shop.e->db().setting("program.acme-app").empty());
        shop.check();
        shop.start();
        CHECK_EQ(shop.installed(), ""); // removed stays removed
        CHECK_EQ(shop.state(), "available");
        CHECK_EQ(shop.e->portal().install("acme-app"), "");
        shop.settle();
        CHECK_EQ(shop.file(), "two");
    }

    void whyNot()
    {
        Shop shop;

        shop.release("1.0.0", "one");
        shop.f.setPolicy(1, "1.0.0");
        shop.start();
        CHECK_EQ(shop.e->portal().list(0)["total"].asInt(), 0); // no catalogue at all is no error
        CHECK_EQ(shop.e->portal().install("acme-app"), "not-offered");
        CHECK(shop.e->portal().package("acme-app").size() == 0);

        const auto after = [&](const std::function<void(Catalog::Package&)>& change)
        {
            shop.f.offer("acme-app", Fixture::release(), change);
            shop.check();
            return shop.e->portal().install("acme-app");
        };

        const auto delay = [](auto& p)
        {
            p.listed = false;
        };

        CHECK_EQ(after(delay), "not-offered");

        const auto limitAudience = [](auto& p)
        {
            p.listed = true;
            p.audience = { "design" };
        };

        CHECK_EQ(after(limitAudience), "not-offered");

        const auto limitPlatforms = [](auto& p)
        {
            p.audience.clear();
            p.platforms = { "windows-x64" };
        };

        CHECK_EQ(after(limitPlatforms), "other-platform");
        CHECK(shop.at().size() == 0); // and it is not shown where it can't run

        const auto needApproval = [](auto& p)
        {
            p.platforms.clear();
            p.approval = true;
        };

        CHECK_EQ(after(needApproval), "approval");
        CHECK_EQ(shop.state(), "available");

        const auto breakGrant = [](auto& p)
        {
            p.approval = false;
            p.grantSignatures =
                Signatures::file(DocumentKind::Grant, p.grant, base::Crypto::generateKeyPair().secretKey);
        };

        CHECK_EQ(after(breakGrant), "not-granted");
        CHECK_EQ(shop.installed(), "");

        shop.f.offer("other", Fixture::release("acme/other"));
        shop.f.offer("acme-app", Fixture::release());
        shop.check();
        CHECK_EQ(shop.installWhy("other"), "no-version");
        CHECK_EQ(shop.state("other"), "unavailable");
        CHECK_EQ(shop.installWhy(), "");
        shop.e->setPaused(true);
        CHECK_EQ(shop.installWhy(), "paused");
        shop.e->setPaused(false);
        shop.f.channelExtra = R"(,"install_at":"2999-01-01T00:00:00Z")";
        shop.f.setPolicy(2, "1.0.0");
        shop.check();
        CHECK_EQ(shop.installWhy(), "not-yet"); // the publisher's date counts for a person, too
        shop.f.channelExtra.clear();
        shop.f.topExtra = R"("expires":"2026-12-02T00:00:00Z",)";
        shop.f.setPolicy(3, "1.0.0");
        shop.check();
        CHECK_EQ(shop.installed(), "");
        CHECK(shop.installWhy() != "");

        shop.cfg.portal.enabled = false;
        shop.start();
        CHECK_EQ(shop.e->portal().install("acme-app"), "off");
        CHECK(!shop.e->portal().list(0)["enabled"].asBool());
    }

    // A granted package `updraft` is the agent: it goes through the helper, is confirmed or put back, and is never the
    // portal's.
    void theAgentItself()
    {
        for (const bool works : { true, false })
        {
            Shop shop;

            shop.ownAgent();
            shop.f.setPolicy(1, "9.0.0");
            shop.cfg.ownUpdate.timeoutMs = works ? 30000 : 1500;
            shop.start();

            const std::string swap = updraft::selfswap::SwapDir::forStateDir(shop.cfg.stateDir);

            const auto phase = [&]
            {
                const auto st = updraft::selfswap::SwapDir(swap).readState();

                return st ? updraft::selfswap::Phases::name(st->phase) : std::string();
            };

            CHECK_EQ(shop.f.installed(shop.e->db(), OwnUpdate::kId),
                     OwnUpdate::running().toString()); // until the helper is done
            CHECK_EQ(shop.e->portal().list(0)["total"].asInt(), 0);
            CHECK_EQ(shop.e->portal().uninstall(OwnUpdate::kId, "cmd-1", nullptr), "managed");
            shop.e.reset();

            const auto done = [&]
            {
                return phase() == (works ? "starting" : "rolledBack");
            };

            REQUIRE(updraft::test::Wait::waitFor(done, 30000));
            CHECK_EQ(shop.file(), works ? "new" : "old");

            if (!works)
            {
                shop.start();
                CHECK_EQ(shop.f.installed(shop.e->db(), OwnUpdate::kId), OwnUpdate::running().toString());
                shop.start(); // and it stays so: the same version is not tried again by itself
                CHECK_EQ(shop.file(), "old");
                CHECK(!fs::exists(swap));
                continue;
            }

            shop.e = std::make_unique<TestEngine>(shop.cfg);

            std::string why;

            REQUIRE_MESSAGE(shop.e->start(&why), why);

            const auto isSwapGone = [&]
            {
                return !fs::exists(swap);
            };

            REQUIRE(updraft::test::Wait::waitFor(isSwapGone, 30000));
            CHECK_EQ(shop.f.installed(shop.e->db(), OwnUpdate::kId), "9.0.0");
            shop.check();
            shop.start(); // this program still says another number: no second round
            CHECK_EQ(shop.f.installed(shop.e->db(), OwnUpdate::kId), "9.0.0");
            CHECK(!fs::exists(swap));
        }
    }

    // From its .msi: the newer .msi, and the one before when the new agent doesn't start.
    // On Windows it is in the package that is installed already
    void theConsoleFromTheAgentsPackage()
    {
        for (const std::string code : { "0", "1603" })
        {
            Shop shop;

            shop.ownPackage();
            shop.desktop();
            shop.cfg.scope = Scope::System; // as the .msi installs it: only such an agent looks after Updraft Fleet
            shop.cfg.ownUpdate.enabled = false;
            shop.f.offer(OwnParts::kConsole, Fixture::release());
            shop.f.product = OwnParts::kConsole;
            shop.f.setPolicy(1, "9.0.0");

            const std::string version = shop.f.instDir() + "/version";

            REQUIRE(writeFile(shop.f.root + "/cached.msi", version + "\n1\n" + code + "\n"));
            shop.start();
            CHECK_EQ(shop.state(OwnParts::kConsole), "available");
            REQUIRE_EQ(shop.e->portal().install(OwnParts::kConsole), "");
            shop.settle();
            CHECK_EQ(readAll(version + ".calls"),
                     "/i updraft-1.msi /qn /norestart ADDLOCAL=Fleet MSIRESTARTMANAGERCONTROL=Disable\n");
            CHECK_EQ(shop.f.installed(shop.e->db(), OwnParts::kConsole).empty(), code != "0");
        }
    }

    // The swap has got this far, and the next agent takes over.
    static void follow(Shop& shop, bool works)
    {
        const std::string said = shop.e->history(20).dump();

        shop.e.reset();

        const updraft::selfswap::SwapDir swap(updraft::selfswap::SwapDir::forStateDir(shop.cfg.stateDir));
        const std::string wanted = works ? "starting" : "rolledBack";

        const auto done = [&]
        {
            const auto st = swap.readState();

            return st && updraft::selfswap::Phases::name(st->phase) == wanted;
        };

        REQUIRE_MESSAGE(updraft::test::Wait::waitFor(done, 30000), said);
        CHECK_EQ(readAll(shop.f.instDir() + "/version"), works ? "2" : "1");
        CHECK_EQ(shop.file(), "old"); // nothing touched the files that the system's installer keeps
        shop.e = std::make_unique<TestEngine>(shop.cfg);

        std::string why;

        REQUIRE_MESSAGE(shop.e->start(&why), why);

        const auto isSwapGone = [&]
        {
            return !fs::exists(swap.path);
        };

        REQUIRE(updraft::test::Wait::waitFor(isSwapGone, 30000));
        CHECK_EQ(shop.f.installed(shop.e->db(), OwnUpdate::kId), works ? "9.0.0" : OwnUpdate::running().toString());
    }

    void theAgentFromItsPackage()
    {
        for (const bool works : { true, false })
        {
            Shop shop;

            shop.ownPackage();
            shop.f.setPolicy(1, "9.0.0");
            shop.cfg.ownUpdate.timeoutMs = works ? 30000 : 1500;
            shop.start();
            follow(shop, works);
        }
    }

    // From its .deb: the newer .deb, and the approved one of the version that runs is fetched first, to go back to.
    void theAgentFromItsDeb()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("the stand-ins are shell scripts");
#endif

        for (const bool works : { true, false })
        {
            Shop shop;

            shop.ownDeb(true);
            shop.f.setPolicy(1, "9.0.0");
            shop.cfg.ownUpdate.timeoutMs = works ? 30000 : 1500;
            shop.start();
            follow(shop, works);
        }
    }

    void theDebStaysWithoutAWayBack()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("the stand-ins are shell scripts");
#endif

        for (const bool held : { true, false })
        {
            Shop shop;

            shop.ownDeb(held); // held by a person, or the release of the version that runs is gone
            REQUIRE((!held || writeFile(shop.f.root + "/held", "yes")));
            shop.f.setPolicy(1, "9.0.0");
            shop.start();
            CHECK_EQ(readAll(shop.f.instDir() + "/version"), "1");
            CHECK(!fs::exists(updraft::selfswap::SwapDir::forStateDir(shop.cfg.stateDir)));

            const std::string said = shop.e->history(20).dump();

            CHECK_MESSAGE(updraft::base::Text::contains(said, held ? "somebody holds" : "by hand"), said);
        }
    }

    void whenTheAgentStaysAsItIs()
    {
        const auto tried = [](const std::function<void(Shop&)>& change)
        {
            Shop shop;

            shop.ownAgent();
            shop.f.setPolicy(1, "9.0.0");
            change(shop);
            shop.start();
            CHECK_EQ(shop.file(), "old");
            return fs::exists(updraft::selfswap::SwapDir::forStateDir(shop.cfg.stateDir));
        };

        const auto turnUpdatesOff = [](Shop& s)
        {
            s.cfg.ownUpdate.enabled = false;
        };

        CHECK(!tried(turnUpdatesOff)); // the machine's owner turned it off

        const auto withdrawGrant = [](Shop& s)
        {
            s.f.withdraw(OwnUpdate::kId);
        };

        CHECK(!tried(withdrawGrant)); // nobody granted it

        const auto addOwnProduct = [](Shop& s)
        {
            ProductConfig config;
            config.name = "own";
            config.repo = updraft::RepoRef::parse("acme/own");
            config.self = true;

            s.cfg.products = { config };
        };

        CHECK(!tried(addOwnProduct));

        const auto markPackaged = [](Shop& s)
        {
            std::string err;
            const auto reg = updraft::uds::Registry::open(s.cfg.system.sysRoot, &err);

            REQUIRE_MESSAGE(reg, err);
            REQUIRE(reg->set("HKLM\\Software\\Updraft", "InstalledBy", { "sz", "msi" }, &err));
        };

        CHECK(!tried(markPackaged));
    }

    void agentJsonsProductsAreNotThePortals()
    {
        Shop shop;

        shop.stock();
        shop.cfg.products = shop.f.config().products;
        shop.start();
        CHECK_EQ(shop.installed(), "1.0.0");
        CHECK_EQ(shop.state(), "installed");
        CHECK_EQ(shop.e->portal().remove("acme-app"), "managed");
        CHECK_EQ(shop.e->portal().uninstall("acme-app", "cmd-1", nullptr),
                 "managed"); // the next check would only bring it back
    }

    // What the catalogue no longer offers stays, gets no new version, and can go.
    void withdrawn()
    {
        Shop shop;

        shop.stock();
        shop.start();
        REQUIRE_EQ(shop.e->portal().install("acme-app"), "");
        shop.settle();
        shop.release("2.0.0", "two");
        shop.f.setPolicy(2, "2.0.0");
        shop.f.withdraw("acme-app");
        shop.check();
        CHECK_EQ(shop.installed(), "1.0.0");
        CHECK_EQ(shop.state(), "withdrawn");
        CHECK_EQ(shop.at()["name"].asString(), "The acme-app");
        CHECK_EQ(shop.e->portal().remove("acme-app"), "");
        shop.settle();
        CHECK_EQ(shop.installed(), "");
        CHECK(shop.at().size() == 0);
    }

    // The fleet server signs the catalogue, but lets nothing in; and an older catalogue or grant does not come back.
    void whatTheServerCanNotDo()
    {
        Shop shop;

        shop.release("1.0.0", "one");
        shop.f.setPolicy(1, "1.0.0");

        const std::string server = shop.f.fleet.service("server", { Right::kSoftware, Right::kPolicy });

        shop.f.publishTrust();

        const auto change = [&](auto& p)
        {
            p.grantSignatures = Signatures::file(DocumentKind::Grant, p.grant, server);
        };

        shop.f.offer("acme-app", Fixture::release(), change);
        shop.start();
        CHECK_EQ(shop.e->portal().install("acme-app"), "not-granted");
        shop.f.offer("acme-app", Fixture::release());
        shop.check();
        CHECK_EQ(shop.installWhy(), "");

        const Catalog before = shop.f.catalog;

        shop.f.offer("acme-app", Grant{}); // withdrawn by a person
        shop.check();
        CHECK_EQ(shop.e->portal().install("acme-app"), "not-granted");
        shop.f.catalog.packages = before.packages; // the old grant under a new serial
        shop.f.publishCatalog();
        shop.check();
        CHECK_EQ(shop.e->portal().install("acme-app"), "not-granted");
        shop.f.offer("acme-app", Fixture::release());
        shop.check();
        CHECK_EQ(shop.installWhy(), "");

        const auto serial = shop.e->catalogue().serial();

        shop.f.catalog.serial = 1;
        shop.f.catalog.packages.clear();
        shop.f.publishCatalog();
        shop.check();
        CHECK_EQ(shop.e->catalogue().serial(), serial);
        shop.start(); // from what was saved
        CHECK_EQ(shop.e->catalogue().serial(), serial);
        CHECK_EQ(shop.installWhy(), "");
    }

    void anOldCatalogueLetsNothingIn()
    {
        Shop shop;

        shop.stock();
        shop.f.catalog.expires = Time::now() + std::chrono::hours(1);
        shop.f.publishCatalog();
        shop.start();
        CHECK_EQ(shop.installWhy(), "");

        const auto clock = []
        {
            return Time::now() + std::chrono::hours(2);
        };

        shop.e->setClock(clock);
        CHECK_EQ(shop.e->portal().install("acme-app"), "not-granted");
        CHECK(shop.e->portal().list(0)["expired"].asBool());
    }

    // The computer can lose its power at any step of a removal: afterwards everything is there and the product is
    // installed, or it is gone.
    void stoppedAnywhereWhileRemoving()
    {
        Shop shop;
        std::string why;
        const auto package =
            shop.f.makePackage("1.0.0", { { "app.txt", "one" }, { "b.txt", "b" }, { "c.txt", "c" } }, &why);

        REQUIRE_MESSAGE(!package.pkg.empty(), why);
        shop.f.publish("1.0.0", package);
        shop.f.offer("acme-app", Fixture::release());
        shop.f.setPolicy(1, "1.0.0");
        shop.start();
        REQUIRE_EQ(shop.e->portal().install("acme-app"), "");
        shop.settle();
        shop.e.reset();

        const test::TempDir shots;
        const std::vector<std::string> parts{ shop.f.state, shop.f.root + "/home", shop.f.root + "/sys" };

        const auto copy = [](const std::string& from, const std::string& to)
        {
            fs::remove_all(to);

            if (fs::exists(from))
            {
                fs::copy(from, to, fs::copy_options::recursive | fs::copy_options::copy_symlinks);
            }
        };

        const auto shot = [&](int n, std::size_t part)
        {
            return shots.path() + "/" + std::to_string(n) + "-" + std::to_string(part);
        };

        int taken = 0;
        int job = 0;

        const auto take = [&]
        {
            for (std::size_t i = 0; i < parts.size(); ++i)
            {
                copy(parts[i], shot(taken, i));
            }

            ++taken;
        };

        {
            StateDb db;

            REQUIRE(db.open(shop.f.state + "/updraft.db"));
            job = db.createJob("acme-app", "uninstall", "1.0.0", "1.0.0");
        }

        take();

        Removal::Host host;

        host.progress = [&](int, int, const std::string&)
        {
            take();
        };

        host.line = [&](const std::string&)
        {
            take();
        };

        const auto result =
            Removal::run({ job, "acme-app", "1.0.0", shop.f.state + "/updraft.db", "macos", shop.cfg, nullptr }, host);

        REQUIRE_MESSAGE(result.ok, result.error);
        take();
        REQUIRE(taken > 4);

        std::set<std::string> ends;

        for (int n = 0; n < taken; ++n)
        {
            INFO("stopped at step ", n, " of ", taken);

            for (std::size_t i = 0; i < parts.size(); ++i)
            {
                copy(shot(n, i), parts[i]);
            }

            shop.e = std::make_unique<TestEngine>(shop.cfg);
            REQUIRE_MESSAGE(shop.e->start(&why), why);

            const std::string state = shop.e->db().job(job)->state;

            ends.insert(state);

            const bool gone = shop.installed().empty();

            CHECK_EQ(gone, state == "succeeded");

            if (gone)
            {
                CHECK(!fs::exists(shop.f.instDir() + "/bin"));
            }
            else
            {
                for (const char* name : { "app.txt", "b.txt", "c.txt" })
                {
                    CHECK(fs::exists(shop.f.instDir() + "/bin/" + name));
                }
            }

            CHECK_EQ(shop.state(), gone ? "available" : "installed");
            shop.e.reset();
        }

        CHECK_EQ(ends, std::set<std::string>{ "rolledback", "succeeded" });
    }

    // A vendor's uninstaller that did not finish: nobody knows how far it came, so it is not called removed.
    void aVendorsRemovalThatStopped()
    {
        Shop shop;
        shop.cfg.stateDir = shop.f.state;

        fs::create_directories(shop.f.state);

        StateDb db;

        REQUIRE(db.open(shop.f.state + "/updraft.db"));
        REQUIRE(db.setSetting(
            Removal::vendorKey("tool"),
            R"({"installer":{"type":"custom","args":["x"],"uninstall":{"program":"/bin/false"}},"file":"/x","sha256":"","size":0})"));

        const int job = db.createJob("tool", "uninstall", "1", "1");
        const auto recover = Removal::recover(db, *db.job(job), shop.f.state);

        CHECK((!recover.ok && !recover.rolledBack && Text::contains(recover.error, "not known")));
        CHECK_EQ(Removal::refusal(db, "tool"), "");
        REQUIRE(db.setSetting(Removal::vendorKey("tool"),
                              R"({"installer":{"type":"custom","args":["x"]},"file":"/x","sha256":"","size":0})"));
        CHECK_EQ(Removal::refusal(db, "tool"), "by-hand");
        CHECK_EQ(Removal::refusal(db, "never-seen"), "by-hand");
    }

    // An install that fails leaves the package offered, not half chosen.
    void aFailedFirstInstall()
    {
        Shop shop;
        std::string why;

        shop.f.publish("1.0.0", shop.f.makePackage("1.0.0", { { "app.txt", "one" } }, &why),
                       true); // damaged on the way
        shop.f.offer("acme-app", Fixture::release());
        shop.f.setPolicy(1, "1.0.0");
        shop.start();
        REQUIRE_EQ(shop.e->portal().install("acme-app"), "");
        shop.settle();
        CHECK_EQ(shop.installed(), "");
        CHECK(!shop.e->chosen().find("acme-app"));
        CHECK_EQ(shop.state(), "available");
        CHECK_EQ(shop.at()["failed"].asString(), "install"); // for whoever looks at it
        shop.release("1.0.1", "one");
        shop.f.setPolicy(2, "1.0.1");
        shop.check();
        REQUIRE_EQ(shop.e->portal().install("acme-app"), "");
        shop.settle();
        CHECK_EQ(shop.state(), "installed");
        CHECK(shop.at()["failed"].isNull());
    }

    void whatMayNotBeRemoved()
    {
        Shop shop;

        shop.stock();

        const auto change = [](auto& p)
        {
            p.removable = false;
        };

        shop.f.offer("acme-app", Fixture::release(), change);
        shop.start();
        REQUIRE_EQ(shop.e->portal().install("acme-app"), "");
        shop.settle();
        CHECK_EQ(shop.e->portal().remove("acme-app"), "not-removable");
        CHECK_EQ(shop.e->portal().uninstall("acme-app", "cmd-1", nullptr), ""); // whoever may sign it still can
        shop.settle();
        CHECK_EQ(shop.installed(), "");
        CHECK_EQ(shop.e->db().setting("had.acme-app"), "1.0.0"); // an older one after this is going back
    }

    void systemPackages()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("brew does not run on Windows");
#endif

        if (PackageRunner::isRoot())
        {
            UPDRAFT_SKIP("brew refuses the administrator");
        }

        Shop shop;
        const FakeBrew brew;
        shop.cfg.osPackages.manager = "brew";

        shop.f.offer("cow", Fixture::system({ { "brew", "cowsay" }, { "apt", "cowsay-off" } }));
        shop.f.offer("apt-only", Fixture::system({ { "apt", "htop" } }));

        const auto policy = [&](int serial)
        {
            const std::string text =
                "{\"serial\":" + std::to_string(serial) + R"(,"packages":{"cow":{"channels":{"stable":"latest"}}}})";

            shop.f.gh.setFile("acme", "policy", "channels.json", text);
            shop.f.gh.setFile("acme", "policy", "channels.json.sig",
                              Signatures::file(DocumentKind::Policy, text, shop.f.keys.secretKey));
        };

        policy(1);
        shop.cfg.log.level = AgentConfig{}.log.level;

        const auto open = [&]
        {
            shop.e.reset();
            shop.e = std::make_unique<TestEngine>(shop.cfg);
            shop.e->machine().packageTools = brew.dirs();

            std::string why;

            REQUIRE_MESSAGE(shop.e->start(&why), why);
            shop.check();
        };

        open();
        CHECK(shop.at("apt-only").size() == 0);
        CHECK_EQ(shop.state("cow"), "available");
        CHECK(shop.at("cow")["system"].asBool());
        brew.set("broken", "x");
        REQUIRE_EQ(shop.e->portal().install("cow"), "");

        const auto done = [&]
        {
            return shop.state("cow") != "working";
        };

        CHECK(updraft::test::Wait::waitFor(done, 30000));
        CHECK_EQ(shop.state("cow"), "available");
        CHECK(!shop.e->chosen().find("cow"));
        fs::remove(brew.path("broken"));
        REQUIRE_EQ(shop.e->portal().install("cow"), "");

        const auto isInstalled = [&]
        {
            return shop.state("cow") == "installed";
        };

        CHECK(updraft::test::Wait::waitFor(isInstalled, 30000));
        CHECK(brew.has("cowsay"));
        CHECK_MESSAGE(Text::contains(shop.e->history(100).dump(), "chosen by somebody at this machine"),
                      shop.e->history(100).dump()); // at whatever level
        CHECK_EQ(shop.at("cow")["installed"].asString(), "1.0");
        open();

        const auto isInstalledAgain = [&]
        {
            return shop.state("cow") == "installed";
        };

        CHECK(updraft::test::Wait::waitFor(isInstalledAgain,
                                           30000)); // once brew was asked for something newer
        shop.f.withdraw("cow");
        shop.check();

        const auto isWithdrawn = [&]
        {
            return shop.state("cow") == "withdrawn";
        };

        CHECK(updraft::test::Wait::waitFor(isWithdrawn, 30000));
        REQUIRE_EQ(shop.e->portal().remove("cow"), ""); // also without its grant

        const auto isRemoved = [&]
        {
            return !brew.has("cowsay") && !shop.e->chosen().find("cow");
        };

        CHECK(updraft::test::Wait::waitFor(isRemoved, 30000));
    }

    void asking()
    {
        Shop shop;

        shop.stock();

        const auto change = [](auto& p)
        {
            p.approval = true;
        };

        shop.f.offer("acme-app", Fixture::release(), change);
        shop.start();
        CHECK_EQ(shop.e->portal().request("acme-app", ""),
                 "off"); // nothing about people's wishes leaves without the owner's yes
        shop.cfg.report.requests = true;
        shop.cfg.report.url = "http://127.0.0.1:9/v1/report";
        shop.cfg.report.state = false;
        shop.start();

        auto now = Time::now();

        const auto clock = [&]
        {
            return now;
        };

        shop.e->setClock(clock);
        CHECK_EQ(shop.e->portal().request("acme-app", std::string(301, 'x')), "note");
        CHECK_EQ(shop.e->portal().request("acme-app", "a\x01"), "note");
        CHECK_EQ(shop.e->portal().request("acme-app", "for the drawings"), "");
        CHECK_EQ(shop.e->portal().request("acme-app", ""), "asked");
        now += std::chrono::hours(25);
        CHECK_EQ(shop.e->portal().request("acme-app", ""), "");
        CHECK_EQ(shop.e->portal().install("acme-app"), "approval");

        const auto allowAtOnce = [](auto& p)
        {
            p.approval = false;
        };

        shop.f.offer("acme-app", Fixture::release(), allowAtOnce);
        shop.check();
        CHECK_EQ(shop.e->portal().request("acme-app", ""), "not-needed");
    }

    // The fleet puts it here, although nobody at the machine chose it, may choose it or even sees it.
    void theFleetPutsItHere()
    {
        Shop shop;

        shop.stock();

        const auto change = [](auto& p)
        {
            p.approval = true;
            p.listed = false;
        };

        shop.f.offer("acme-app", Fixture::release(), change);
        shop.assign(R"({"acme-app":{"number":1,"required":true},"unknown":{"number":1,"required":false}})");
        shop.start();
        shop.settle();
        CHECK_EQ(shop.file(), "one");
        CHECK_EQ(shop.e->portal().package("acme-app")["by"].asString(), "fleet");
        CHECK_EQ(shop.e->portal().remove("acme-app"), "required");
        CHECK_EQ(shop.e->portal().uninstall("acme-app", "cmd-1", nullptr),
                 ""); // whoever may sign it still can, and it comes back
        shop.settle();
        CHECK_EQ(shop.installed(), "");

        shop.assign(R"({"acme-app":{"number":2,"required":false}})"); // once: whoever is there may take it off again
        shop.start();
        shop.settle();
        CHECK_EQ(shop.installed(), "1.0.0");
        CHECK_EQ(shop.e->portal().remove("acme-app"), "");
        shop.settle();
        shop.check();
        shop.settle();
        CHECK_EQ(shop.installed(), "");
        shop.assign(R"({"acme-app":{"number":3,"required":false}})"); // the fleet asks again
        shop.start();
        shop.settle();
        CHECK_EQ(shop.installed(), "1.0.0");
        shop.assign("{}"); // it ends: what is here stays, and may go now
        shop.start();
        CHECK_EQ(shop.installed(), "1.0.0");
        CHECK_EQ(shop.removeWhy(), "");
    }

    // It obeys what holds any automatic install, and gives up instead of trying for ever.
    void assignedButNotNow()
    {
        Shop shop;

        shop.stock();
        shop.assign(R"({"acme-app":{"number":1,"required":false}})");

        auto now = Time::now();
        std::string why;

        const auto noon = [&]
        {
            std::time_t result = std::chrono::system_clock::to_time_t(now);
            std::tm local = *std::localtime(&result);

            return now + std::chrono::hours(12 - local.tm_hour);
        };

        now = noon();

        shop.clock = [&]
        {
            return now;
        };

        shop.cfg.maintenanceWindow =
            *MaintenanceWindow::fromJson(*Json::parse(R"({"start":"02:00","end":"03:00"})"), &why);
        shop.start();
        shop.settle();
        CHECK_EQ(shop.installed(), "");
        shop.cfg.maintenanceWindow = {};
        fs::create_directories(shop.f.root + "/home");
        REQUIRE(updraft::base::Fs::writeFileAtomic(
            shop.f.instDir(), "in the way")); // a file where its folder should be: it can't be installed
        shop.start();

        const auto tries = [&]
        {
            shop.check();
            shop.settle();
            return updraft::AssignedRecord::parse(shop.e->db().setting("portal.assigned"));
        };

        const updraft::AssignedSoftware::Item item
        {
            1,
            false
        };

        shop.settle();
        CHECK_EQ(tries().why("acme-app", item), "");
        CHECK_FALSE(tries().due("acme-app", item, now)); // it rests between two tries

        for (int i = 0; i < 3; ++i)
        {
            now += std::chrono::minutes(31);
            tries();
        }

        CHECK_EQ(tries().why("acme-app", item), "failed");
        fs::remove(shop.f.instDir());
        now += std::chrono::hours(5);
        tries();
        CHECK_EQ(shop.installed(), "");
        shop.assign(R"({"acme-app":{"number":2,"required":false}})");
        shop.start();
        shop.settle();
        CHECK_EQ(shop.installed(), "1.0.0");
    }

    void aDeniedRequest()
    {
        Shop shop;

        shop.stock();

        const auto change = [](auto& p)
        {
            p.approval = true;
        };

        shop.f.offer("acme-app", Fixture::release(), change);
        shop.cfg.report.requests = true;
        shop.cfg.report.url = "http://127.0.0.1:9/v1/report";
        shop.cfg.report.state = false;
        shop.start();
        CHECK_EQ(shop.e->portal().request("acme-app", ""), "");
        CHECK(shop.at()["declined"].isNull());
        shop.assign("{}", R"(["acme-app"])");
        shop.start();
        CHECK(shop.at()["declined"].asBool());
        CHECK_EQ(shop.e->portal().request("acme-app", "please"), ""); // and may be asked for again
    }

    // The socket ordinary users reach: the portal, and nothing an administrator can do.
    void theSocket()
    {
        Shop shop;

        shop.stock();

        TestService svc(shop.cfg);
        std::string why;

        REQUIRE_MESSAGE(svc.start(&why), why);
        REQUIRE(svc.portalEndpoint());
        REQUIRE(runUntilIdle(svc.engine()));

        updraft::test::IpcSession session(updraft::test::TestLoop::loop());

        REQUIRE_MESSAGE(session.connectTo(ipc::Client::portalName(shop.cfg.ipcName)), session.error());

        for (const char* method :
             { "status", "install", "rollback", "pause", "setSettings", "uninstall", "products", "log", "" })
        {
            CHECK_MESSAGE(session.callSync(method, { { "id", "acme-app" }, { "product", "acme-app" } }).failed(),
                          method);
        }

        const auto list = session.callSync("portal");

        REQUIRE(!list.failed());
        CHECK_EQ(list.result["packages"][0]["id"].asString(), "acme-app");
        CHECK(session.callSync("portalPackage", { { "id", "../x" } }).failed());
        CHECK(!session.callSync("portalPackage", { { "id", "acme-app" } }).failed());
        REQUIRE(!session.callSync("portalInstall", { { "id", "acme-app" } }).failed());

        const auto done = [&]
        {
            return shop.f.installed(svc.engine().db()) == "1.0.0" && !svc.engine().busy();
        };

        CHECK(updraft::test::Wait::waitFor(done, 30000));
        CHECK((session.heard("portalChanged") && session.heard("portalProgress")));
        REQUIRE(!session.callSync("checkNow").failed());

        const auto toldOfCheck = [&]
        {
            return session.heard("portalChecking") && !svc.engine().busy();
        };

        CHECK(updraft::test::Wait::waitFor(toldOfCheck, 30000));
        REQUIRE(!session.callSync("portalRemove", { { "id", "acme-app" } }).failed());

        const auto isRemoved = [&]
        {
            return !svc.engine().db().product("acme-app");
        };

        CHECK(updraft::test::Wait::waitFor(isRemoved, 30000));
    }

    static std::string picture(int shade)
    {
        pictures::Picture currentPicture(32, 32);

        for (int i = 0; i < 32 * 32; ++i)
        {
            currentPicture.set(i % 32, i / 32, std::uint8_t(shade), std::uint8_t(i / 4), 40, 255);
        }

        return pictures::IconFiles::of(currentPicture).png;
    }

    // Pictures come when somebody looks, are kept, and are never anything but what the catalogue names.
    void thePictures()
    {
        Shop shop;

        shop.stock();

        std::vector<std::string> pngs;
        std::vector<std::string> hashes;

        for (int i = 0; i < 4; ++i)
        {
            pngs.push_back(picture(60 * i));
            hashes.push_back(base::Crypto::sha256Hex(pngs.back()));

            const auto change = [&](auto& p)
            {
                p.icon = hashes.back();
            };

            shop.f.offer("app-" + std::to_string(i), Fixture::release(), change);
        }

        const auto publish = [&](int i, const std::string& bytes)
        {
            shop.f.gh.setFile("acme", "policy", "icons/" + hashes[std::size_t(i)] + ".png", bytes);
        };

        publish(0, pngs[0]);
        publish(1, pngs[0]); // another picture than the one named
        publish(2, pngs[2].substr(0, 40));
        shop.start();

        auto now = Time::now();

        const auto clock = [&]
        {
            return now;
        };

        shop.e->setClock(clock);

        const auto fetched = [&](int i)
        {
            return shop.f.gh.requestsMatching("/repos/acme/policy/contents/icons/" + hashes[std::size_t(i)]).size();
        };

        const auto look = [&](int i)
        {
            const Json first = shop.e->portal().icon(hashes[std::size_t(i)]);
            if (!first["coming"].asBool())
            {
                return base::Crypto::fromBase64Up(first["png"].asString(), 1 << 20).value_or("");
            }

            EventSpy spy(*shop.e);

            const auto done = [&]
            {
                return spy.contains("softwareIcon");
            };

            CHECK(updraft::test::Wait::waitFor(done, 30000));
            return base::Crypto::fromBase64Up(shop.e->portal().icon(hashes[std::size_t(i)])["png"].asString(), 1 << 20)
                .value_or("");
        };

        CHECK_EQ(shop.e->portal().icon(std::string(64, 'a')).size(), 0); // nothing the catalogue does not name
        CHECK_EQ(shop.e->portal().icon("../state.sqlite").size(), 0);
        CHECK(look(0) == pngs[0]);

        for (int i = 1; i < 4; ++i)
        {
            CHECK_EQ(look(i), "");
        }

        const auto before = fetched(1);

        CHECK_EQ(look(1), "");
        CHECK_EQ(fetched(1), before); // not asked for again at once
        publish(1, pngs[1]);
        now += std::chrono::minutes(11);
        CHECK(look(1) == pngs[1]);
        shop.start();

        const auto kept = fetched(0);

        CHECK(look(0) == pngs[0]);
        CHECK_EQ(fetched(0), kept); // from the disk

        const std::string file = shop.cfg.stateDir + "/icons/" + hashes[0] + ".png";

        REQUIRE(base::Fs::writeFileAtomic(file, "damaged"));
        CHECK(look(0) == pngs[0]);
        shop.f.withdraw("app-0");
        shop.check();
        CHECK(!fs::exists(file)); // gone with its package
        CHECK(fs::exists(shop.cfg.stateDir + "/icons/" + hashes[1] + ".png"));
    }

    // What the windows use, against a real agent: the whole way from the list to the installed file, and an agent that
    // comes and goes.
    void theClient()
    {
        Shop shop;

        shop.stock();

        const std::string png = picture(200);
        const std::string hash = base::Crypto::sha256Hex(png);

        shop.f.gh.setFile("acme", "policy", "icons/" + hash + ".png", png);

        const auto change = [&](auto& p)
        {
            p.icon = hash;
            p.description = "All about it";
        };

        shop.f.offer("acme-app", Fixture::release(), change);

        client::PortalClient portalClient(updraft::test::TestLoop::loop(),
                                          { shop.cfg.ipcName + "-none", shop.cfg.ipcName });
        std::string icon;
        std::string answers;
        int changes = 0;
        client::PortalClient::Listener listener;

        listener.changed = [&]
        {
            ++changes;
        };

        listener.icon = [&](const std::string& h, const std::string& bytes)
        {
            if (h == hash)
            {
                icon = bytes;
            }
        };

        listener.answered = [&](const std::string& verb, const std::string& id, const std::string& why)
        {
            answers += verb + " " + id + " " + why + ";";
        };

        portalClient.setListener(listener);
        portalClient.setEvery(std::chrono::milliseconds(50));
        portalClient.start();
        CHECK((changes == 1 && !portalClient.connected())); // there is none, and it says so

        const auto waitFor = [](const std::function<bool()>& f)
        {
            return updraft::test::Wait::waitFor(f, 30000);
        };

        const auto state = [&]
        {
            const Json* package = portalClient.package("acme-app");

            return package ? (*package)["state"].asString() : std::string();
        };

        {
            TestService svc(shop.cfg);
            std::string why;

            REQUIRE_MESSAGE(svc.start(&why), why);
            REQUIRE(runUntilIdle(svc.engine()));

            const auto done = [&]
            {
                return portalClient.loaded() && portalClient.offers() && state() == "available";
            };

            CHECK(waitFor(done));
            portalClient.wantIcon(hash);
            portalClient.wantIcon(hash);

            const auto hasIcon = [&]
            {
                return icon == png;
            };

            CHECK(waitFor(hasIcon));
            portalClient.loadDetails("acme-app");

            const auto hasDetails = [&]
            {
                return portalClient.detailsOf("acme-app")["description"].asString() == "All about it";
            };

            CHECK(waitFor(hasDetails));
            portalClient.install("acme-app");

            const auto isInstalled = [&]
            {
                return state() == "installed";
            };

            CHECK(waitFor(isInstalled));
            portalClient.install("acme-app");

            const auto hasBothAnswers = [&]
            {
                return answers == "install acme-app ;install acme-app installed;";
            };

            CHECK(waitFor(hasBothAnswers));
            CHECK_EQ(shop.file(), "one");
        }

        const auto isDisconnected = [&]
        {
            return !portalClient.connected() && !portalClient.loaded();
        };

        CHECK(waitFor(isDisconnected));
        portalClient.remove("acme-app");

        const auto hasRefusal = [&]
        {
            return answers.ends_with("remove acme-app not connected to the update agent;");
        };

        CHECK(waitFor(hasRefusal));

        TestService again(shop.cfg);
        std::string why;

        REQUIRE_MESSAGE(again.start(&why), why);

        const auto isBack = [&]
        {
            return portalClient.loaded() && state() == "installed";
        };

        CHECK(waitFor(isBack));
    }

    // One line on the socket has a limit: a long catalogue comes in parts, each package once.
    void aLongCatalogue()
    {
        Shop shop;

        for (int i = 0; i < 1500; ++i)
        {
            const std::string id = "app-" + std::to_string(i);
            Catalog::Package package;
            package.id = id;
            package.name = id;
            package.summary = std::string(150, 's');
            Grant grant = Fixture::release();
            grant.package = id;
            grant.number = 1;
            grant.issued = shop.f.fleet.start;
            package.grant = grant.dump();
            package.grantSignatures = Signatures::file(DocumentKind::Grant, package.grant, shop.f.keys.secretKey);

            shop.f.catalog.packages.push_back(std::move(package));
        }

        shop.f.publishCatalog();
        shop.f.setPolicy(1, "1.0.0");
        shop.start();

        std::set<std::string> seen;

        std::size_t offset = 0;
        for (int parts = 0; parts < 20; ++parts)
        {
            const Json part = shop.e->portal().list(offset);

            CHECK(part.dump().size() < 900 * 1024);

            for (const Json& p : part["packages"].array())
            {
                CHECK(seen.insert(p["id"].asString()).second);
            }

            if (part["next"].isNull())
            {
                break;
            }

            offset = std::size_t(part["next"].asInt());
        }

        CHECK_EQ(seen.size(), 1500);
        CHECK_EQ(shop.e->portal().list(99999)["packages"].array().size(), 0);
    }
};

UPDRAFT_CASE(TstPortal, aPackageFromEndToEnd)
UPDRAFT_CASE(TstPortal, whyNot)
UPDRAFT_CASE(TstPortal, theAgentItself)
UPDRAFT_CASE(TstPortal, theConsoleFromTheAgentsPackage)
UPDRAFT_CASE(TstPortal, theAgentFromItsPackage)
UPDRAFT_CASE(TstPortal, theAgentFromItsDeb)
UPDRAFT_CASE(TstPortal, theDebStaysWithoutAWayBack)
UPDRAFT_CASE(TstPortal, whenTheAgentStaysAsItIs)
UPDRAFT_CASE(TstPortal, agentJsonsProductsAreNotThePortals)
UPDRAFT_CASE(TstPortal, withdrawn)
UPDRAFT_CASE(TstPortal, whatTheServerCanNotDo)
UPDRAFT_CASE(TstPortal, anOldCatalogueLetsNothingIn)
UPDRAFT_CASE(TstPortal, stoppedAnywhereWhileRemoving)
UPDRAFT_CASE(TstPortal, aVendorsRemovalThatStopped)
UPDRAFT_CASE(TstPortal, aFailedFirstInstall)
UPDRAFT_CASE(TstPortal, whatMayNotBeRemoved)
UPDRAFT_CASE(TstPortal, systemPackages)
UPDRAFT_CASE(TstPortal, asking)
UPDRAFT_CASE(TstPortal, theFleetPutsItHere)
UPDRAFT_CASE(TstPortal, assignedButNotNow)
UPDRAFT_CASE(TstPortal, aDeniedRequest)
UPDRAFT_CASE(TstPortal, theSocket)
UPDRAFT_CASE(TstPortal, thePictures)
UPDRAFT_CASE(TstPortal, theClient)
UPDRAFT_CASE(TstPortal, aLongCatalogue)
