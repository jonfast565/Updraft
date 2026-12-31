#include "GuardedPush.h"

#include "fleet/FleetVerb.h"
#include "fleet/OutputFollower.h"
#include "SnapshotFirst.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/sealed_script/PageReader.h"

#include <algorithm>
#include <iostream>
#include <string>

int GuardedPush::snapshot(const SnapshotFirst& s, const std::string& key, const std::string& account,
                          std::int64_t* last) const
{
    using namespace updraft::fleet;
    auto built = s.build(*last, OutputFollower::kGuardedMinutes);

    if (!built.command)
    {
        std::cerr << "error: " << built.error << "\n";
        return FleetVerb::kUsage;
    }

    built.command->account = account;

    const std::string envelope = CommandSigner::sign(*built.command, key);

    if (envelope.empty())
    {
        return FleetVerb::fail("could not approve the command with that key");
    }

    *last = built.command->serial;

    if (m_p.isSet("dry-run"))
    {
        std::cout << envelope << "\n";
        return FleetVerb::kOk;
    }

    std::string why;
    const auto sent = m_admin.call("POST", "/admin/commands", envelope, &why);

    if (!sent)
    {
        return FleetVerb::fail(why + "; the push was not sent");
    }

    const std::string id = (*sent)["id"].asString();

    std::cout << "queued " << id << ": snapshot " << s.name << " of " << updraft::base::Text::join(s.vms, ", ")
              << "; waiting for " << s.host << " (at most " << OutputFollower::kGuardedMinutes << " minutes)"
              << std::endl;

    const int rc = OutputFollower(m_admin).follow(id, {}, s.host, OutputFollower::kGuardedMinutes);

    if (rc == OutputFollower::kPending)
    {
        return FleetVerb::fail(
            "no result for the snapshot; the push was not sent. A snapshot already under way may still finish: updraftctl fleet output --command " +
            id + " --machine " + s.host);
    }

    if (rc != FleetVerb::kOk)
    {
        return FleetVerb::fail("no confirmed snapshot; the push was not sent");
    }

    const auto now = m_admin.call("GET", "/admin/commands", {}, &why);

    if (!now)
    {
        return FleetVerb::fail(why + "; the snapshot was taken, the push was not sent");
    }

    *last = std::max(*last, highestSerial(*now, account));

    return FleetVerb::kOk;
}

int GuardedPush::after(const SnapshotFirst& s, const std::string& id, updraft::sealed_script::PageReader& reader) const
{
    // a push to groups or everyone is not waited for
    bool failed = false;
    bool open = m_p.values("machine").empty();

    for (const std::string& machine : m_p.values("machine"))
    {
        const int one = OutputFollower(m_admin).follow(id, {}, machine, OutputFollower::kGuardedMinutes, &reader);

        if (one == OutputFollower::kPending)
        {
            std::cerr << "how it went on " << machine << " is not known: updraftctl fleet output --command " << id
                      << " --machine " << machine << "\n";
        }

        failed = failed || one == FleetVerb::kFail;
        open = open || one == OutputFollower::kPending;
    }

    const int rc = failed || (open && !m_p.values("machine").empty()) ? FleetVerb::kFail : FleetVerb::kOk;

    std::cout
        << (failed ? "the push did not succeed. Next step, to go back to the snapshot:\n  "
            : open
                ? "the result of the push is not known yet: look at it first. Only if it went badly, go back to the snapshot with:\n  "
                : "if it turns out badly, go back to the snapshot with:\n  ")
        << s.revertCommand(m_p) << "\n"
        << "that loses everything in the VM since the snapshot, and it asks first. While the push is still valid ("
        << id << "), a VM that went back may take it again.\n";
    return rc;
}

std::int64_t GuardedPush::highestSerial(const updraft::base::Json& commands, const std::string& account)
{
    using namespace updraft::fleet;

    return CommandBuilder::highestSerial(commands["commands"], account,
                                         CommandVerifier::highestAllowedSerial(updraft::base::Time::now()));
}
