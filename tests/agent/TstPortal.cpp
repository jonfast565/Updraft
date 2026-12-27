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
#include "updraft/agent/OwnUpdate.h"
#include "updraft/agent/PortalEndpoint.h"
#include "updraft/agent/Removal.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/client/PortalClient.h"
#include "updraft/pictures/IconFiles.h"
#include "updraft/swap/Phases.h"
#include "updraft/swap/SwapDir.h"
#include "updraft/uds/Registry.h"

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
        Shop s;
        s.stock();
        s.start();
        CHECK_EQ(s.installed(), "");
        CHECK_EQ(s.state(), "available");
        CHECK_EQ(s.at()["version"].asString(), "1.0.0");
        CHECK_EQ(s.removeWhy(), "not-installed");
        CHECK_EQ(s.e->portalInstall("acme-app"), "");
        CHECK_EQ(s.state(), "working");
        CHECK_EQ(s.e->portalInstall("acme-app"), "working");
        s.settle();
        CHECK_EQ(s.file(), "one");
        CHECK_EQ(s.state(), "installed");
        CHECK_EQ(s.installWhy(), "installed");
        CHECK_EQ(s.e->portalPackage("acme-app")["by"].asString(), "person");

        s.release("2.0.0", "two");
        s.f.setPolicy(2, "2.0.0");
        s.check();
        CHECK_EQ(s.file(), "two"); // chosen software is kept up to date like any other
        s.start();                 // and that outlives a restart
        CHECK_EQ(s.installed(), "2.0.0");

        {
            EventSpy spy(*s.e); // gone before the agent it listens to
            CHECK_EQ(s.e->portalRemove("acme-app"), "");
            CHECK_EQ(s.state(), "working");
            s.settle();
            CHECK(spy.contains("softwareChanged"));
        }

        CHECK_EQ(s.installed(), "");
        CHECK(!fs::exists(s.f.instDir()));
        CHECK(!s.e->db().product("acme-app"));
        CHECK(s.at()["failed"].isNull());
        CHECK(s.e->db().setting("program.acme-app").empty());
        s.check();
        s.start();
        CHECK_EQ(s.installed(), ""); // removed stays removed
        CHECK_EQ(s.state(), "available");
        CHECK_EQ(s.e->portalInstall("acme-app"), "");
        s.settle();
        CHECK_EQ(s.file(), "two");
    }

    void whyNot()
    {
        Shop s;
        s.release("1.0.0", "one");
        s.f.setPolicy(1, "1.0.0");
        s.start();
        CHECK_EQ(s.e->portal(0)["total"].asInt(), 0); // no catalogue at all is no error
        CHECK_EQ(s.e->portalInstall("acme-app"), "not-offered");
        CHECK(s.e->portalPackage("acme-app").size() == 0);

        const auto after = [&](const std::function<void(Catalog::Package&)>& change)
        {
            s.f.offer("acme-app", Fixture::release(), change);
            s.check();
            return s.e->portalInstall("acme-app");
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
        CHECK(s.at().size() == 0); // and it is not shown where it can't run
        const auto needApproval = [](auto& p)
        {
            p.platforms.clear();
            p.approval = true;
        };

        CHECK_EQ(after(needApproval), "approval");
        CHECK_EQ(s.state(), "available");
        const auto breakGrant = [](auto& p)
        {
            p.approval = false;
            p.grantSignatures =
                Signatures::file(DocumentKind::Grant, p.grant, base::Crypto::generateKeyPair().secretKey);
        };

        CHECK_EQ(after(breakGrant), "not-granted");
        CHECK_EQ(s.installed(), "");

        s.f.offer("other", Fixture::release("acme/other"));
        s.f.offer("acme-app", Fixture::release());
        s.check();
        CHECK_EQ(s.installWhy("other"), "no-version");
        CHECK_EQ(s.state("other"), "unavailable");
        CHECK_EQ(s.installWhy(), "");
        s.e->setPaused(true);
        CHECK_EQ(s.installWhy(), "paused");
        s.e->setPaused(false);
        s.f.channelExtra = R"(,"install_at":"2999-01-01T00:00:00Z")";
        s.f.setPolicy(2, "1.0.0");
        s.check();
        CHECK_EQ(s.installWhy(), "not-yet"); // the publisher's date counts for a person, too
        s.f.channelExtra.clear();
        s.f.topExtra = R"("expires":"2026-12-02T00:00:00Z",)";
        s.f.setPolicy(3, "1.0.0");
        s.check();
        CHECK_EQ(s.installed(), "");
        CHECK(s.installWhy() != "");

        s.cfg.portal.enabled = false;
        s.start();
        CHECK_EQ(s.e->portalInstall("acme-app"), "off");
        CHECK(!s.e->portal(0)["enabled"].asBool());
    }

    // A granted package `updraft` is the agent: it goes through the helper, is confirmed or put back, and is never the
    // portal's.
    void theAgentItself()
    {
        for (const bool works : { true, false })
        {
            Shop s;
            s.ownAgent();
            s.f.setPolicy(1, "9.0.0");
            s.cfg.ownUpdate.timeoutMs = works ? 30000 : 1500;
            s.start();
            const std::string swap = updraft::selfswap::SwapDir::forStateDir(s.cfg.stateDir);
            const auto phase = [&]
            {
                const auto st = updraft::selfswap::SwapDir(swap).readState();
                return st ? updraft::selfswap::Phases::name(st->phase) : std::string();
            };

            CHECK_EQ(s.f.installed(s.e->db(), OwnUpdate::kId),
                     OwnUpdate::running().toString()); // until the helper is done
            CHECK_EQ(s.e->portal(0)["total"].asInt(), 0);
            CHECK_EQ(s.e->uninstall(OwnUpdate::kId, "cmd-1", nullptr), "managed");
            s.e.reset();
            const auto done = [&]
            {
                return phase() == (works ? "starting" : "rolledBack");
            };

            REQUIRE(updraft::test::Wait::waitFor(done, 30000));
            CHECK_EQ(s.file(), works ? "new" : "old");

            if (!works)
            {
                s.start();
                CHECK_EQ(s.f.installed(s.e->db(), OwnUpdate::kId), OwnUpdate::running().toString());
                s.start(); // and it stays so: the same version is not tried again by itself
                CHECK_EQ(s.file(), "old");
                CHECK(!fs::exists(swap));
                continue;
            }

            s.e = std::make_unique<TestEngine>(s.cfg);
            std::string why;
            REQUIRE_MESSAGE(s.e->start(&why), why);
            const auto isSwapGone = [&]
            {
                return !fs::exists(swap);
            };

            REQUIRE(updraft::test::Wait::waitFor(isSwapGone, 30000));
            CHECK_EQ(s.f.installed(s.e->db(), OwnUpdate::kId), "9.0.0");
            s.check();
            s.start(); // this program still says another number: no second round
            CHECK_EQ(s.f.installed(s.e->db(), OwnUpdate::kId), "9.0.0");
            CHECK(!fs::exists(swap));
        }
    }

    void whenTheAgentStaysAsItIs()
    {
        const auto tried = [](const std::function<void(Shop&)>& change)
        {
            Shop s;
            s.ownAgent();
            s.f.setPolicy(1, "9.0.0");
            change(s);
            s.start();
            CHECK_EQ(s.file(), "old");
            return fs::exists(updraft::selfswap::SwapDir::forStateDir(s.cfg.stateDir));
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
            ProductConfig p;
            p.name = "own";
            p.repo = updraft::RepoRef::parse("acme/own");
            p.self = true;
            s.cfg.products = { p };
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
        Shop s;
        s.stock();
        s.cfg.products = s.f.config().products;
        s.start();
        CHECK_EQ(s.installed(), "1.0.0");
        CHECK_EQ(s.state(), "installed");
        CHECK_EQ(s.e->portalRemove("acme-app"), "managed");
        CHECK_EQ(s.e->uninstall("acme-app", "cmd-1", nullptr), "managed"); // the next check would only bring it back
    }

    // What the catalogue no longer offers stays, gets no new version, and can go.
    void withdrawn()
    {
        Shop s;
        s.stock();
        s.start();
        REQUIRE_EQ(s.e->portalInstall("acme-app"), "");
        s.settle();
        s.release("2.0.0", "two");
        s.f.setPolicy(2, "2.0.0");
        s.f.withdraw("acme-app");
        s.check();
        CHECK_EQ(s.installed(), "1.0.0");
        CHECK_EQ(s.state(), "withdrawn");
        CHECK_EQ(s.at()["name"].asString(), "The acme-app");
        CHECK_EQ(s.e->portalRemove("acme-app"), "");
        s.settle();
        CHECK_EQ(s.installed(), "");
        CHECK(s.at().size() == 0);
    }

    // The fleet server signs the catalogue, but lets nothing in; and an older catalogue or grant does not come back.
    void whatTheServerCanNotDo()
    {
        Shop s;
        s.release("1.0.0", "one");
        s.f.setPolicy(1, "1.0.0");
        const std::string server = s.f.fleet.service("server", { Right::kSoftware, Right::kPolicy });
        s.f.publishTrust();
        const auto change = [&](auto& p)
        {
            p.grantSignatures = Signatures::file(DocumentKind::Grant, p.grant, server);
        };

        s.f.offer("acme-app", Fixture::release(), change);
        s.start();
        CHECK_EQ(s.e->portalInstall("acme-app"), "not-granted");
        s.f.offer("acme-app", Fixture::release());
        s.check();
        CHECK_EQ(s.installWhy(), "");
        const Catalog before = s.f.catalog;
        s.f.offer("acme-app", Grant{}); // withdrawn by a person
        s.check();
        CHECK_EQ(s.e->portalInstall("acme-app"), "not-granted");
        s.f.catalog.packages = before.packages; // the old grant under a new serial
        s.f.publishCatalog();
        s.check();
        CHECK_EQ(s.e->portalInstall("acme-app"), "not-granted");
        s.f.offer("acme-app", Fixture::release());
        s.check();
        CHECK_EQ(s.installWhy(), "");
        const auto serial = s.e->catalogue().serial();
        s.f.catalog.serial = 1;
        s.f.catalog.packages.clear();
        s.f.publishCatalog();
        s.check();
        CHECK_EQ(s.e->catalogue().serial(), serial);
        s.start(); // from what was saved
        CHECK_EQ(s.e->catalogue().serial(), serial);
        CHECK_EQ(s.installWhy(), "");
    }

    void anOldCatalogueLetsNothingIn()
    {
        Shop s;
        s.stock();
        s.f.catalog.expires = Time::now() + std::chrono::hours(1);
        s.f.publishCatalog();
        s.start();
        CHECK_EQ(s.installWhy(), "");
        const auto clock = []
        {
            return Time::now() + std::chrono::hours(2);
        };

        s.e->setClock(clock);
        CHECK_EQ(s.e->portalInstall("acme-app"), "not-granted");
        CHECK(s.e->portal(0)["expired"].asBool());
    }

    // The computer can lose its power at any step of a removal: afterwards everything is there and the product is
    // installed, or it is gone.
    void stoppedAnywhereWhileRemoving()
    {
        Shop s;
        std::string why;
        const auto p = s.f.makePackage("1.0.0", { { "app.txt", "one" }, { "b.txt", "b" }, { "c.txt", "c" } }, &why);
        REQUIRE_MESSAGE(!p.pkg.empty(), why);
        s.f.publish("1.0.0", p);
        s.f.offer("acme-app", Fixture::release());
        s.f.setPolicy(1, "1.0.0");
        s.start();
        REQUIRE_EQ(s.e->portalInstall("acme-app"), "");
        s.settle();
        s.e.reset();

        const test::TempDir shots;
        const std::vector<std::string> parts{ s.f.state, s.f.root + "/home", s.f.root + "/sys" };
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
            REQUIRE(db.open(s.f.state + "/updraft.db"));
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

        const auto r =
            Removal::run({ job, "acme-app", "1.0.0", s.f.state + "/updraft.db", "macos", s.cfg, nullptr }, host);
        REQUIRE_MESSAGE(r.ok, r.error);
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

            s.e = std::make_unique<TestEngine>(s.cfg);
            REQUIRE_MESSAGE(s.e->start(&why), why);
            const std::string state = s.e->db().job(job)->state;
            ends.insert(state);
            const bool gone = s.installed().empty();
            CHECK_EQ(gone, state == "succeeded");

            if (gone)
            {
                CHECK(!fs::exists(s.f.instDir() + "/bin"));
            }
            else
            {
                for (const char* name : { "app.txt", "b.txt", "c.txt" })
                {
                    CHECK(fs::exists(s.f.instDir() + "/bin/" + name));
                }
            }

            CHECK_EQ(s.state(), gone ? "available" : "installed");
            s.e.reset();
        }

        CHECK_EQ(ends, std::set<std::string>{ "rolledback", "succeeded" });
    }

    // A vendor's uninstaller that did not finish: nobody knows how far it came, so it is not called removed.
    void aVendorsRemovalThatStopped()
    {
        Shop s;
        s.cfg.stateDir = s.f.state;
        fs::create_directories(s.f.state);
        StateDb db;
        REQUIRE(db.open(s.f.state + "/updraft.db"));
        REQUIRE(db.setSetting(
            Removal::vendorKey("tool"),
            R"({"installer":{"type":"custom","args":["x"],"uninstall":{"program":"/bin/false"}},"file":"/x","sha256":"","size":0})"));
        const int job = db.createJob("tool", "uninstall", "1", "1");
        const auto r = Removal::recover(db, *db.job(job), s.f.state);
        CHECK((!r.ok && !r.rolledBack && Text::contains(r.error, "not known")));
        CHECK_EQ(Removal::refusal(db, "tool"), "");
        REQUIRE(db.setSetting(Removal::vendorKey("tool"),
                              R"({"installer":{"type":"custom","args":["x"]},"file":"/x","sha256":"","size":0})"));
        CHECK_EQ(Removal::refusal(db, "tool"), "by-hand");
        CHECK_EQ(Removal::refusal(db, "never-seen"), "by-hand");
    }

    // An install that fails leaves the package offered, not half chosen.
    void aFailedFirstInstall()
    {
        Shop s;
        std::string why;
        s.f.publish("1.0.0", s.f.makePackage("1.0.0", { { "app.txt", "one" } }, &why), true); // damaged on the way
        s.f.offer("acme-app", Fixture::release());
        s.f.setPolicy(1, "1.0.0");
        s.start();
        REQUIRE_EQ(s.e->portalInstall("acme-app"), "");
        s.settle();
        CHECK_EQ(s.installed(), "");
        CHECK(!s.e->chosen().find("acme-app"));
        CHECK_EQ(s.state(), "available");
        CHECK_EQ(s.at()["failed"].asString(), "install"); // for whoever looks at it
        s.release("1.0.1", "one");
        s.f.setPolicy(2, "1.0.1");
        s.check();
        REQUIRE_EQ(s.e->portalInstall("acme-app"), "");
        s.settle();
        CHECK_EQ(s.state(), "installed");
        CHECK(s.at()["failed"].isNull());
    }

    void whatMayNotBeRemoved()
    {
        Shop s;
        s.stock();
        const auto change = [](auto& p)
        {
            p.removable = false;
        };

        s.f.offer("acme-app", Fixture::release(), change);
        s.start();
        REQUIRE_EQ(s.e->portalInstall("acme-app"), "");
        s.settle();
        CHECK_EQ(s.e->portalRemove("acme-app"), "not-removable");
        CHECK_EQ(s.e->uninstall("acme-app", "cmd-1", nullptr), ""); // whoever may sign it still can
        s.settle();
        CHECK_EQ(s.installed(), "");
        CHECK_EQ(s.e->db().setting("had.acme-app"), "1.0.0"); // an older one after this is going back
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

        Shop s;
        const FakeBrew brew;
        s.cfg.osPackages.manager = "brew";
        s.f.offer("cow", Fixture::system({ { "brew", "cowsay" }, { "apt", "cowsay-off" } }));
        s.f.offer("apt-only", Fixture::system({ { "apt", "htop" } }));
        const auto policy = [&](int serial)
        {
            const std::string text =
                "{\"serial\":" + std::to_string(serial) + R"(,"packages":{"cow":{"channels":{"stable":"latest"}}}})";
            s.f.gh.setFile("acme", "policy", "channels.json", text);
            s.f.gh.setFile("acme", "policy", "channels.json.sig",
                           Signatures::file(DocumentKind::Policy, text, s.f.keys.secretKey));
        };

        policy(1);
        s.cfg.log.level = AgentConfig{}.log.level;
        const auto open = [&]
        {
            s.e.reset();
            s.e = std::make_unique<TestEngine>(s.cfg);
            s.e->setPackageTools(brew.dirs());
            std::string why;
            REQUIRE_MESSAGE(s.e->start(&why), why);
            s.check();
        };

        open();
        CHECK(s.at("apt-only").size() == 0);
        CHECK_EQ(s.state("cow"), "available");
        CHECK(s.at("cow")["system"].asBool());
        brew.set("broken", "x");
        REQUIRE_EQ(s.e->portalInstall("cow"), "");
        const auto done = [&]
        {
            return s.state("cow") != "working";
        };

        CHECK(updraft::test::Wait::waitFor(done, 30000));
        CHECK_EQ(s.state("cow"), "available");
        CHECK(!s.e->chosen().find("cow"));
        fs::remove(brew.path("broken"));
        REQUIRE_EQ(s.e->portalInstall("cow"), "");
        const auto isInstalled = [&]
        {
            return s.state("cow") == "installed";
        };

        CHECK(updraft::test::Wait::waitFor(isInstalled, 30000));
        CHECK(brew.has("cowsay"));
        CHECK_MESSAGE(Text::contains(s.e->history(100).dump(), "chosen by somebody at this machine"),
                      s.e->history(100).dump()); // at whatever level
        CHECK_EQ(s.at("cow")["installed"].asString(), "1.0");
        open();
        const auto isInstalledAgain = [&]
        {
            return s.state("cow") == "installed";
        };

        CHECK(updraft::test::Wait::waitFor(isInstalledAgain,
                                           30000)); // once brew was asked for something newer
        s.f.withdraw("cow");
        s.check();
        const auto isWithdrawn = [&]
        {
            return s.state("cow") == "withdrawn";
        };

        CHECK(updraft::test::Wait::waitFor(isWithdrawn, 30000));
        REQUIRE_EQ(s.e->portalRemove("cow"), ""); // also without its grant
        const auto isRemoved = [&]
        {
            return !brew.has("cowsay") && !s.e->chosen().find("cow");
        };

        CHECK(updraft::test::Wait::waitFor(isRemoved, 30000));
    }

    void asking()
    {
        Shop s;
        s.stock();
        const auto change = [](auto& p)
        {
            p.approval = true;
        };

        s.f.offer("acme-app", Fixture::release(), change);
        s.start();
        CHECK_EQ(s.e->portalRequest("acme-app", ""),
                 "off"); // nothing about people's wishes leaves without the owner's yes
        s.cfg.report.requests = true;
        s.cfg.report.url = "http://127.0.0.1:9/v1/report";
        s.cfg.report.state = false;
        s.start();
        auto now = Time::now();
        const auto clock = [&]
        {
            return now;
        };

        s.e->setClock(clock);
        CHECK_EQ(s.e->portalRequest("acme-app", std::string(301, 'x')), "note");
        CHECK_EQ(s.e->portalRequest("acme-app", "a\x01"), "note");
        CHECK_EQ(s.e->portalRequest("acme-app", "for the drawings"), "");
        CHECK_EQ(s.e->portalRequest("acme-app", ""), "asked");
        now += std::chrono::hours(25);
        CHECK_EQ(s.e->portalRequest("acme-app", ""), "");
        CHECK_EQ(s.e->portalInstall("acme-app"), "approval");
        const auto allowAtOnce = [](auto& p)
        {
            p.approval = false;
        };

        s.f.offer("acme-app", Fixture::release(), allowAtOnce);
        s.check();
        CHECK_EQ(s.e->portalRequest("acme-app", ""), "not-needed");
    }

    // The fleet puts it here, although nobody at the machine chose it, may choose it or even sees it.
    void theFleetPutsItHere()
    {
        Shop s;
        s.stock();
        const auto change = [](auto& p)
        {
            p.approval = true;
            p.listed = false;
        };

        s.f.offer("acme-app", Fixture::release(), change);
        s.assign(R"({"acme-app":{"number":1,"required":true},"unknown":{"number":1,"required":false}})");
        s.start();
        s.settle();
        CHECK_EQ(s.file(), "one");
        CHECK_EQ(s.e->portalPackage("acme-app")["by"].asString(), "fleet");
        CHECK_EQ(s.e->portalRemove("acme-app"), "required");
        CHECK_EQ(s.e->uninstall("acme-app", "cmd-1", nullptr), ""); // whoever may sign it still can, and it comes back
        s.settle();
        CHECK_EQ(s.installed(), "");

        s.assign(R"({"acme-app":{"number":2,"required":false}})"); // once: whoever is there may take it off again
        s.start();
        s.settle();
        CHECK_EQ(s.installed(), "1.0.0");
        CHECK_EQ(s.e->portalRemove("acme-app"), "");
        s.settle();
        s.check();
        s.settle();
        CHECK_EQ(s.installed(), "");
        s.assign(R"({"acme-app":{"number":3,"required":false}})"); // the fleet asks again
        s.start();
        s.settle();
        CHECK_EQ(s.installed(), "1.0.0");
        s.assign("{}"); // it ends: what is here stays, and may go now
        s.start();
        CHECK_EQ(s.installed(), "1.0.0");
        CHECK_EQ(s.removeWhy(), "");
    }

    // It obeys what holds any automatic install, and gives up instead of trying for ever.
    void assignedButNotNow()
    {
        Shop s;
        s.stock();
        s.assign(R"({"acme-app":{"number":1,"required":false}})");
        auto now = Time::now();
        std::string why;
        const auto noon = [&]
        {
            std::time_t t = std::chrono::system_clock::to_time_t(now);
            std::tm local = *std::localtime(&t);
            return now + std::chrono::hours(12 - local.tm_hour);
        };

        now = noon();
        s.clock = [&]
        {
            return now;
        };

        s.cfg.maintenanceWindow =
            *MaintenanceWindow::fromJson(*Json::parse(R"({"start":"02:00","end":"03:00"})"), &why);
        s.start();
        s.settle();
        CHECK_EQ(s.installed(), "");
        s.cfg.maintenanceWindow = {};
        fs::create_directories(s.f.root + "/home");
        REQUIRE(updraft::base::Fs::writeFileAtomic(
            s.f.instDir(), "in the way")); // a file where its folder should be: it can't be installed
        s.start();
        const auto tries = [&]
        {
            s.check();
            s.settle();
            return updraft::AssignedRecord::parse(s.e->db().setting("portal.assigned"));
        };

        const updraft::AssignedSoftware::Item item
        {
            1,
            false
        };

        s.settle();
        CHECK_EQ(tries().why("acme-app", item), "");
        CHECK_FALSE(tries().due("acme-app", item, now)); // it rests between two tries

        for (int i = 0; i < 3; ++i)
        {
            now += std::chrono::minutes(31);
            tries();
        }

        CHECK_EQ(tries().why("acme-app", item), "failed");
        fs::remove(s.f.instDir());
        now += std::chrono::hours(5);
        tries();
        CHECK_EQ(s.installed(), "");
        s.assign(R"({"acme-app":{"number":2,"required":false}})");
        s.start();
        s.settle();
        CHECK_EQ(s.installed(), "1.0.0");
    }

    void aDeniedRequest()
    {
        Shop s;
        s.stock();
        const auto change = [](auto& p)
        {
            p.approval = true;
        };

        s.f.offer("acme-app", Fixture::release(), change);
        s.cfg.report.requests = true;
        s.cfg.report.url = "http://127.0.0.1:9/v1/report";
        s.cfg.report.state = false;
        s.start();
        CHECK_EQ(s.e->portalRequest("acme-app", ""), "");
        CHECK(s.at()["declined"].isNull());
        s.assign("{}", R"(["acme-app"])");
        s.start();
        CHECK(s.at()["declined"].asBool());
        CHECK_EQ(s.e->portalRequest("acme-app", "please"), ""); // and may be asked for again
    }

    // The socket ordinary users reach: the portal, and nothing an administrator can do.
    void theSocket()
    {
        Shop s;
        s.stock();
        TestService svc(s.cfg);
        std::string why;
        REQUIRE_MESSAGE(svc.start(&why), why);
        REQUIRE(svc.portalEndpoint());
        REQUIRE(runUntilIdle(svc.engine()));
        updraft::test::IpcSession c(updraft::test::TestLoop::loop());
        REQUIRE_MESSAGE(c.connectTo(ipc::Client::portalName(s.cfg.ipcName)), c.error());

        for (const char* method :
             { "status", "install", "rollback", "pause", "setSettings", "uninstall", "products", "log", "" })
        {
            CHECK_MESSAGE(c.callSync(method, { { "id", "acme-app" }, { "product", "acme-app" } }).failed(), method);
        }

        const auto list = c.callSync("portal");
        REQUIRE(!list.failed());
        CHECK_EQ(list.result["packages"][0]["id"].asString(), "acme-app");
        CHECK(c.callSync("portalPackage", { { "id", "../x" } }).failed());
        CHECK(!c.callSync("portalPackage", { { "id", "acme-app" } }).failed());
        REQUIRE(!c.callSync("portalInstall", { { "id", "acme-app" } }).failed());
        const auto done = [&]
        {
            return s.f.installed(svc.engine().db()) == "1.0.0" && !svc.engine().busy();
        };

        CHECK(updraft::test::Wait::waitFor(done, 30000));
        CHECK((c.heard("portalChanged") && c.heard("portalProgress")));
        REQUIRE(!c.callSync("portalRemove", { { "id", "acme-app" } }).failed());
        const auto isRemoved = [&]
        {
            return !svc.engine().db().product("acme-app");
        };

        CHECK(updraft::test::Wait::waitFor(isRemoved, 30000));
    }

    static std::string picture(int shade)
    {
        pictures::Picture p(32, 32);

        for (int i = 0; i < 32 * 32; ++i)
        {
            p.set(i % 32, i / 32, std::uint8_t(shade), std::uint8_t(i / 4), 40, 255);
        }

        return pictures::IconFiles::of(p).png;
    }

    // Pictures come when somebody looks, are kept, and are never anything but what the catalogue names.
    void thePictures()
    {
        Shop s;
        s.stock();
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

            s.f.offer("app-" + std::to_string(i), Fixture::release(), change);
        }

        const auto publish = [&](int i, const std::string& bytes)
        {
            s.f.gh.setFile("acme", "policy", "icons/" + hashes[std::size_t(i)] + ".png", bytes);
        };

        publish(0, pngs[0]);
        publish(1, pngs[0]); // another picture than the one named
        publish(2, pngs[2].substr(0, 40));
        s.start();
        auto now = Time::now();
        const auto clock = [&]
        {
            return now;
        };

        s.e->setClock(clock);
        const auto fetched = [&](int i)
        {
            return s.f.gh.requestsMatching("/repos/acme/policy/contents/icons/" + hashes[std::size_t(i)]).size();
        };

        const auto look = [&](int i)
        {
            const Json first = s.e->portalIcon(hashes[std::size_t(i)]);
            if (!first["coming"].asBool())
            {
                return base::Crypto::fromBase64Up(first["png"].asString(), 1 << 20).value_or("");
            }

            EventSpy spy(*s.e);
            const auto done = [&]
            {
                return spy.contains("softwareIcon");
            };

            CHECK(updraft::test::Wait::waitFor(done, 30000));
            return base::Crypto::fromBase64Up(s.e->portalIcon(hashes[std::size_t(i)])["png"].asString(), 1 << 20)
                .value_or("");
        };

        CHECK_EQ(s.e->portalIcon(std::string(64, 'a')).size(), 0); // nothing the catalogue does not name
        CHECK_EQ(s.e->portalIcon("../state.sqlite").size(), 0);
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
        s.start();
        const auto kept = fetched(0);
        CHECK(look(0) == pngs[0]);
        CHECK_EQ(fetched(0), kept); // from the disk
        const std::string file = s.cfg.stateDir + "/icons/" + hashes[0] + ".png";
        REQUIRE(base::Fs::writeFileAtomic(file, "damaged"));
        CHECK(look(0) == pngs[0]);
        s.f.withdraw("app-0");
        s.check();
        CHECK(!fs::exists(file)); // gone with its package
        CHECK(fs::exists(s.cfg.stateDir + "/icons/" + hashes[1] + ".png"));
    }

    // What the windows use, against a real agent: the whole way from the list to the installed file, and an agent that
    // comes and goes.
    void theClient()
    {
        Shop s;
        s.stock();
        const std::string png = picture(200);
        const std::string hash = base::Crypto::sha256Hex(png);
        s.f.gh.setFile("acme", "policy", "icons/" + hash + ".png", png);
        const auto change = [&](auto& p)
        {
            p.icon = hash;
            p.description = "All about it";
        };

        s.f.offer("acme-app", Fixture::release(), change);
        client::PortalClient c(updraft::test::TestLoop::loop(), { s.cfg.ipcName + "-none", s.cfg.ipcName });
        std::string icon;
        std::string answers;
        int changes = 0;
        client::PortalClient::Listener l;
        l.changed = [&]
        {
            ++changes;
        };

        l.icon = [&](const std::string& h, const std::string& bytes)
        {
            if (h == hash)
            {
                icon = bytes;
            }
        };

        l.answered = [&](const std::string& verb, const std::string& id, const std::string& why)
        {
            answers += verb + " " + id + " " + why + ";";
        };

        c.setListener(l);
        c.setEvery(std::chrono::milliseconds(50));
        c.start();
        CHECK((changes == 1 && !c.connected())); // there is none, and it says so
        const auto waitFor = [](const std::function<bool()>& f)
        {
            return updraft::test::Wait::waitFor(f, 30000);
        };

        const auto state = [&]
        {
            const Json* p = c.package("acme-app");
            return p ? (*p)["state"].asString() : std::string();
        };

        {
            TestService svc(s.cfg);
            std::string why;
            REQUIRE_MESSAGE(svc.start(&why), why);
            REQUIRE(runUntilIdle(svc.engine()));
            const auto done = [&]
            {
                return c.loaded() && c.offers() && state() == "available";
            };

            CHECK(waitFor(done));
            c.wantIcon(hash);
            c.wantIcon(hash);
            const auto hasIcon = [&]
            {
                return icon == png;
            };

            CHECK(waitFor(hasIcon));
            c.loadDetails("acme-app");
            const auto hasDetails = [&]
            {
                return c.detailsOf("acme-app")["description"].asString() == "All about it";
            };

            CHECK(waitFor(hasDetails));
            c.install("acme-app");
            const auto isInstalled = [&]
            {
                return state() == "installed";
            };

            CHECK(waitFor(isInstalled));
            c.install("acme-app");
            const auto hasBothAnswers = [&]
            {
                return answers == "install acme-app ;install acme-app installed;";
            };

            CHECK(waitFor(hasBothAnswers));
            CHECK_EQ(s.file(), "one");
        }

        const auto isDisconnected = [&]
        {
            return !c.connected() && !c.loaded();
        };

        CHECK(waitFor(isDisconnected));
        c.remove("acme-app");
        const auto hasRefusal = [&]
        {
            return answers.ends_with("remove acme-app not connected to the update agent;");
        };

        CHECK(waitFor(hasRefusal));
        TestService again(s.cfg);
        std::string why;
        REQUIRE_MESSAGE(again.start(&why), why);
        const auto isBack = [&]
        {
            return c.loaded() && state() == "installed";
        };

        CHECK(waitFor(isBack));
    }

    // One line on the socket has a limit: a long catalogue comes in parts, each package once.
    void aLongCatalogue()
    {
        Shop s;

        for (int i = 0; i < 1500; ++i)
        {
            const std::string id = "app-" + std::to_string(i);
            Catalog::Package p;
            p.id = id;
            p.name = id;
            p.summary = std::string(150, 's');
            Grant g = Fixture::release();
            g.package = id;
            g.number = 1;
            g.issued = s.f.fleet.start;
            p.grant = g.dump();
            p.grantSignatures = Signatures::file(DocumentKind::Grant, p.grant, s.f.keys.secretKey);
            s.f.catalog.packages.push_back(std::move(p));
        }

        s.f.publishCatalog();
        s.f.setPolicy(1, "1.0.0");
        s.start();
        std::set<std::string> seen;

        std::size_t offset = 0;
        for (int parts = 0; parts < 20; ++parts)
        {
            const Json part = s.e->portal(offset);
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
        CHECK_EQ(s.e->portal(99999)["packages"].array().size(), 0);
    }
};

UPDRAFT_CASE(TstPortal, aPackageFromEndToEnd)
UPDRAFT_CASE(TstPortal, whyNot)
UPDRAFT_CASE(TstPortal, theAgentItself)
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
