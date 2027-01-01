// A new fleet with the real server program: what is there afterwards, and that nothing is when it fails.
#include "Rig.h"
#include "support/Fetch.h"
#include "support/ServerProcess.h"
#include "support/Test.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/JsonParseOptions.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/db/Database.h"
#include "updraft/fleet_setup/NewFleet.h"
#include "updraft/fleet_setup/ServerUnit.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/keys/KeyRef.h"

using namespace updraft;
using base::Fs;
using fleet_setup::NewFleet;
using fleet_setup::OwnServer;
using fleet_setup::ServerUnit;
using test::ServerProcess;

namespace
{

struct TstNewFleet
{
    void makesEverythingAtOnce()
    {
        Rig rig;

        UPDRAFT_COMPARE(rig.fleet.whyNot(), std::string());

        const std::string why = rig.fleet.serve(rig.wanted);

        REQUIRE_MESSAGE(why.empty(), why);
        REQUIRE(base::TrustedPath::isPrivate(rig.folder));
        REQUIRE(!Fs::existsAny(rig.folder + "/first.json"));
        REQUIRE((!rig.ring.approver() && !rig.known.root())); // nothing else has changed yet

        const std::string config = *Fs::readFile(rig.folder + "/server.json", 1 << 16);

        REQUIRE(
            (config.find("admin_token") == std::string::npos && config.find("a few good words") == std::string::npos));

        UPDRAFT_COMPARE(rig.fleet.adopt(), std::string());
        UPDRAFT_COMPARE(rig.known.root()->name(), std::string("Example Ltd"));

        const auto me = rig.known.holder(rig.ring.approver()->publicKey);

        REQUIRE(me);
        UPDRAFT_COMPARE(me->id, std::string("alex"));
        REQUIRE((me->allows(Right::kGrant) && me->allows("command:terminal")));

        const Trust trust = rig.known.trust();
        const Account* server = trust.file()->find(NewFleet::kServer);

        REQUIRE((server && server->kind == Account::Kind::Service && server->allows(Right::kPolicy) &&
                 !server->allows(Right::kGrant)));
        REQUIRE(rig.ring.hasRootKey(rig.known.root()->key()));

        REQUIRE(!rig.ring.savedRoot()->copied); // it stays until there is another copy

        const std::string copy = rig.dir.path() + "/root.key";

        UPDRAFT_COMPARE(rig.ring.copyRootTo(copy), std::string());
        REQUIRE(base::TrustedPath::isPrivate(copy));

        const auto key = keys::ApprovalKey::load(keys::KeyRef::file(copy));

        REQUIRE((key.ok() && keys::ApprovalKey::publicKeyOf(key.key) == rig.known.root()->key()));
        rig.fleet.undo(); // too late: nothing is taken away
        REQUIRE((rig.server->running() && Fs::existsAny(rig.folder)));

        NewFleet again
        {
            {
                FLEET_SERVER_EXE,
                rig.folder,
                std::make_shared<ServerProcess>(),
                base::PasswordHash::cheapest()
            },
            rig.ring,
            rig.known
        };

        REQUIRE(!again.whyNot().empty());
        UPDRAFT_COMPARE(again.serve(rig.wanted), again.whyNot());
        again.undo();
        REQUIRE(Fs::existsAny(rig.folder));
    }

    // For other computers without a certificate from elsewhere: it makes one, and this computer knows it.
    void makesACertificateOfItsOwn()
    {
        Rig rig;
        rig.wanted.host = "fleet.invalid"; // nobody has that name: this computer goes there by itself

        const std::string why = rig.fleet.serve(rig.wanted);

        REQUIRE_MESSAGE(why.empty(), why);

        const std::string url = rig.fleet.url();

        UPDRAFT_COMPARE(url, "https://fleet.invalid:" + std::to_string(rig.wanted.port));

        const auto answers = [&url]
        {
            io::HttpRequest request;
            request.url = url + "/admin/sign-in";

            return test::Fetch::run(std::move(request)).status == 200;
        };

        UPDRAFT_TRY(answers(), 10000);
        OwnServer::stopDirect(rig.folder); // the next start of a program
        REQUIRE(!answers());
        REQUIRE(OwnServer::goDirect(rig.folder));
        REQUIRE(answers());
        rig.fleet.undo();
        REQUIRE((!answers() && !OwnServer::goDirect(rig.folder)));
    }

