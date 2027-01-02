#include "FleetCommand.h"

#include "AccessKeysCommand.h"
#include "AlertsCommand.h"
#include "AssignCommand.h"
#include "AutomationCommand.h"
#include "CareCommand.h"
#include "cert/TrustCommand.h"
#include "ChangesCommand.h"
#include "DoctorCommand.h"
#include "DraftsCommand.h"
#include "EnrollCommand.h"
#include "FindCommand.h"
#include "fleet/ApprovalVerb.h"
#include "fleet/AuditVerb.h"
#include "fleet/ComplianceVerb.h"
#include "fleet/FileQueueVerb.h"
#include "fleet/FilesVerb.h"
#include "fleet/FleetApi.h"
#include "fleet/InstallsVerb.h"
#include "fleet/MachinesVerb.h"
#include "fleet/MacroCommand.h"
#include "fleet/NetbootCommand.h"
#include "fleet/OutputVerb.h"
#include "fleet/PushVerb.h"
#include "fleet/RunsVerb.h"
#include "fleet/StatusVerb.h"
#include "fleet/VmCommand.h"
#include "FleetProfile.h"
#include "HelpCommand.h"
#include "LoginCommand.h"
#include "MachinesCommand.h"
#include "MessageOption.h"
#include "NamedMachines.h"
#include "PackagesOption.h"
#include "ReleasesCommand.h"
#include "ResultsCommand.h"
#include "RolloutCommand.h"
#include "RulesCommand.h"
#include "SchedulesCommand.h"
#include "ScriptOption.h"
#include "SortingCommand.h"
#include "TimesOption.h"
#include "TrustOption.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Text.h"
#include "WakeCommand.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <map>

using updraft::base::CommandLine;

