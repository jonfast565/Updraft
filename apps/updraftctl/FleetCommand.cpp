#include "FleetCommand.h"

#include "AccessKeysCommand.h"
#include "Admin.h"
#include "AlertsCommand.h"
#include "AssignCommand.h"
#include "AutomationCommand.h"
#include "CareCommand.h"
#include "CertCommand.h"
#include "ChangesCommand.h"
#include "DoctorCommand.h"
#include "DraftsCommand.h"
#include "EnrolCommand.h"
#include "FleetProfile.h"
#include "HelpCommand.h"
#include "LoginCommand.h"
#include "MachinesCommand.h"
#include "MessageOption.h"
#include "NamedMachines.h"
#include "PackagesOption.h"
#include "ResultsCommand.h"
#include "RolloutCommand.h"
#include "RulesCommand.h"
#include "SchedulesCommand.h"
#include "ScriptOption.h"
#include "SortingCommand.h"
#include "TimesOption.h"
#include "TokenFile.h"
#include "TrustOption.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/fleet/ProfilesFile.h"
#include "updraft/fleet_client/ServerText.h"
#include "Verbs.h"
#include "VmExample.h"
#include "WakeCommand.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <map>

using updraft::base::CommandLine;
using updraft::base::Json;
using updraft::base::Text;
using updraft::fleet_client::ServerText;