    void leavesNothingWhenItFails()
    {
        const auto blocker = std::make_unique<Rig>(); // another server has the port

        UPDRAFT_COMPARE(blocker->fleet.serve(blocker->wanted), std::string());
        std::this_thread::sleep_for(std::chrono::seconds(1));

        Rig taken;
        taken.wanted.port = blocker->wanted.port;
        const std::string why = taken.fleet.serve(taken.wanted);

        REQUIRE_MESSAGE(why.find("could not start") != std::string::npos, why);
        REQUIRE((!Fs::existsAny(taken.folder) && !taken.server->running()));

        Rig refused;
        refused.server->refuses = "no";

        UPDRAFT_COMPARE(refused.fleet.serve(refused.wanted), std::string("no"));
        REQUIRE((!Fs::existsAny(refused.folder) && refused.server->stops > 0));

        Rig full; // the key store takes nothing

        UPDRAFT_COMPARE(full.fleet.serve(full.wanted), std::string());
        full.store->full = true;
        REQUIRE(!full.fleet.adopt().empty());
        full.fleet.undo();
        REQUIRE(
            (!Fs::existsAny(full.folder) && !full.server->running() && !full.known.root() && !full.ring.approver()));
    }

    void saysWhatIsWrongBefore()
    {
        UPDRAFT_COMPARE(NewFleet::userProblem("Alex"), std::string());

        for (const char* bad : { "alex@example.com", "fleet-server", "-x", "a b" })
        {
            REQUIRE_MESSAGE(!NewFleet::userProblem(bad).empty(), bad);
        }

        REQUIRE((!NewFleet::passwordProblem("short", "alex").empty() &&
                 NewFleet::passwordProblem("a few good words", "alex").empty()));
        UPDRAFT_COMPARE(NewFleet::hostProblem("fleet.example.com"), std::string());

        for (const char* bad : { "https://fleet.example.com", "fleet.example.com:8444", "a/b", "me@x" })
        {
            REQUIRE_MESSAGE(!NewFleet::hostProblem(bad).empty(), bad);
        }

        Rig rig;

        REQUIRE(Fs::writeFileAtomic(rig.dir.path() + "/x.pem", "nothing"));
        REQUIRE((!NewFleet::pemProblem(rig.dir.path() + "/x.pem", false).empty() &&
                 !NewFleet::pemProblem(rig.dir.path() + "/none.pem", true).empty()));
        rig.wanted.host = "fleet.example.com"; // half of what https takes
        rig.wanted.tlsCert = rig.dir.path() + "/x.pem";
        REQUIRE(!rig.fleet.serve(rig.wanted).empty());
        REQUIRE(!Fs::existsAny(rig.folder));
    }