namespace
{

const char* const kUsageText =
    "usage: updraftctl fleet login --server URL (--user NAME | --sso) | logout --server URL | whoami --server URL   (what follows uses that sign-in)\n"
    "       updraftctl fleet find [--server URL] [--json]                   (the fleet servers on this network, or where that one is now)\n"
    "       updraftctl fleet init (--policy-repo O/R | --source URL) --product NAME[=O/R] ... [--server URL] [-o agent.json]   (a config for a new machine)\n"
    "       updraftctl fleet doctor MACHINE --server URL                    (why a machine does not answer)\n"
    "       updraftctl fleet status --server URL [--product P] [--channel C] [--stale-days N] [--max-failure-rate R] [--json]\n"
    "       updraftctl fleet machines|compliance --server URL [--json | --csv] [--fail-on-noncompliant]\n"
    "       updraftctl fleet machines ... (--where CONDITION | --tag TAG ...)   (those it holds for, e.g. 'disk.free < 10 GB')\n"
    "       updraftctl fleet tag ... (--machine ID ... | --where CONDITION | --tag TAG ...) [--add TAG ...] [--remove TAG ...]\n"
    "       updraftctl fleet note ... --machine ID --text TEXT\n"
    "       updraftctl fleet category|smart-group ...                       (what machines are sorted by; see category --help)\n"
    "       updraftctl fleet help [--take N | --close N]                    (who asked for help at a machine; see help --help)\n"
    "       updraftctl fleet access-keys [--make NAME | --end ID]           (for AI clients at /mcp; see access-keys --help)\n"
    "       updraftctl fleet automation [stop|resume]                       (commands the server approves without a person)\n"
    "       updraftctl fleet assign|requests ...                            (software for machines, and who asked for some; see assign --help)\n"
    "       updraftctl fleet rules check FILE [--json] | reference | put FILE --server URL | from-osv PATH ...   (compliance rules)\n"
    "       updraftctl fleet push --server URL --key FILE --action install|rollback|uninstall|check-now|pause|resume [--product P --version V]\n"
    "                             (--all | --group G ... | --machine ID ... | --tag TAG ... | --where CONDITION) [--valid-for MIN] [--override-window] [--accept-license NAME] [--dry-run]\n"
    "       updraftctl fleet push ... --action run-script --script FILE [--interpreter NAME] [--arg A ...] [--timeout-min N] [--check NAME:KIND:VALUE ...]\n"
    "                             (only the machines and whoever approves can read it; --leave-out: without machines nobody vouched for)\n"
    "       updraftctl fleet push ... --action run-script ... (--at TIME [--on DAYS] | --every MIN | --when \"every other Friday at 09:00\" [--from DATE]) --until DATE   (by itself)\n"
    "       updraftctl fleet releases [--check] [--json]                    (the server's library, and what it fetches from GitHub)\n"
    "       updraftctl fleet github-token [--token-file FILE | --forget]    (what the server reads private repositories with)\n"
    "       updraftctl fleet schedules [--ended] [--json]                   (every script that runs by itself)\n"
    "       updraftctl fleet push ... --wait [--timeout T] [--format text|csv|json] [--group-output]   (then the combined results of every machine)\n"
    "       updraftctl fleet results --server URL COMMAND... [--wait] ...   (the same for an earlier push; see results --help)\n"
    "       updraftctl fleet scripts languages                              (the script languages, how each is recognised and run)\n"
    "       updraftctl fleet push ... --action fetch --url URL [--name FILE] (--sha256 HEX --size BYTES | --from-file LOCAL_COPY)\n"
    "       updraftctl fleet push ... --action netboot --profiles FILE      (the boot server's profiles; {\"profiles\": []} clears them)\n"
    "       updraftctl fleet push ... --action packages (--install NAME[=VERSION] ... | --remove NAME ... | --update NAME ...\n"
    "                                 | --upgrade | --system-update | --force-update KB ... | (--hold-update KB ... | --hold-updates) --until DAY\n"
    "                                 | --release-update KB ... | --release-updates | --refresh)\n"
    "       updraftctl fleet push ... --action vm --vms FILE                 (create, start, stop, suspend, resume or delete VMs on a VM host)\n"
    "       updraftctl fleet push ... --action vm --op start|shutdown|stop|reset|suspend|resume|keep|release|delete --vm NAME ...\n"
    "       updraftctl fleet push ... --action vm --op pause-pool|resume-pool --vm POOL ...   (a build pool of a VM host)\n"
    "       updraftctl fleet push ... --action vm --op copy --vm NAME --as NEW ... --hypervisor NAME --network NAME [--no-start]\n"
    "       updraftctl fleet push ... --action vm --op adopt --vm NAME --as NEW --hypervisor proxmox\n"
    "       updraftctl fleet push ... --action vm --op snapshot|revert|delete-snapshot --vm NAME ... --snapshot NAME [--confirm NAME]\n"
    "                             (revert loses everything in the VM since the snapshot, and asks first)\n"
    "       updraftctl fleet push ... --snapshot-first NAME --snapshot-vm VM ... [--vm-host ID]   (a snapshot before any push that changes something)\n"
    "       updraftctl fleet push ... --action job --op stop|pause|resume --job COMMAND_ID   (the work an earlier command started)\n"
    "       updraftctl fleet push ... --two-people                             (leave it waiting for a second person's approval)\n"
    "       updraftctl fleet push --automatic --reason TEXT --machine ID ... --action ... [--wait] [--valid-for MIN]   (without a person, for a build: with an\n"
    "                                access key in UPDRAFT_FLEET_SESSION; file-job --send and --get alone, and --get needs --out FOLDER)\n"
    "       updraftctl fleet trust [ROOT.pem] [--server URL]                  (the root certificate this computer goes by, and who may do what)\n"
    "       updraftctl fleet pending --server URL [--json]\n"
    "       updraftctl fleet approve ID --server URL --key FILE [--yes]   (shows all of it, then approves the same bytes)\n"
    "       updraftctl fleet deny ID --server URL [--yes]\n"
    "       updraftctl fleet drafts [show|approve|deny ID]                     (commands an AI client proposed; see updraftctl fleet drafts --help)\n"
    "       updraftctl fleet push ... --action macro --macro FILE                     (play mouse and keyboard steps; the person there is asked)\n"
    "       updraftctl fleet macro check FILE                               (is this macro valid? nothing is sent)\n"
    "       updraftctl fleet netboot example --kind debian|ubuntu|rhel|windows|proxmox --dir DIR [--arch amd64|arm64] [--hypervisor vmware|qemu]\n"
    "       updraftctl fleet netboot windows-files ISO-OR-FOLDER --dir DIR [--name PREFIX]   (WinPE's files for a windows profile)\n"
    "       updraftctl fleet vm example --hypervisor fusion|utm|libvirt|hyperv|tart|virtualbox|proxmox|qemu --dir DIR [--guest debian|windows]\n"
    "       updraftctl fleet rollout create|edit|list|show|advance|recall|delete ...   (staged rings; see updraftctl fleet rollout --help)\n"
    "       updraftctl fleet output --server URL (--command ID | --log ID) --machine ID [--follow] [--key FILE]\n"
    "       updraftctl fleet push ... --action run-script --script FILE --name NAME --at 03:00 [--on mon,fri] --until 2027-01-31   (or --every MINUTES)\n"
    "       updraftctl fleet runs --server URL --command ID [--machine ID] [--json]   (how such a script went)\n"
    "       updraftctl fleet push ... --action message --title TEXT --text TEXT [--urgent]   (for the people at the machines)\n"
    "       updraftctl fleet push ... --action local-account --op lock|unlock|admin|no-admin --account NAME [--for MINUTES|good]   (admin: make it an administrator, for that long; over 7 days needs the right unlimited-time)\n"
    "       updraftctl fleet push ... --action collect --entry NAME ...      (files the machine's owner listed under that name)\n"
    "       updraftctl fleet push ... --action collect --vm NAME ...         (a picture of what that VM's screen shows)\n"
    "       updraftctl fleet files --server URL --command ID --machine ID --key FILE --out FILE.tar   (what collect sent back)\n"
    "       updraftctl fleet push ... --action file-job (--send FILE ... --to FOLDER | --get PATH ... | --copy PATH ... --to FOLDER | --move PATH ... --to FOLDER\n"
    "                                 | --make-folder PATH | --rename PATH --to NAME | --delete PATH ...) [--replace]   (a path may begin with a place: {logs}/app)\n"
    "       updraftctl fleet files --server URL --command ID [--machine ID ...] [--key FILE] --out FOLDER   (what file-job --get brought, a folder for each machine)\n"
    "       updraftctl fleet file-queue --server URL --machine ID [--json]   (the operations with files of a machine)\n"
    "       updraftctl fleet push ... --action job --op stop|pause|resume --operation NUMBER   (one of these)\n"
    "       updraftctl fleet installs --server URL --machine ID [--json]\n"
    "       updraftctl fleet audit --server URL [--after N] [--limit M] [--json]     (the server's own record of admin actions)\n";

}

