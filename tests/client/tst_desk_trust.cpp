// What the tray app believes of an agent's offer: only the signed command, and the operating system's word on who the
// agent is.
#include "updraft/base/AppPaths.h"
#include "updraft/base/Crypto.h"
#include "updraft/client/DeskTrust.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/ipc/Client.h"
#include "updraft/ipc/ServerCheck.h"

#include "Files.h"
#include "Operators.h"
#include "Test.h"
#include "TestUtil.h"

#ifndef _WIN32
#include <sys/stat.h>
#endif

using namespace updraft;
using namespace updraft::client;
using base::Json;
using fleet::DesktopGrant;

namespace
{

struct Rig
{
    test::Operator alex
    {
        "Alex from IT",
        { "desktop" }
    };
    base::TimePoint now = base::Time::now();
    std::string machine = std::string(32, 'a');
    fleet::Command command;

    explicit Rig(DesktopGrant::Scope scope = DesktopGrant::Scope::Control)
    {
        DesktopGrant g;
        g.session = DesktopGrant::newSession();
        g.scope = scope;
        g.minutes = 20;
        g.viewerKey = base::Crypto::randomBytes(32);
        g.relay = "wss://fleet.example.com:8445";
        const auto built = fleet::CommandBuilder::buildDesktop(g, machine, now, 0, 15);
        REQUIRE_MESSAGE(built.command, built.error);
        command = *built.command;
        command.account = alex.id();
    }

    // The accounts as an agent passes them on
    static Json accounts(const std::vector<const test::Operator*>& who)
    {
        return *Json::parse(test::Operators::fleet(who).json());
    }

    Json offer() const
    {
        Json o;
        return o.set("id", command.id)
            .set("stage", "offered")
            .set("command", test::Operators::sign(command, alex))
            .set("trust", accounts({ &alex }))
            .set("machine", machine)
            .set("ask", false)
            .set("minutes", 480)
            .set("fps", 60)
            .set("macros", true)
            .set("config", "/etc/updraft/agent.json");
    }
};

} // namespace

class TstDeskTrust
{
public:
    void onlyTheSystemCanSayNotToAsk()
    {
        const Rig r;
        std::string why;
        const auto system = DeskOffer::read(r.offer(), true, r.now, &why);
        REQUIRE_MESSAGE(system, why);
        REQUIRE((system->trust == DeskTrust::System && !system->ask));
        UPDRAFT_COMPARE(system->minutes, 20); // never longer than the command says
        const auto mine = DeskOffer::read(r.offer(), false, r.now, &why);
        REQUIRE((mine && mine->trust == DeskTrust::OwnAccount && mine->ask)); // whatever it says
    }

    void onlyTheApprovedCommandCounts()
    {
        Rig r;
        std::string why;
        const auto refused = [&](const Json& o, bool system = true)
        {
            why.clear();
            return !DeskOffer::read(o, system, r.now, &why) && !why.empty();
        };

        REQUIRE(refused(Json(r.offer()).set("command", ""))); // the reviewer's proof: loose fields and no command
        const auto other = test::Operator::everything();
        REQUIRE(refused(Json(r.offer()).set("trust", Rig::accounts({ &other }))));
        REQUIRE(refused(Json(r.offer()).set("machine", std::string(32, 'b'))));
        REQUIRE(refused(Json(r.offer()).set("id", "cmd-other")));
        // words beside the command change nothing
        const Rig view(DesktopGrant::Scope::View);
        const auto o = DeskOffer::read(
            view.offer().set("scope", "control").set("relay", "wss://evil.example").set("operator", "Boss"), true,
            view.now, &why);
        REQUIRE_MESSAGE(o, why);
        REQUIRE(!o->control());
        UPDRAFT_COMPARE(o->command.desktop.relay, std::string("wss://fleet.example.com:8445"));
        r.now += std::chrono::minutes(16);
        REQUIRE(refused(r.offer())); // expired
    }

    // What the account may do holds here too, and its label is the name that is shown.
    void theNameComesFromTheAccount()
    {
        const Rig r;
        std::string why;
        const auto system = DeskOffer::read(r.offer(), true, r.now, &why);
        REQUIRE_MESSAGE(system, why);
        UPDRAFT_COMPARE(system->signer, std::string("Alex from IT"));
        const auto mine = DeskOffer::read(r.offer(), false, r.now, &why);
        REQUIRE_MESSAGE(mine, why);
        REQUIRE((system->sure() && !mine->sure())); // any program could have written that account
        const auto refused = [&](const Json& o)
        {
            why.clear();
            return !DeskOffer::read(o, true, r.now, &why) && !why.empty();
        };

        test::Operator scripts = r.alex;
        scripts.actions = { "run-script" };
        REQUIRE(refused(r.offer().set("trust", Rig::accounts({ &scripts })))); // the same key, but not for this

        for (const Json& broken : { Json(1), Json(Json::Object{}), Json() })
        {
            REQUIRE(refused(r.offer().set("trust", broken)));
        }
    }

    // Root alone is not the machine-wide agent: launchd serves the sockets of a user's own jobs as root.
    void rootUnderAnotherNameIsNotTheSystem()
    {
        ipc::Peer root;
        root.known = root.admin = true;
        const std::string system = base::AppPaths::ipcSocketName(base::AppPaths::Scope::System),
                          user = base::AppPaths::ipcSocketName(base::AppPaths::Scope::User);

        for (const std::string& name : { ipc::Client::deskName(user), user, std::string("/tmp/updraft-desk") })
        {
            REQUIRE_MESSAGE(!ipc::ServerCheck::isSystemAgent(name, root), name);
        }

        ipc::Peer other = root;
        other.admin = false;
        REQUIRE(!ipc::ServerCheck::isSystemAgent(ipc::Client::deskName(system), other));

#ifndef _WIN32
        struct stat st{};
        if (::lstat(ipc::Client::socketPath(ipc::Client::deskName(system)).c_str(), &st) !=
            0) // no machine-wide agent here
        {
            REQUIRE(!ipc::ServerCheck::isSystemAgent(ipc::Client::deskName(system),
                                                     root)); // the file must be root's as well
        }
#endif
    }
};

UPDRAFT_CASE(TstDeskTrust, onlyTheSystemCanSayNotToAsk)
UPDRAFT_CASE(TstDeskTrust, onlyTheApprovedCommandCounts)
UPDRAFT_CASE(TstDeskTrust, theNameComesFromTheAccount)
UPDRAFT_CASE(TstDeskTrust, rootUnderAnotherNameIsNotTheSystem)