    // The server is a copy of the one the console brings. A newer one takes over with everything in it; one that ends
    // at once gives way.
    void aNewerConsoleBringsANewerServer()
    {
        Rig rig;

        const auto carried = [&](const std::string& version, bool works)
        {
            const std::string dir = rig.dir.path() + "/carried-" + version;
            const std::string program = dir + "/bin/updraftfleetd";

            REQUIRE((Fs::makeDirs(dir + "/bin") && Fs::writeFileAtomic(dir + "/version", version + "\n")));

            if (works)
            {
                std::filesystem::create_symlink(FLEET_SERVER_EXE,
                                                Fs::path(program)); // copied as the file it is in the real one
            }
            else
            {
                REQUIRE(Fs::writeFileAtomic(program, "#!/bin/sh\necho '" + version +
                                                         " '$$ > \"$(dirname \"$2\")/ready\"\nexit 1\n"));
            }

            if (!works)
            {
                std::filesystem::permissions(Fs::path(program), std::filesystem::perms::owner_all);
            }

            return *OwnServer::Carried::at(dir);
        };

        const std::string now = SERVER_VERSION;

        const auto first = carried("0.0.1", true);
        NewFleet fleet
        {
            {
                first.dir + "/bin/updraftfleetd",
                rig.folder,
                rig.server,
                base::PasswordHash::cheapest(),
                8444,
                first
            },
            rig.ring,
            rig.known
        };

        const std::string why = fleet.serve(rig.wanted);

        REQUIRE_MESSAGE(why.empty(), why);
        UPDRAFT_COMPARE(fleet.adopt(), std::string());

        OwnServer own(rig.folder, rig.server);

        own.setPatience({ std::chrono::seconds(20), std::chrono::seconds(1) });
        UPDRAFT_COMPARE(own.used(), std::string("0.0.1"));
        REQUIRE(!own.due(carried("0.0.0", true)));

        const std::atomic<bool> stop{ false };
        const auto next = carried(now, true);

        REQUIRE(own.due(next));

        auto done = own.update(next, stop);

        REQUIRE_MESSAGE(done.problem.empty(), done.problem);
        UPDRAFT_COMPARE(done.version, now);
        UPDRAFT_COMPARE(own.used(), now);
        REQUIRE(!own.due(next));

        const auto broken = carried("9.0.0", false);

        REQUIRE(own.due(broken));
        own.setPatience(
        {
            std::chrono::seconds(3), std::chrono::seconds(4)
        }); // it says that it is ready, and is not there any more
        done = own.update(broken, stop);
        REQUIRE(!done.problem.empty());
        UPDRAFT_COMPARE(done.version, now);
        UPDRAFT_COMPARE(own.used(), now);
        REQUIRE(!own.due(broken)); // not over and over
        REQUIRE(own.due(carried("9.0.1", false)));
        UPDRAFT_TRY(Fs::readFile(rig.folder + "/ready", 100).value_or("").starts_with(now + " "), 20000);

        const auto db = db::Database::open("sqlite:" + rig.folder + "/fleet.sqlite", nullptr);

        REQUIRE((db && std::get<std::int64_t>(db->scalar("SELECT count(*) FROM auth_accounts").value()) == 1));
    }

    void unitsKeepPathsWhole()
    {
        const std::string unit =
            ServerUnit::systemd({ "/opt/my \"apps\"/100%/server", "/home/a$b/server.json", "/tmp/log" });

        REQUIRE_MESSAGE(
            unit.find("ExecStart=\"/opt/my \\\"apps\\\"/100%%/server\" \"--config\" \"/home/a$$b/server.json\"\n") !=
                std::string::npos,
            unit);
        UPDRAFT_COMPARE(ServerUnit::systemd({ "/a\nExecStart=/bad", "/b", "/c" }), std::string());

        const std::string plist = ServerUnit::launchd({ "/a & b/server", "/c/server.json", "/c/log" });

        REQUIRE((plist.find("/a &amp; b/server") != std::string::npos &&
                 plist.find("com.updraft.fleet-server") != std::string::npos));
    }
};

}
UPDRAFT_CASE(TstNewFleet, makesEverythingAtOnce)
UPDRAFT_CASE(TstNewFleet, makesACertificateOfItsOwn)
UPDRAFT_CASE(TstNewFleet, leavesNothingWhenItFails)
UPDRAFT_CASE(TstNewFleet, saysWhatIsWrongBefore)
UPDRAFT_CASE(TstNewFleet, aNewerConsoleBringsANewerServer)
UPDRAFT_CASE(TstNewFleet, unitsKeepPathsWhole)