CommandLine FleetCommand::options()
{
    CommandLine line("updraftctl fleet", "The fleet server's admin API");

    line.add({ "server", "url", "Fleet server base URL (updraftfleetd)", "" })
        .add({ "product", "name", "Only this product (push: the product to install or roll back)", "" })
        .add({ "channel", "name", "Only machines on this channel", "" })
        .add({ "stale-days", "n", "List machines not seen for this many days (default 7)", "" })
        .add(
        {
            "max-failure-rate", "rate", "Warn when the newest version fails more often than this (default 0.05)", ""
        })
        .add({ "json", "", "Print the server's JSON", "" })
        .add({ "csv", "", "machines, compliance: print CSV", "" })
        .add({ "fail-on-noncompliant", "", "compliance: exit 1 when any machine fails a rule", "" })
        .add(
            {
                "action", "name",
                "push: install, rollback, uninstall, check-now, pause, resume, run-script, fetch, netboot, packages, vm, job, macro, restart, collect, file-job, wake, message or local-account",
                ""
            })
        .add({ "version", "x.y.z", "push install: version to install", "" })
        .add({ "all", "", "push: every machine", "" })
        .add({ "group", "group", "push: machines in this host group (repeatable)", "", {}, true })
        .add({ "machine", "id", "push: this machine id (repeatable)", "", {}, true })
        .add(
        {
            "tag",
            "tag",
            "machines, push: the machines that have this tag now (repeatable: any of them)",
            "",
            {},
            true
        })
        .add(
        {
            "where", "condition",
            "machines, push: the machines this condition holds for, in the rule language: disk.free < 10 GB", ""
        })
        .add(
            {
                "key", "file",
                "push: Ed25519 secret key file (or UPDRAFT_APPROVAL_KEY, or the saved one: updraftctl key); output: a key that approved the script",
                ""
            })
        .add(
            {
                "automatic", "",
                "push: no person approves it, the fleet server's automation does, for an access key that may run commands",
                ""
            })
        .add({ "reason", "text", "push --automatic: what it is for, for the server's record", "" })
        .add({ "valid-for", "minutes", "push: minutes the command stays valid (default 1440; 15 for a macro)", "" })
        .add({ "override-window", "", "push install: ignore the maintenance window", "" })
        .add(
        {
            "accept-license", "name", "push install: the licence of a vendor installer you accept for these machines",
            ""
        })
        .add({ "dry-run", "", "push: print the approved command instead of sending it", "" })
        .add({ "script", "file", "push run-script: the script to run (at most 48 KiB)", "" })
        .add({ "interpreter", "name", ScriptOption::interpreterHelp("push run-script: "), "" })
        .add({ "arg", "value", "push run-script: an argument for the script (repeatable)", "", {}, true })
        .add(
        {
            "timeout-min", "minutes", "push run-script: stop the script after this long (default 30, at most 240)", ""
        })
        .add(
        {
            "check",
            "name:kind:value",
            "push run-script: exit-code, output-contains, file-exists or program (repeatable)",
            "",
            {},
            true
        })
        .add(
        {
            "leave-out", "",
            "push run-script: send it without the machines that can't be sent one (nobody vouched for their keys)", ""
        })
        .add({ "url", "url", "push fetch: where the file is (https, or http to the machine itself)", "" })
        .add({ "entry", "name", "push collect: a name in the machine's collect.entries (repeatable)", "", {}, true })
        .add({ "out", "file", "files: where to save the archive (.tar), or the folder for what file-job brought", "" })
        .add(
            {
                "name", "name",
                "push fetch: the file name in the machine's downloads folder (default: from the URL); push run-script with --at or --every: what to call it",
                ""
            })
        .add({ "send", "path", "push file-job: a file or folder of this computer (repeatable)", "", {}, true })
        .add({ "get", "path", "push file-job: a file or folder of the machines (repeatable)", "", {}, true })
        .add({ "copy", "path", "push file-job: what to copy there (repeatable)", "", {}, true })
        .add({ "move", "path", "push file-job: what to move there (repeatable)", "", {}, true })
        .add({ "make-folder", "path", "push file-job: a new folder", "", {}, true })
        .add({ "rename", "path", "push file-job: what gets another name", "", {}, true })
        .add({ "delete", "path", "push file-job: what to delete for good (repeatable)", "", {}, true })
        .add({ "to", "folder", "push file-job: the folder on the machines; for --rename the new name", "" })
        .add({ "replace", "", "push file-job: replace files that are there", "" })
        .add({ "sha256", "hex", "push fetch: the file's SHA-256", "" })
        .add({ "size", "bytes", "push fetch: the file's size", "" })
        .add({ "from-file", "path", "push fetch: a local copy of the file, for its SHA-256 and size", "" })
        .add(
        {
            "profiles", "file",
            "push netboot: the boot profiles (JSON; \"config\": \"@file\" reads an answer file next to it)", ""
        })
        .add({ "vms", "file", "push vm: the virtual machines (JSON, as fleet vm example writes)", "" })
        .add(
        {
            "vm",
            "name",
            "push vm: a VM the agent made, for --op; push collect: the VM whose screen to picture (repeatable)",
            "",
            {},
            true
        })
        .add(
            {
                "op", "name",
                "push job: stop, pause or resume; push vm: copy, start, stop, suspend, resume, delete, snapshot, revert or delete-snapshot; push local-account: lock, unlock, admin or no-admin",
                ""
            })
        .add({ "account", "name", "push local-account: the account on the machines", "" })
        .add({ "for", "minutes", "push local-account --op admin: for how long, in minutes, or good", "" })
        .add({ "as", "name", "push vm --op copy or adopt: the new name (repeatable for copies)", "", {}, true })
        .add({ "hypervisor", "name", "push vm --op copy or adopt: the one the VM is on", "" })
        .add({ "network", "name", "push vm --op copy: a network the host's owner named (vms.networks)", "" })
        .add({ "no-start", "", "push vm --op copy: leave the copies off", "" })
        .add(
        {
            "snapshot", "name", "push vm: the snapshot's exact name, for --op snapshot, revert or delete-snapshot", ""
        })
        .add(
        {
            "confirm",
            "name",
            "push vm: yes to losing what a revert to, or deleting, this snapshot loses (repeatable)",
            "",
            {},
            true
        })
        .add({ "snapshot-first", "name", "push: take this snapshot first, and push only once it is taken", "" })
        .add({ "snapshot-vm", "name", "push: the VM to snapshot first (repeatable)", "", {}, true })
        .add(
        {
            "vm-host", "id", "push: the machine that runs the VM to snapshot first (default: the one --machine)", ""
        })
        .add({ "job", "id", "push job: the id of the command whose work it stops, pauses or resumes", "" })
        .add({ "operation", "number", "push job: an operation with files, as fleet file-queue shows them", "" })
        .add(
            {
                "mac",
                "address",
                "push wake: a hardware address the machine sends wake packets to (repeatable); fleet wake finds it for you",
                "",
                {},
                true
            })
        .add({ "macro", "file", "push macro: the macro to play (JSON)", "" })
        .add({ "command", "id", "output, runs: the command id push printed", "" })
        .add({ "follow", "", "output: keep printing until the script or install ends", "" })
        .add({ "log", "id", "output: an install log id from fleet installs", "" })
        .add(
        {
            "after", "n",
            "audit: entries after this number, all of them unless --limit is given (default: the newest 100)", ""
        })
        .add({ "limit", "n", "audit: at most this many entries (1 to 500)", "" })
        .add({ "two-people", "", "push: leave the command waiting until a second person has approved it", "" })
        .add({ "yes", "", "approve, deny: do not ask", "" })
        .positionals(1, 2, "status|machines|compliance|push|pending|approve|deny|output|runs|installs|audit");
    TimesOption::add(&line);
    MessageOption::add(&line);
    TrustOption::add(&line);
    PackagesOption::add(&line, "push packages: ");
    ResultsCommand::addOptions(&line, "push: ");
    return line;
}