namespace
{

constexpr std::size_t kShortestId = 6; // what counts as the start of a machine id
const VmExample kVmExamples[] =
{
    {
        "fusion",
        "arm64",
        "00:50:56:00:12:34",
        "vmware",
        "ipxe-disk"
    },
    {
        "utm",
        "arm64",
        "52:54:00:12:34:56",
        "qemu",
        "ipxe-disk"
    },
    {
        "libvirt",
        "amd64",
        "52:54:00:12:34:56",
        "qemu",
        "ipxe-disk"
    },
    {
        "hyperv",
        "amd64",
        "00:15:5d:00:12:34",
        "none",
        "disk"
    },
    {
        "tart",
        "arm64",
        "52:54:00:12:34:56",
        "none",
        "disk"
    },
    {
        "virtualbox",
        "amd64",
        "08:00:27:12:34:56",
        "none",
        "ipxe-disk"
    },
    {
        "proxmox",
        "amd64",
        "bc:24:11:12:34:56",
        "qemu",
        "disk"
    },
    {
        "qemu",
        "arm64",
        "52:54:00:12:34:56",
        "qemu",
        "ipxe-disk"
    },
};

const char* const kUsageText =
    "usage: updraftctl fleet login --server URL (--user NAME | --sso) | logout --server URL | whoami --server URL   (then --token-file is not needed)\n"
    "       updraftctl fleet init (--policy-repo O/R | --source URL) --product NAME[=O/R] ... [--server URL] [-o agent.json]   (a config for a new machine)\n"
    "       updraftctl fleet doctor MACHINE --server URL                    (why a machine does not answer)\n"
    "       updraftctl fleet status --server URL --token-file FILE [--product P] [--channel C] [--stale-days N] [--max-failure-rate R] [--json]\n"
    "       updraftctl fleet machines|compliance --server URL --token-file FILE [--json | --csv] [--fail-on-noncompliant]\n"
    "       updraftctl fleet machines ... (--where CONDITION | --tag TAG ...)   (those it holds for, e.g. 'disk.free < 10 GB')\n"
    "       updraftctl fleet tag ... (--machine ID ... | --where CONDITION | --tag TAG ...) [--add TAG ...] [--remove TAG ...]\n"
    "       updraftctl fleet note ... --machine ID --text TEXT\n"
    "       updraftctl fleet category|smart-group ...                       (what machines are sorted by; see category --help)\n"
    "       updraftctl fleet help [--take N | --close N]                    (who asked for help at a machine; see help --help)\n"
    "       updraftctl fleet access-keys [--make NAME | --end ID]           (for AI clients at /mcp; see access-keys --help)\n"
    "       updraftctl fleet automation [stop|resume]                       (commands the server approves without a person)\n"
    "       updraftctl fleet assign|requests ...                            (software for machines, and who asked for some; see assign --help)\n"
    "       updraftctl fleet rules check FILE [--json] | reference | put FILE --server URL --token-file FILE | from-osv PATH ...   (compliance rules)\n"
    "       updraftctl fleet push --server URL --token-file FILE --key FILE --action install|rollback|uninstall|check-now|pause|resume [--product P --version V]\n"
    "                             (--all | --group G ... | --machine ID ... | --tag TAG ... | --where CONDITION) [--valid-for MIN] [--override-window] [--accept-license NAME] [--dry-run]\n"
    "       updraftctl fleet push ... --action run-script --script FILE [--interpreter NAME] [--arg A ...] [--timeout-min N] [--check NAME:KIND:VALUE ...]\n"
    "                             (only the machines and whoever approves can read it; --leave-out: without machines nobody vouched for)\n"
    "       updraftctl fleet push ... --action run-script ... (--at TIME [--on DAYS] | --every MIN | --when \"every other Friday at 09:00\" [--from DATE]) --until DATE   (by itself)\n"
    "       updraftctl fleet schedules [--ended] [--json]                   (every script that runs by itself)\n"
    "       updraftctl fleet push ... --wait [--timeout T] [--format text|csv|json] [--group-output]   (then the combined results of every machine)\n"
    "       updraftctl fleet results --server URL --token-file FILE COMMAND... [--wait] ...   (the same for an earlier push; see results --help)\n"
    "       updraftctl fleet scripts languages                              (the script languages, how each is recognised and run)\n"
    "       updraftctl fleet push ... --action fetch --url URL [--name FILE] (--sha256 HEX --size BYTES | --from-file LOCAL_COPY)\n"
    "       updraftctl fleet push ... --action netboot --profiles FILE      (the boot server's profiles; {\"profiles\": []} clears them)\n"
    "       updraftctl fleet push ... --action packages (--install NAME[=VERSION] ... | --remove NAME ... | --update NAME ...\n"
    "                                 | --upgrade | --system-update | --force-update KB ... | (--hold-update KB ... | --hold-updates) --until DAY\n"
    "                                 | --release-update KB ... | --release-updates | --refresh)\n"
    "       updraftctl fleet push ... --action vm --vms FILE                 (create, start, stop, suspend, resume or delete VMs on a VM host)\n"
    "       updraftctl fleet push ... --action vm --op start|stop|suspend|resume|delete --vm NAME ...   (VMs the agent made)\n"
    "       updraftctl fleet push ... --action vm --op copy --vm NAME --as NEW ... --hypervisor NAME --network NAME [--no-start]\n"
    "       updraftctl fleet push ... --action vm --op snapshot|revert|delete-snapshot --vm NAME ... --snapshot NAME [--confirm NAME]\n"
    "                             (revert loses everything in the VM since the snapshot, and asks first)\n"
    "       updraftctl fleet push ... --snapshot-first NAME --snapshot-vm VM ... [--vm-host ID]   (a snapshot before any push that changes something)\n"
    "       updraftctl fleet push ... --action job --op stop|pause|resume --job COMMAND_ID   (the work an earlier command started)\n"
    "       updraftctl fleet push ... --two-people                             (leave it waiting for a second person's approval)\n"
    "       updraftctl fleet trust [ROOT.pem] [--server URL]                  (the root certificate this computer goes by, and who may do what)\n"
    "       updraftctl fleet pending --server URL --token-file FILE [--json]\n"
    "       updraftctl fleet approve ID --server URL --token-file FILE --key FILE [--yes]   (shows all of it, then approves the same bytes)\n"
    "       updraftctl fleet deny ID --server URL --token-file FILE [--yes]\n"
    "       updraftctl fleet drafts [show|approve|deny ID]                     (commands an AI client proposed; see updraftctl fleet drafts --help)\n"
    "       updraftctl fleet push ... --action macro --macro FILE                     (play mouse and keyboard steps; the person there is asked)\n"
    "       updraftctl fleet macro check FILE                               (is this macro valid? nothing is sent)\n"
    "       updraftctl fleet netboot example --kind debian|ubuntu|rhel|windows|proxmox --dir DIR [--arch amd64|arm64] [--hypervisor vmware|qemu]\n"
    "       updraftctl fleet netboot windows-files ISO-OR-FOLDER --dir DIR [--name PREFIX]   (WinPE's files for a windows profile)\n"
    "       updraftctl fleet vm example --hypervisor fusion|utm|libvirt|hyperv|tart|virtualbox|proxmox|qemu --dir DIR [--guest debian|windows]\n"
    "       updraftctl fleet rollout create|edit|list|show|advance|recall|delete ...   (staged rings; see updraftctl fleet rollout --help)\n"
    "       updraftctl fleet output --server URL --token-file FILE (--command ID | --log ID) --machine ID [--follow] [--key FILE]\n"
    "       updraftctl fleet push ... --action run-script --script FILE --name NAME --at 03:00 [--on mon,fri] --until 2027-01-31   (or --every MINUTES)\n"
    "       updraftctl fleet runs --server URL --token-file FILE --command ID [--machine ID] [--json]   (how such a script went)\n"
    "       updraftctl fleet push ... --action message --title TEXT --text TEXT [--urgent]   (for the people at the machines)\n"
    "       updraftctl fleet push ... --action local-account --op lock|unlock|admin|no-admin --account NAME [--for MINUTES|good]   (admin: make it an administrator, for that long; over 7 days needs the right unlimited-time)\n"
    "       updraftctl fleet push ... --action collect --entry NAME ...      (files the machine's owner listed under that name)\n"
    "       updraftctl fleet push ... --action collect --vm NAME ...         (a picture of what that VM's screen shows)\n"
    "       updraftctl fleet files --server URL --token-file FILE --command ID --machine ID --key FILE --out FILE.tar   (what collect sent back)\n"
    "       updraftctl fleet installs --server URL --token-file FILE --machine ID [--json]\n"
    "       updraftctl fleet audit --server URL --token-file FILE [--after N] [--limit M] [--json]     (the server's own record of admin actions)\n";

CommandLine options()
{
    CommandLine line("updraftctl fleet", "The fleet server's admin API");

    line.add({ "server", "url", "Fleet server base URL (updraftfleetd)", "" })
        .add(
            {
                "token-file", "file",
                "File with the admin token, - = standard input (or UPDRAFT_FLEET_TOKEN; without one, your sign-in from fleet login)",
                ""
            })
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
                "push: install, rollback, uninstall, check-now, pause, resume, run-script, fetch, netboot, packages, vm, job, macro, restart, collect, wake, message or local-account",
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
        .add({ "out", "file", "files: where to save the archive (.tar)", "" })
        .add(
            {
                "name", "name",
                "push fetch: the file name in the machine's downloads folder (default: from the URL); push run-script with --at or --every: what to call it",
                ""
            })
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
        .add({ "as", "name", "push vm --op copy: the name of a copy (repeatable)", "", {}, true })
        .add({ "hypervisor", "name", "push vm --op copy: the one the VM is on", "" })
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
        .positionals(1, 2, "status|machines|compliance|push|pending|cosign|decline|output|runs|installs|audit");
    TimesOption::add(&line);
    MessageOption::add(&line);
    TrustOption::add(&line);
    PackagesOption::add(&line, "push packages: ");
    ResultsCommand::addOptions(&line, "push: ");
    return line;
}

}

