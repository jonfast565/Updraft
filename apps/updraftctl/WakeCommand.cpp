#include "WakeCommand.h"

#include "FleetCommand.h"
#include "FleetProfile.h"

#include "updraft/base/CommandLine.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/fleet/WakePlan.h"

#include <algorithm>
#include <iostream>

using updraft::base::CommandLine;
using updraft::fleet::WakePlan;

namespace
{

constexpr int kOk = 0;
constexpr int kFail = 1;
constexpr int kUsage = 2;

} // namespace

int WakeCommand::fail(const std::string& why)
{
    std::cerr << "error: " << why << "\n";
    return kFail;
}

CommandLine WakeCommand::options()
{
    CommandLine line("updraftctl fleet wake",
                     "Wake machines that are asleep, through one on the same network that is awake");

    line.add({ "server", "url", "Fleet server base URL", "" })
        .add(
            {
                "token-file", "file",
                "File with the admin token, - = standard input (or UPDRAFT_FLEET_TOKEN; without one, your sign-in from fleet login)",
                ""
            })
        .add(
        {
            "key", "file", "Ed25519 secret key file (or UPDRAFT_APPROVAL_KEY, or the saved one: updraftctl key)", ""
        })
        .add({ "root", "file", "The fleet's root certificate (or UPDRAFT_ROOT)", "" })
        .add({ "trust", "file", "The trust file (or UPDRAFT_TRUST; default: the published one)", "" })
        .add({ "two-people", "", "Leave the command waiting until a second person has approved it", "" })
        .add({ "valid-for", "minutes", "Minutes the command stays valid (default 120)", "" })
        .add({ "dry-run", "", "Print the approved command instead of sending it", "" })
        .positionals(1, 100, "ID...");
    return line;
}

// The push of one Send, as the arguments of `fleet push`: signing, second signatures and sending are the same as for
// any other.
std::vector<std::string> WakeCommand::pushArgs(const CommandLine& p, const WakePlan::Send& s)
{
    std::vector<std::string> args{ "push", "--action", "wake", "--machine", s.sender };

    for (const std::string& mac : s.wake.macs)
    {
        args.insert(args.end(), { "--mac", mac });
    }

    for (const char* name : { "server", "token-file", "key", "root", "trust", "valid-for" })
    {
        if (p.isSet(name))
        {
            args.insert(args.end(), { "--" + std::string(name), p.value(name) });
        }
    }

    for (const char* name : { "two-people", "dry-run" })
    {
        if (p.isSet(name))
        {
            args.push_back("--" + std::string(name));
        }
    }

    return args;
}

int WakeCommand::run(const std::vector<std::string>& args)
{
    CommandLine line = options();
    std::string why;

    if (!line.parse(args, &why))
    {
        std::cerr << "error: " << why << "\n" << line.helpText();
        return kUsage;
    }

    if (line.helpRequested())
    {
        std::cout << line.helpText();
        return kOk;
    }

    FleetProfile::fill(&line);

    if (!line.isSet("server"))
    {
        std::cerr << "error: --server is needed\n";
        return kUsage;
    }

    const std::string server = line.value("server");
    const std::string token = FleetCommand::tokenFor(server, line.value("token-file"));
    const auto machines = FleetCommand::machineIds(server, token, line.positional(), &why);

    if (!machines)
    {
        return fail(why);
    }

    const std::string ids = updraft::base::Text::join(*machines, ",");
    const auto answer = FleetCommand::call(server, token, "GET",
                                           "/admin/wake?machines=" + updraft::base::Url::percentEncode(ids), {}, &why);

    if (!answer)
    {
        return fail(why == "not found" ? "this server is too old to wake machines" : why);
    }

    WakePlan plan;

    if (!WakePlan::read(*answer, &plan))
    {
        return fail("the server's answer is not valid");
    }

    for (const auto& m : plan.missing)
    {
        std::cerr << m.name << " " << m.why << "\n";
    }

    int worst = plan.missing.empty() ? kOk : kFail;

    for (const auto& s : plan.sends)
    {
        std::cerr << s.senderName << " wakes " << s.machines.size()
                  << (s.machines.size() == 1 ? " machine" : " machines") << " on " << s.network << "\n";
        worst = std::max(worst, FleetCommand::run(pushArgs(line, s)));
    }

    if (!plan.sends.empty() && !line.isSet("dry-run"))
    {
        std::cerr << "nothing answers a wake packet: a machine that woke shows Online at its next report\n";
    }

    return worst;
}