const std::map<std::string, FleetCommand::Command>& FleetCommand::commands()
{
    static const std::map<std::string, Command> kCommands
    {
        {
            "init",
            &EnrollCommand::run
        },
        {
            "doctor",
            &DoctorCommand::run
        },
        {
            "find",
            [](const std::vector<std::string>& args)
            {
                return FindCommand::run(args);
            }
        },
        {
            "help",
            &HelpCommand::run
        },
        {
            "access-keys",
            &AccessKeysCommand::run
        },
        {
            "automation",
            &AutomationCommand::run
        },
        {
            "drafts",
            &DraftsCommand::run
        },
        {
            "alerts",
            &AlertsCommand::run
        },
        {
            "changes",
            &ChangesCommand::run
        },
        {
            "releases",
            &ReleasesCommand::releases
        },
        {
            "github-token",
            &ReleasesCommand::githubToken
        },
        {
            "schedules",
            &SchedulesCommand::run
        },
        {
            "wake",
            &WakeCommand::run
        },
        {
            "rules",
            &RulesCommand::run
        },
        {
            "netboot",
            &NetbootCommand::run
        },
        {
            "vm",
            &VmCommand::run
        },
        {
            "rollout",
            &RolloutCommand::run
        },
        {
            "macro",
            &MacroCommand::run
        },
        {
            "results",
            &ResultsCommand::run
        }
    };

    return kCommands;
}

