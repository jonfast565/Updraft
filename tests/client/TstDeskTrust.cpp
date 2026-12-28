// What the tray app believes of an agent's offer: only the signed command, and the operating system's word on who the
// agent is.
#include "Rig.h"
#include "support/Dir.h"
#include "support/DirIterator.h"
#include "support/File.h"
#include "support/FileInfo.h"
#include "support/Operator.h"
#include "support/Path.h"
#include "support/Perm.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "updraft/base/AppPaths.h"
#include "updraft/client/DeskOffer.h"
#include "updraft/client/DeskTrust.h"
#include "updraft/fleet/CommandContext.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/fleet/SentCommand.h"
#include "updraft/fleet/SerialsJson.h"
#include "updraft/fleet/VerifiedCommand.h"
#include "updraft/ipc/Client.h"
#include "updraft/ipc/ServerCheck.h"

#ifndef _WIN32
#include <sys/stat.h>
#endif

using namespace updraft;
using namespace updraft::client;
using base::Json;
using fleet::DesktopGrant;

class TstDeskTrust
{
public:
    void onlyTheSystemCanSayNotToAsk()
    {
        const Rig rig;
        std::string why;
        const auto system = DeskOffer::read(rig.offer(), true, rig.now, &why);

        REQUIRE_MESSAGE(system, why);
        REQUIRE((system->trust == DeskTrust::System && !system->ask));
        UPDRAFT_COMPARE(system->minutes, 20); // never longer than the command says

        const auto mine = DeskOffer::read(rig.offer(), false, rig.now, &why);

        REQUIRE((mine && mine->trust == DeskTrust::OwnAccount && mine->ask)); // whatever it says
    }

    void onlyTheApprovedCommandCounts()
    {
        Rig rig;
        std::string why;

        const auto refused = [&](const Json& o, bool system = true)
        {
            why.clear();
            return !DeskOffer::read(o, system, rig.now, &why) && !why.empty();
        };

        REQUIRE(refused(Json(rig.offer()).set("command", ""))); // the reviewer's proof: loose fields and no command

        const auto other = test::Operator::everything();

        REQUIRE(refused(Json(rig.offer()).set("trust", Rig::accounts({ &other }))));
        REQUIRE(refused(Json(rig.offer()).set("machine", std::string(32, 'b'))));
        REQUIRE(refused(Json(rig.offer()).set("id", "cmd-other")));

        // words beside the command change nothing
        const Rig view(DesktopGrant::Scope::View);
        const auto content = DeskOffer::read(
            view.offer().set("scope", "control").set("relay", "wss://evil.example").set("operator", "Boss"), true,
            view.now, &why);

        REQUIRE_MESSAGE(content, why);
        REQUIRE(!content->control());
        UPDRAFT_COMPARE(content->command.desktop.relay, std::string("wss://fleet.example.com:8445"));
        rig.now += std::chrono::minutes(16);
        REQUIRE(refused(rig.offer())); // expired
    }

    // What the account may do holds here too, and its label is the name that is shown.
    void theNameComesFromTheAccount()
    {
        const Rig rig;
        std::string why;
        const auto system = DeskOffer::read(rig.offer(), true, rig.now, &why);

        REQUIRE_MESSAGE(system, why);
        UPDRAFT_COMPARE(system->signer, std::string("Alex from IT"));

        const auto mine = DeskOffer::read(rig.offer(), false, rig.now, &why);

        REQUIRE_MESSAGE(mine, why);
        REQUIRE((system->sure() && !mine->sure())); // any program could have written that account

        const auto refused = [&](const Json& o)
        {
            why.clear();
            return !DeskOffer::read(o, true, rig.now, &why) && !why.empty();
        };

        test::Operator scripts = rig.alex;
        scripts.actions = { "run-script" };

        REQUIRE(refused(rig.offer().set("trust", Rig::accounts({ &scripts })))); // the same key, but not for this

        for (const Json& broken : { Json(1), Json(Json::Object{}), Json() })
        {
            REQUIRE(refused(rig.offer().set("trust", broken)));
        }
    }

    // Root alone is not the machine-wide agent: launchd serves the sockets of a user's own jobs as root.
    void rootUnderAnotherNameIsNotTheSystem()
    {
        ipc::Peer root;
        root.known = root.admin = true;
        const std::string system = base::AppPaths::ipcSocketName(base::AppPaths::Scope::System);

        const std::string user = base::AppPaths::ipcSocketName(base::AppPaths::Scope::User);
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