// Tart VMs come from a template: there is nothing to install, so no netboot profiles.
int FleetCommand::tartExample(Json vm, const std::string& dir)
{
    vm.set("template", "debian-base");

    Json list = Json::Array{};

    list.push(std::move(vm));

    if (const int rc = Verbs::writeNew(dir, { { "vms.json", Json().set("vms", std::move(list)).dump(2) + "\n" } });
        rc != Verbs::kOk)
    {
        return rc;
    }

    std::cout << "wrote " << dir
              << "/vms.json (lab01, a copy of the owner's template \"debian-base\", on the owner's network \"lab\")\n"
              << "next: updraftctl fleet push ... --action vm --vms " << dir << "/vms.json --machine VM_HOST_ID\n";
    return Verbs::kOk;
}

// The example's profiles for the VM's own MAC, or the VM would find nothing to install.
std::string FleetCommand::profilesFor(const std::string& profiles, const std::string& mac)
{
    const auto doc = Json::parse(profiles);
    Json profile = (*doc)["profiles"].array().front();

    profile.set("mac", mac);
    return Json().set("profiles", Json::Array{ std::move(profile) }).dump(2) + "\n";
}

CommandLine FleetCommand::vmOptions()
{
    CommandLine line("updraftctl fleet vm", "Virtual machines for the VM host role");

    line.add({ "dir", "folder", "where to write vms.json, profiles.json and the answer file", "" })
        .add({ "hypervisor", "name", updraft::fleet::Vms::hypervisorList(), "" })
        .add({ "guest", "name", "debian (default) or windows", "" })
        .add({ "arch", "name", "arm64 or amd64 (default: arm64 on a Mac's hypervisors, amd64 on the others)", "" })
        .positionals(1, 1, "example");
    return line;
}