std::optional<int> FleetCommand::runOther(const std::vector<std::string>& args)
{
    if (args.empty())
    {
        return std::nullopt;
    }

    if (LoginCommand::owns(args[0]))
    {
        return LoginCommand::run(args);
    }

    if (CareCommand::owns(args[0]))
    {
        return CareCommand::run(args);
    }

    if (SortingCommand::owns(args[0]))
    {
        return SortingCommand::run(args);
    }

    if (AssignCommand::owns(args[0]))
    {
        return AssignCommand::run(args);
    }

    if (MachinesCommand::owns(args[0]))
    {
        return MachinesCommand::run(args);
    }

    if (args[0] == "trust")
    {
        return TrustCommand::run({ args.begin() + 1, args.end() }, { std::cout, std::cerr });
    }

    const auto command = commands().find(args[0]);

    if (command == commands().end())
    {
        return std::nullopt;
    }

    return command->second({ args.begin() + 1, args.end() });
}

int FleetCommand::run(const std::vector<std::string>& args)
{
    if (const auto code = runOther(args))
    {
        return *code;
    }

    if (args == std::vector<std::string>{ "scripts", "languages" })
    {
        return ScriptOption::languages();
    }

    CommandLine line = options();

    std::string why;
    if (!line.parse(args, &why))
    {
        std::cerr << "error: " << why << "\n" << kUsageText;
        return FleetVerb::kUsage;
    }

    if (line.helpRequested())
    {
        std::cout << kUsageText << "\n" << line.helpText();
        return FleetVerb::kOk;
    }

    return runVerb(line);
}

