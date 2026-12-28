#include "Rig.h"

#include "support/Dir.h"
#include "support/DirIterator.h"
#include "support/File.h"
#include "support/FileInfo.h"
#include "support/Operators.h"
#include "support/Path.h"
#include "support/Perm.h"
#include "support/TempDir.h"
#include "support/TestUtil.h"
#include "updraft/base/Crypto.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandContext.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/fleet/SentCommand.h"
#include "updraft/fleet/SerialsJson.h"
#include "updraft/fleet/VerifiedCommand.h"

#ifndef _WIN32
#include <sys/stat.h>
#endif

using namespace updraft;

Rig::Rig(fleet::DesktopGrant::Scope scope)
{
    fleet::DesktopGrant grant;
    grant.session = fleet::DesktopGrant::newSession();
    grant.scope = scope;
    grant.minutes = 20;
    grant.viewerKey = base::Crypto::randomBytes(32);
    grant.relay = "wss://fleet.example.com:8445";
    const auto built = fleet::CommandBuilder::buildDesktop(grant, machine, now, 0, 15);

    REQUIRE_MESSAGE(built.command, built.error);
    command = *built.command;
    command.account = alex.id();
}

base::Json Rig::offer() const
{
    base::Json json;

    return json.set("id", command.id)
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