Json FleetCommand::vmSpec(const std::string& guest, const std::string& arch)
{
    const bool windows = guest == "windows";

    return Json()
        .set("arch", arch)
        .set("cpus", windows ? 4 : 2)
        .set("memory_mib", windows ? 4096 : 2048)
        .set("disk_gib", windows ? 64 : 20)
        .set("guest", guest);
}

void FleetCommand::sayNext(const std::string& dir, const std::string& guest, const std::string& arch)
{
    std::cout
        << (guest == "windows"
                ? "next: copy WinPE's files out of the ISO (updraftctl fleet netboot windows-files), fetch them, the drivers, the\n"
                  "      tools .zip and ipxe-" +
                      arch + ".efi to the VM host, set the lab password, put their SHA-256s in, then\n"
                : "next: fetch the " + arch + " kernel and initrd and ipxe-" + arch +
                      ".efi to the VM host, put their SHA-256s in, then\n")
        << "      updraftctl fleet push ... --action netboot --profiles " << dir
        << "/profiles.json --machine VM_HOST_ID\n"
        << "      updraftctl fleet push ... --action vm --vms " << dir << "/vms.json --machine VM_HOST_ID\n";
}

Json FleetCommand::labVm(const std::string& hypervisor, const std::string& mac, const std::string& boot)
{
    Json vm;

    vm.set("op", "create")
        .set("name", "lab01")
        .set("hypervisor", hypervisor)
        .set("mac", mac)
        .set("network", "lab")
        .set("boot", boot)
        .set("start", true);
    return vm;
}

// updraftctl fleet vm example --dir DIR --hypervisor NAME: a VM list and the netboot profiles that install it (Debian
// or Windows, the hypervisor's guest tools), with the same MAC in both.
int FleetCommand::vm(const std::vector<std::string>& args)
{
    using updraft::fleet::ProfilesFile;
    CommandLine line = vmOptions();
    std::string why;
    const std::string hypervisor =
        line.parse(args, &why) && !line.helpRequested() ? line.value("hypervisor") : std::string();
    const std::string guest = line.isSet("guest") ? line.value("guest") : "debian";

    const auto matches = [&](const VmExample& example)
    {
        return hypervisor == example.hypervisor;
    };

    const auto found = std::find_if(std::begin(kVmExamples), std::end(kVmExamples), matches);
    const std::string arch = line.isSet("arch")               ? line.value("arch")
                             : found == std::end(kVmExamples) ? ""
                                                              : found->arch;

    if (found == std::end(kVmExamples) || (guest != "debian" && guest != "windows") ||
        (arch != "arm64" && arch != "amd64") || line.positional().empty() || line.positional()[0] != "example" ||
        !line.isSet("dir"))
    {
        std::cerr
            << "usage: updraftctl fleet vm example --hypervisor fusion|utm|libvirt|hyperv|tart|virtualbox|proxmox|qemu --dir DIR [--guest debian|windows] [--arch arm64|amd64]\n";
        return Verbs::kUsage;
    }

    const ProfilesFile::Example example = ProfilesFile::example(guest, arch, found->guestTools);
    Json vm = labVm(hypervisor, found->mac, found->boot);

    if (hypervisor == "tart")
    {
        return tartExample(std::move(vm), line.value("dir"));
    }

    vm.set("spec", vmSpec(guest, arch));

    Json list = Json::Array{};

    list.push(std::move(vm));

    updraft::fleet::Vms checked;
    if (!updraft::fleet::Vms::read(list, &checked, &why))
    {
        std::cerr << "updraftctl fleet vm: " << why << "\n";
        return Verbs::kUsage;
    }

    const std::string dir = line.value("dir");

    if (const int rc = Verbs::writeNew(dir,
    {
        { "vms.json", Json().set("vms", std::move(list)).dump(2) + "\n" },
        { "profiles.json", profilesFor(example.profiles, found->mac) },
        { example.configName, example.config }
    });
        rc != Verbs::kOk)
    {
        return rc;
    }

    std::cout << "wrote " << dir << "/vms.json, profiles.json and " << example.configName << " (lab01, " << found->mac
              << ", on the owner's network \"lab\")\n";
    sayNext(dir, guest, arch);
    return Verbs::kOk;
}