std::string FleetCommand::completeMachines(CommandLine* line)
{
    std::string why;
    const bool push = line->positional()[0] == "push";
    for (const char* option : { "machine", "vm-host" })
    {
        const auto typed = line->values(option);

        if (!FleetApi::completeIds(line, { option }, &why))
        {
            return why;
        }

        if (push && !NamedMachines::meant(*line, typed, line->values(option)))
        {
            return "not approved";
        }
    }

    return {};
}

const std::map<std::string, FleetCommand::MakeVerb>& FleetCommand::verbs()
{
    static const std::map<std::string, MakeVerb> kVerbs
    {
        {
            "status",
            &FleetCommand::make<StatusVerb>
        },
        {
            "machines",
            &FleetCommand::make<MachinesVerb>
        },
        {
            "compliance",
            &FleetCommand::make<ComplianceVerb>
        },
        {
            "push",
            &FleetCommand::make<PushVerb>
        },
        {
            "output",
            &FleetCommand::make<OutputVerb>
        },
        {
            "runs",
            &FleetCommand::make<RunsVerb>
        },
        {
            "files",
            &FleetCommand::make<FilesVerb>
        },
        {
            "file-queue",
            &FleetCommand::make<FileQueueVerb>
        },
        {
            "installs",
            &FleetCommand::make<InstallsVerb>
        },
        {
            "audit",
            &FleetCommand::make<AuditVerb>
        },
        {
            "pending",
            &FleetCommand::make<ApprovalVerb>
        },
        {
            "approve",
            &FleetCommand::make<ApprovalVerb>
        },
        {
            "deny",
            &FleetCommand::make<ApprovalVerb>
        },
    };

    return kVerbs;
}

int FleetCommand::runVerb(CommandLine& line)
{
    const auto verb = verbs().find(line.positional()[0]);

    const bool takesId = line.positional()[0] == "approve" || line.positional()[0] == "deny";
    if (line.positional().size() > 1 && !takesId)
    {
        std::cerr << kUsageText;
        return FleetVerb::kUsage;
    }

    FleetProfile::fill(&line);

    if (verb == verbs().end() || !line.isSet("server"))
    {
        std::cerr << kUsageText;
        return FleetVerb::kUsage;
    }

    if (const std::string why = completeMachines(&line); !why.empty())
    {
        return FleetVerb::fail(why);
    }

    return verb->second(line)->run();
}
