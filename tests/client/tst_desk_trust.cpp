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
#include "Test.h"
#include "TestUtil.h"

#ifndef _WIN32
#include <sys/stat.h>
#endif

using namespace updraft;
using namespace updraft::client;
using base::Json;
using fleet::DesktopGrant;

namespace {

struct Rig {
    base::Crypto::KeyPair keys = base::Crypto::generateKeyPair();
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
        const auto built = fleet::CommandBuilder::buildDesktop(g, "Jon", machine, now, 0, 15);
        REQUIRE_MESSAGE(built.command, built.error);
        command = *built.command;
    }
    std::string publicKey() const { return base::Crypto::toBase64(keys.publicKey); }
    Json offer() const
    {
        Json o;
        return o.set("id", command.id).set("stage", "offered").set("command", fleet::CommandSigner::sign(command, keys.secretKey)).set("public_key", publicKey())
            .set("machine", machine).set("ask", false).set("minutes", 480).set("fps", 60).set("macros", true).set("config", "/etc/updraft/agent.json");
    }
};

} // namespace

class TstDeskTrust {
public:
    void onlyTheSystemCanSayNotToAsk()
    {
        const Rig r;
        std::string why;
        const auto system = DeskOffer::read(r.offer(), true, r.now, &why);
        REQUIRE_MESSAGE(system, why);
        REQUIRE((system->trust == DeskTrust::System && !system->ask));
        UPDRAFT_COMPARE(system->minutes, 20);                                 // never longer than the command says
        const auto mine = DeskOffer::read(r.offer(), false, r.now, &why);
        REQUIRE((mine && mine->trust == DeskTrust::OwnAccount && mine->ask));   // whatever it says
    }

    void onlyTheSignedCommandCounts()
    {
        Rig r;
        std::string why;
        const auto refused = [&](const Json &o, bool system = true) { why.clear(); return !DeskOffer::read(o, system, r.now, &why) && !why.empty(); };
        REQUIRE(refused(Json(r.offer()).set("command", "")));                 // the reviewer's proof: loose fields and no command
        const auto other = base::Crypto::generateKeyPair();
        REQUIRE(refused(Json(r.offer()).set("public_key", base::Crypto::toBase64(other.publicKey))));
        REQUIRE(refused(Json(r.offer()).set("machine", std::string(32, 'b'))));
        REQUIRE(refused(Json(r.offer()).set("id", "cmd-other")));
        // words beside the command change nothing
        const Rig view(DesktopGrant::Scope::View);
        const auto o = DeskOffer::read(view.offer().set("scope", "control").set("relay", "wss://evil.example").set("operator", "Boss"), true, view.now, &why);
        REQUIRE_MESSAGE(o, why);
        REQUIRE(!o->control());
        UPDRAFT_COMPARE(o->command.desktop.relay, std::string("wss://fleet.example.com:8445"));
        r.now += std::chrono::minutes(16);
        REQUIRE(refused(r.offer()));                                          // expired
    }

    // With a list of operators' keys, its rules hold here too, and the owner's label is the name that is shown.
    void theOwnersNamesComeFromTheKeys()
    {
        const Rig r;
        std::string why;
        const auto list = [&](const std::string &actions) {
            return *Json::parse(R"({"command_keys":[{"key":")" + r.publicKey() + R"(","label":"Alex from IT","actions":[)" + actions + "]}]}");
        };
        const Json sent = r.offer().set("operators", list(R"("desktop")"));
        const auto system = DeskOffer::read(sent, true, r.now, &why);
        REQUIRE_MESSAGE(system, why);
        UPDRAFT_COMPARE(system->signer, std::string("Alex from IT"));
        const auto mine = DeskOffer::read(sent, false, r.now, &why);
        REQUIRE_MESSAGE(mine, why);
        UPDRAFT_COMPARE(mine->signer, std::string());   // any program could have written that list
        const auto refused = [&](const Json &o) { why.clear(); return !DeskOffer::read(o, true, r.now, &why) && !why.empty(); };
        REQUIRE(refused(r.offer().set("operators", list(R"("run-script")"))));      // listed, but not for this
        REQUIRE(refused(r.offer().set("operators", Json().set("command_keys", 1))));   // a broken list is not the one key
        REQUIRE(refused(r.offer().set("operators", Json(Json::Object{}))));
        UPDRAFT_COMPARE(DeskOffer::read(r.offer(), true, r.now, &why)->signer, std::string());   // one key: nobody's name is claimed
    }

    // Root alone is not the machine-wide agent: launchd serves the sockets of a user's own jobs as root.
    void rootUnderAnotherNameIsNotTheSystem()
    {
        ipc::Peer root;
        root.known = root.admin = true;
        const std::string system = base::AppPaths::ipcSocketName(base::AppPaths::Scope::System), user = base::AppPaths::ipcSocketName(base::AppPaths::Scope::User);
        for (const std::string &name : {ipc::Client::deskName(user), user, std::string("/tmp/updraft-desk")}) REQUIRE_MESSAGE(!ipc::ServerCheck::isSystemAgent(name, root), name);
        ipc::Peer other = root;
        other.admin = false;
        REQUIRE(!ipc::ServerCheck::isSystemAgent(ipc::Client::deskName(system), other));
#ifndef _WIN32
        struct stat st{};
        if (::lstat(ipc::Client::socketPath(ipc::Client::deskName(system)).c_str(), &st) != 0)   // no machine-wide agent here
            REQUIRE(!ipc::ServerCheck::isSystemAgent(ipc::Client::deskName(system), root));     // the file must be root's as well
#endif
    }
};

UPDRAFT_CASE(TstDeskTrust, onlyTheSystemCanSayNotToAsk)
UPDRAFT_CASE(TstDeskTrust, onlyTheSignedCommandCounts)
UPDRAFT_CASE(TstDeskTrust, theOwnersNamesComeFromTheKeys)
UPDRAFT_CASE(TstDeskTrust, rootUnderAnotherNameIsNotTheSystem)