std::string FleetCommand::tokenFor(const std::string& server, const std::string& file)
{
    if (!file.empty())
    {
        return TokenFile::text(file);
    }

    const char* env = std::getenv("UPDRAFT_FLEET_TOKEN");

    return env && *env ? env : LoginCommand::savedToken(server);
}

std::optional<Json> FleetCommand::summary(const std::string& server, const std::string& token,
                                          const std::string& product, const std::string& channel, int staleDays,
                                          std::string* error)
{
    std::map<std::string, std::string> q
    {
        {
            "stale_days",
            std::to_string(staleDays)
        }
    };

    if (!product.empty())
    {
        q["product"] = product;
    }

    if (!channel.empty())
    {
        q["channel"] = channel;
    }

    return Admin(server, token).call("GET", "/admin/fleet", {}, error, q);
}

// An older server ignores the condition and answers with every machine, so an answer that does not repeat it is
// refused.
std::optional<Json> FleetCommand::find(const std::string& server, const std::string& token, const std::string& where,
                                       std::string* error)
{
    auto answer = Admin(server, token).call("GET", "/admin/machines", {}, error, { { "where", where } });
    if (!answer || (*answer)["where"].asString() == ServerText::clean(Json(where)).asString())
    {
        return answer;
    }

    *error = "this fleet server is too old to find machines by a condition or a tag";

    return std::nullopt;
}

std::map<std::string, std::string> FleetCommand::queryOf(const std::string& path)
{
    const std::size_t found = path.find('?');
    std::map<std::string, std::string> query;

    for (const std::string& part :
         found == std::string::npos ? std::vector<std::string>() : Text::split(path.substr(found + 1), '&'))
    {
        const std::size_t eq = part.find('=');

        query[part.substr(0, eq)] =
            eq == std::string::npos ? std::string() : updraft::base::Url::percentDecode(part.substr(eq + 1));
    }

    return query;
}

std::optional<Json> FleetCommand::call(const std::string& server, const std::string& token, const std::string& method,
                                       const std::string& path, const std::string& body, std::string* error,
                                       bool* refused)
{
    const Admin admin(server, token);
    auto out = admin.call(method, path.substr(0, path.find('?')), body, error, queryOf(path));

    if (refused)
    {
        *refused = !out && admin.answered;
    }

    return out;
}

std::optional<Json> FleetCommand::callRaw(const std::string& server, const std::string& token,
                                          const std::string& method, const std::string& path, const std::string& body,
                                          std::string* error)
{
    return Admin(server, token).call(method, path.substr(0, path.find('?')), body, error, queryOf(path), true);
}

std::string FleetCommand::newestVersionLine(const Json& product, double maxRate, bool* above)
{
    const Json& newest = product["newest"];
    *above = false;

    if (newest.object().empty())
    {
        return {};
    }

    const double rate = newest["failure_rate"].asNumber();
    *above = rate > maxRate;
    char pct[32];

    std::snprintf(pct, sizeof pct, rate * 100 < 10 ? "%.1f" : "%.0f", rate * 100);
    return "newest " + newest["version"].asString() + ": " + Verbs::num(newest["attempts"]) + " attempt(s), " +
           Verbs::num(newest["failed"]) + " failed (" + pct + "%)";
}

bool FleetCommand::isWholeId(const std::string& id)
{
    return id.size() == 32 && id.find_first_not_of("0123456789abcdef") == std::string::npos;
}

