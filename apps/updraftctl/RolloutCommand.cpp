#include "RolloutCommand.h"

#include "FleetProfile.h"
#include "NamedMachines.h"
#include "PackagesOption.h"
#include "Question.h"
#include "RolloutVerbs.h"
#include "ScriptOption.h"
#include "SealedCommand.h"
#include "TrustOption.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Text.h"
#include "updraft/publish/PlanStore.h"

#include <iostream>
#include <map>

using namespace updraft;
using base::CommandLine;

namespace
{

const char* const kUsageText =
    "usage: updraftctl fleet rollout create --server URL [--token-file FILE] --product P --version V --policy-file FILE [--channel C] [--name N] [--ring RING ...]\n"
    "       updraftctl fleet rollout create --server URL [--token-file FILE] --script FILE [--interpreter NAME] [--arg A ...] [--timeout-min N] [--check NAME:KIND:VALUE ...]\n"
    "       updraftctl fleet rollout create --server URL [--token-file FILE] (--install NAME[=VERSION] ... | --remove NAME ... | --update NAME ...\n"
    "                                 | --upgrade | --system-update | --force-update KB ... | (--hold-update KB ... | --hold-updates) --until DAY\n"
    "                                 | --release-update KB ... | --release-updates | --refresh)\n"
    "       updraftctl fleet rollout edit ID ...             (the same options; only before the first ring is approved)\n"
    "       updraftctl fleet rollout list\n"
    "       updraftctl fleet rollout show ID [--token-file FILE] [--json]                (exit 3 when halted)\n"
    "       updraftctl fleet rollout advance ID [--token-file FILE] --key FILE [--override REASON] [--dry-run]\n"
    "       updraftctl fleet rollout recall ID --key FILE                        (approves the version's recall into the policy file)\n"
    "       updraftctl fleet rollout delete ID\n"
    "A RING is 5%, everyone or group:lab+qa, then ,soak=4h ,max-failures=10% ,min-results=3 (these are the defaults).\n"
    "advance approves one ring, the next one; no ring advances on its own.\n";

}

CommandLine RolloutCommand::options()
{
    CommandLine line("updraftctl fleet rollout", "Staged rollouts: rings that advance only when you approve them");

    line.add({ "server", "url", "create: the fleet server this rollout is judged by", "" })
        .add(
            {
                "token-file", "file",
                "File with the admin token, - = standard input (or UPDRAFT_FLEET_TOKEN; without one, your sign-in from fleet login)",
                ""
            })
        .add({ "dir", "folder", "Where the plans are (default: the console's folder)", "" })
        .add({ "name", "text", "What to call the rollout", "" })
        .add({ "product", "name", "Product to roll out through the approved policy", "" })
        .add({ "version", "x.y.z", "Its new version", "" })
        .add({ "channel", "name", "Its channel (default stable)", "" })
        .add({ "policy-file", "file", "Your local channels.json; each ring edits and approves it", "" })
        .add({ "script", "file", "A script to run, ring by ring", "" })
        .add({ "interpreter", "name", ScriptOption::interpreterHelp(""), "" })
        .add({ "arg", "value", "An argument for the script (repeatable)", "", {}, true })
        .add({ "timeout-min", "minutes", "Stop the script after this long (default 30)", "" })
        .add(
        {
            "check",
            "name:kind:value",
            "exit-code, output-contains, file-exists or program (repeatable)",
            "",
            {},
            true
        })
        .add({ "valid-for", "minutes", "How long each ring's command stays valid (default 1440)", "" })
        .add({ "ring", "ring", "A ring, in order (repeatable; default 5%, 25%, everyone)", "", {}, true })
        .add(
        {
            "key", "file",
            "advance, recall: Ed25519 secret key file (or UPDRAFT_APPROVAL_KEY, or the saved one: updraftctl key)", ""
        })
        .add({ "override", "reason", "advance: go on although the plan says no; the reason is recorded", "" })
        .add({ "dry-run", "", "advance: say what would be approved, and stop", "" })
        .add({ "json", "", "show: print JSON", "" })
        .positionals(1, 2, "create|edit|list|show|advance|recall|delete [ID]");
    TrustOption::add(&line);
    PackagesOption::add(&line);
    return line;
}

int RolloutCommand::run(const std::vector<std::string>& args)
{
    CommandLine line = options();

    std::string why;
    if (!line.parse(args, &why))
    {
        std::cerr << "error: " << why << "\n" << kUsageText;
        return RolloutVerbs::kUsage;
    }

    if (line.helpRequested())
    {
        std::cout << kUsageText << "\n" << line.helpText();
        return RolloutVerbs::kOk;
    }

    using Handler = int (RolloutVerbs::*)();

    static const std::map<std::string, Handler> kVerbs
    {
        {
            "create",
            &RolloutVerbs::create
        },
        {
            "edit",
            &RolloutVerbs::edit
        },
        {
            "list",
            &RolloutVerbs::list
        },
        {
            "show",
            &RolloutVerbs::show
        },
        {
            "advance",
            &RolloutVerbs::advance
        },
        {
            "recall",
            &RolloutVerbs::recall
        },
        {
            "delete",
            &RolloutVerbs::remove
        }
    };

    const auto verb = kVerbs.find(line.positional()[0]);

    if (verb == kVerbs.end())
    {
        std::cerr << kUsageText;
        return RolloutVerbs::kUsage;
    }

    if (verb->first == "create")
    {
        FleetProfile::fill(&line); // the others ask the plan's own server
    }

    RolloutVerbs verbs(line);

    return (verbs.*verb->second)();
}