// The ids that `given` could mean: a whole id, the start of one, or a label.
std::vector<std::string> FleetCommand::idsOf(const Json& machines, const std::string& given)
{
    std::vector<std::string> found;

    for (const Json& machine : machines.array())
    {
        const std::string& id = machine["id"].asString();
        const std::string& label = machine["label"].asString();

        if (id == given)
        {
            return { id };
        }

        if (label == given || (given.size() >= kShortestId && id.starts_with(given)))
        {
            found.push_back(id);
        }
    }

    return found;
}

std::optional<std::vector<std::string>> FleetCommand::machineIds(const std::string& server, const std::string& token,
                                                                 const std::vector<std::string>& given,
                                                                 std::string* error)
{
    if (std::ranges::all_of(given, isWholeId))
    {
        return given;
    }

    const auto answer = Admin(server, token).call("GET", "/admin/machines", {}, error);

    if (!answer)
    {
        return std::nullopt;
    }

    std::vector<std::string> out;

    for (const std::string& one : given)
    {
        if (isWholeId(one))
        {
            out.push_back(one);
            continue;
        }

        const std::vector<std::string> found = idsOf((*answer)["machines"], one);

        if (found.size() != 1)
        {
            *error = found.empty() ? "no machine is \"" + one + "\" (updraftctl fleet machines lists them)"
                                   : "\"" + one + "\" could be " + std::to_string(found.size()) +
                                         " machines: " + Text::join(found, ", ");

            return std::nullopt;
        }

        if (found[0] != one)
        {
            std::cerr << one << " is " << found[0] << "\n";
        }

        out.push_back(found[0]);
    }

    return out;
}

bool FleetCommand::completeIds(CommandLine* p, const std::vector<std::string>& options, std::string* error)
{
    const std::string server = p->value("server");
    for (const std::string& name : options)
    {
        if (!p->isSet(name))
        {
            continue;
        }

        const auto ids = machineIds(server, tokenFor(server, p->value("token-file")), p->values(name), error);

        if (!ids)
        {
            return false;
        }

        p->set(name, *ids);
    }

    return true;
}

const std::map<std::string, FleetCommand::Command>& FleetCommand::commands()
{
    static const std::map<std::string, Command> kCommands
    {
        {
            "init",
            &EnrolCommand::run
        },
        {
            "doctor",
            &DoctorCommand::run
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
            &Verbs::netboot
        },
        {
            "vm",
            &FleetCommand::vm
        },
        {
            "rollout",
            &RolloutCommand::run
        },
        {
            "macro",
            &Verbs::macro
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
        return CertCommand::trust({ args.begin() + 1, args.end() }, { std::cout, std::cerr });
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
        return Verbs::kUsage;
    }

    if (line.helpRequested())
    {
        std::cout << kUsageText << "\n" << line.helpText();
        return Verbs::kOk;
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

        if (!completeIds(line, { option }, &why))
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

int FleetCommand::runVerb(CommandLine& line)
{
    using Handler = int (Verbs::*)() const;

    static const std::map<std::string, Handler> kVerbs
    {
        {
            "status",
            &Verbs::status
        },
        {
            "machines",
            &Verbs::machines
        },
        {
            "compliance",
            &Verbs::compliance
        },
        {
            "push",
            &Verbs::push
        },
        {
            "output",
            &Verbs::output
        },
        {
            "runs",
            &Verbs::runs
        },
        {
            "files",
            &Verbs::files
        },
        {
            "installs",
            &Verbs::installs
        },
        {
            "audit",
            &Verbs::audit
        },
        {
            "pending",
            &Verbs::pending
        },
        {
            "approve",
            &Verbs::approve
        },
        {
            "deny",
            &Verbs::deny
        }
    };

    const auto verb = kVerbs.find(line.positional()[0]);

    const bool takesId = line.positional()[0] == "approve" || line.positional()[0] == "deny";
    if (line.positional().size() > 1 && !takesId)
    {
        std::cerr << kUsageText;
        return Verbs::kUsage;
    }

    FleetProfile::fill(&line);

    if (verb == kVerbs.end() || !line.isSet("server"))
    {
        std::cerr << kUsageText;
        return Verbs::kUsage;
    }

    if (const std::string why = completeMachines(&line); !why.empty())
    {
        return Verbs::fail(why);
    }

    const Verbs verbs(line);

    return (verbs.*verb->second)();
}
