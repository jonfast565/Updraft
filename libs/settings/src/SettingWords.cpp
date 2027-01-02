#include "updraft/settings/SettingWords.h"

#include "Named.h"
#include "updraft/base/Text.h"
#include "updraft/settings/LocalSettings.h"
#include "updraft/settings/SettingShape.h"

#include <map>

namespace updraft::settings
{

using base::Json;
using Entry = SettingsSchema::Entry;
using Type = SettingsSchema::Type;

namespace
{

const std::map<std::string, Named>& names()
{
    static const std::map<std::string, Named> all =
    {
        {
            "host_groups",
            { "Machine", "Groups" }
        },
        {
            "categories",
            { "Machine", "Categories" }
        },
        {
            "report.label",
            { "Machine", "Name in the console" }
        },
        {
            "products",
            { "Updates", "Products" }
        },
        {
            "install_mode",
            { "Updates", "Install" }
        },
        {
            "check_interval_minutes",
            { "Updates", "Check every (min)" }
        },
        {
            "jitter_percent",
            { "Updates", "Spread checks by (%)" }
        },
        {
            "defer_on_metered",
            { "Updates", "Wait on a metered line" }
        },
        {
            "max_bytes_per_sec",
            { "Updates", "Download limit (bytes/s)" }
        },
        {
            "keep_packages",
            { "Updates", "Old versions kept" }
        },
        {
            "undo_window_hours",
            { "Updates", "Undo possible for (h)" }
        },
        {
            "maintenance_window",
            { "Updates", "Maintenance window" }
        },
        {
            "install_schedule",
            { "Updates", "Schedule" }
        },
        {
            "source.kind",
            { "Where updates come from", "Kind" }
        },
        {
            "source.url",
            { "Where updates come from", "Address" }
        },
        {
            "policy_repo",
            { "Where updates come from", "GitHub repository" }
        },
        {
            "policy_ref",
            { "Where updates come from", "Branch or tag" }
        },
        {
            "nearby",
            { "Where updates come from", "Machines nearby" }
        },
        {
            "report.state",
            { "Reports", "Installed versions" }
        },
        {
            "report.telemetry",
            { "Reports", "Telemetry" }
        },
        {
            "report.posture",
            { "Reports", "Security state" }
        },
        {
            "report.disks",
            { "Reports", "Disks and their health" }
        },
        {
            "report.accounts",
            { "Reports", "Local accounts" }
        },
        {
            "report.identify",
            { "Reports", "Computer name" }
        },
        {
            "report.details",
            { "Reports", "Serial number, addresses, user" }
        },
        {
            "report.commands",
            { "Reports", "Take commands" }
        },
        {
            "report.live",
            { "Reports", "Live connection" }
        },
        {
            "report.install_logs",
            { "Reports", "Install logs" }
        },
        {
            "report.wake.network",
            { "Wake", "Network" }
        },
        {
            "wake.send",
            { "Wake", "Wake others" }
        },
        {
            "scripts.enabled",
            { "Scripts", "Allowed" }
        },
        {
            "scripts.interpreters",
            { "Scripts", "Interpreters" }
        },
        {
            "scripts.max_output_kib",
            { "Scripts", "Output kept (KiB)" }
        },
        {
            "terminal.enabled",
            { "Terminal", "Allowed" }
        },
        {
            "terminal.max_minutes",
            { "Terminal", "Longest session (min)" }
        },
        {
            "terminal.shell",
            { "Terminal", "Shell" }
        },
        {
            "log.level",
            { "Agent's own record", "Write down, from" }
        },
        {
            "manage.enabled",
            { "Services and logs", "Allowed" }
        },
        {
            "manage.control",
            { "Services and logs", "Start, stop and end" }
        },
        {
            "manage.max_minutes",
            { "Services and logs", "Longest session (min)" }
        },
        {
            "files.enabled",
            { "Files", "Look and get" }
        },
        {
            "files.change",
            { "Files", "Send, move and delete" }
        },
        {
            "files.folders",
            { "Files", "Only these folders" }
        },
        {
            "files.at_once",
            { "Files", "Operations at once" }
        },
        {
            "files.max_minutes",
            { "Files", "Longest session (min)" }
        },
        {
            "files.max_gib",
            { "Files", "Largest operation (GiB)" }
        },
        {
            "desktop.enabled",
            { "Remote desktop", "Allowed" }
        },
        {
            "desktop.control",
            { "Remote desktop", "Mouse and keyboard" }
        },
        {
            "desktop.macros",
            { "Remote desktop", "Macros" }
        },
        {
            "desktop.sound",
            { "Remote desktop", "Sound" }
        },
        {
            "desktop.microphone",
            { "Remote desktop", "Microphone, asked each time" }
        },
        {
            "desktop.ask",
            { "Remote desktop", "Ask the person there" }
        },
        {
            "desktop.hold_input",
            { "Remote desktop", "Lock their mouse and keyboard" }
        },
        {
            "desktop.unattended",
            { "Remote desktop", "Without anybody there" }
        },
        {
            "desktop.max_minutes",
            { "Remote desktop", "Longest session (min)" }
        },
        {
            "desktop.max_fps",
            { "Remote desktop", "Pictures a second" }
        },
        {
            "restart.enabled",
            { "Restart", "Allowed" }
        },
        {
            "restart.defer_hours",
            { "Restart", "Can be put off for (h)" }
        },
        {
            "restart.warn_minutes",
            { "Restart", "Warning before (min)" }
        },
        {
            "restart.window",
            { "Restart", "Hours" }
        },
        {
            "self_update.enabled",
            { "Updraft", "Updates itself" }
        },
        {
            "messages.enabled",
            { "Messages", "Allowed" }
        },
        {
            "accounts.enabled",
            { "Accounts", "Lock and make administrators" }
        },
        {
            "automation.enabled",
            { "Automation", "Commands no person approved" }
        },
        {
            "automation.build_folder",
            { "Automation", "Folder for their files" }
        },
        {
            "os_updates.enabled",
            { "System updates", "Allowed" }
        },
        {
            "os_updates.timeout_minutes",
            { "System updates", "Longest run (min)" }
        },
        {
            "os_updates.hold",
            { "System updates", "Can be held back" }
        },
        {
            "os_updates.max_hold_days",
            { "System updates", "Held back at most (days)" }
        },
        {
            "os_packages.enabled",
            { "System packages", "Allowed" }
        },
        {
            "os_packages.manager",
            { "System packages", "Package manager" }
        },
        {
            "os_packages.remove",
            { "System packages", "Remove" }
        },
        {
            "os_packages.upgrade",
            { "System packages", "Upgrade" }
        },
        {
            "os_packages.timeout_minutes",
            { "System packages", "Longest run (min)" }
        },
        {
            "external_installers.enabled",
            { "Vendor installers", "Allowed" }
        },
        {
            "external_installers.without_grant",
            { "Vendor installers", "Own products without a grant" }
        },
        {
            "self_service.admin",
            { "Self-service", "Become administrator for a time" }
        },
        {
            "self_service.health",
            { "Self-service", "See the computer's health" }
        },
        {
            "self_service.help",
            { "Self-service", "Ask for help" }
        },
        {
            "self_service.programs",
            { "Self-service", "See and end their own programs" }
        },
        {
            "self_service.services",
            { "Self-service", "Services they may restart" }
        },
        {
            "portal.enabled",
            { "Software", "People can choose some" }
        },
        {
            "report.software",
            { "Reports", "Chosen software" }
        },
        {
            "report.requests",
            { "Reports", "Requests for software" }
        },
        {
            "downloads.enabled",
            { "Files", "Download to machines" }
        },
        {
            "downloads.max_gib",
            { "Files", "Largest download (GiB)" }
        },
        {
            "downloads.hosts",
            { "Files", "Download from" }
        },
        {
            "downloads.dir",
            { "Files", "Download to" }
        },
        {
            "collect.enabled",
            { "Files", "Collect from machines" }
        },
        {
            "system.apply",
            { "Operating system", "These settings" }
        },
        {
            "system.firewall",
            { "Operating system", "Firewall" }
        },
        {
            "system.screen_lock",
            { "Operating system", "Lock the screen after" }
        },
        {
            "system.updates",
            { "Operating system", "Install its updates" }
        },
        {
            "system.give_back",
            { "Operating system", "Back to what it was" }
        },
        {
            "system.services",
            { "Operating system", "Services" }
        },
        {
            "system.files",
            { "Operating system", "Files" }
        },
        {
            "system.registry",
            { "Operating system", "Registry values" }
        },
        {
            "system.preferences",
            { "Operating system", "Mac preferences" }
        },
        {
            "collect.max_kib",
            { "Files", "Collected at most (KiB)" }
        },
        {
            "collect.entries",
            { "Files", "What can be collected" }
        },
        {
            "vms.enabled",
            { "Virtual machines", "Allowed" }
        },
        {
            "vms.max_vms",
            { "Virtual machines", "At most" }
        },
        {
            "vms.max_memory_mib",
            { "Virtual machines", "Memory each (MiB)" }
        },
        {
            "vms.max_disk_gib",
            { "Virtual machines", "Disk each (GiB)" }
        },
        {
            "vms.max_cpus",
            { "Virtual machines", "Processors each" }
        },
        {
            "vms.max_snapshots",
            { "Virtual machines", "Snapshots each" }
        },
        {
            "vms.max_snapshot_gib",
            { "Virtual machines", "Snapshot size (GiB)" }
        },
        {
            "vms.pictures",
            { "Virtual machines", "Pictures of the screen" }
        },
        {
            "vms.hypervisors",
            { "Virtual machines", "Hypervisors" }
        },
        {
            "vms.dir",
            { "Virtual machines", "Folder" }
        },
        {
            "vms.templates",
            { "Virtual machines", "Templates" }
        },
        {
            "vms.images",
            { "Virtual machines", "Disk images" }
        },
        {
            "vms.copy_any",
            { "Virtual machines", "Copy any VM of the host" }
        },
        {
            "vms.manage_others",
            { "Virtual machines", "Take over VMs of the host" }
        },
        {
            "vms.networks",
            { "Virtual machines", "Networks" }
        },
        {
            "guest_tools.auto",
            { "Virtual machines", "Guest tools by themselves" }
        },
        {
            "assigned",
            { "Software", "Software the fleet puts here" }
        },
        // only in the machine's own file
        {
            "report.url",
            { "Fleet", "Server" }
        },
        {
            "report.find",
            { "Fleet", "Find the server when it moves" }
        },
        {
            "root_certificate",
            { "Fleet", "Root certificate" }
        },
        {
            "machine_id",
            { "Fleet", "Computer's number" }
        },
        {
            "proxy",
            { "Network", "Proxy" }
        },
        {
            "source.authorization",
            { "Where updates come from", "Sign-in for the server" }
        },
        {
            "github_token",
            { "Where updates come from", "GitHub token" }
        },
        {
            "github_api",
            { "Where updates come from", "GitHub's own server" }
        },
        {
            "policy_path",
            { "Where updates come from", "Policy file" }
        },
        {
            "min_policy_serial",
            { "Where updates come from", "Oldest policy taken" }
        },
        {
            "netboot.enabled",
            { "Boot server", "On" }
        },
        {
            "netboot.dhcp",
            { "Boot server", "Addresses come from" }
        },
        {
            "netboot.interface",
            { "Boot server", "Network interface" }
        },
        {
            "netboot.address",
            { "Boot server", "Address there" }
        },
        {
            "netboot.serve_as",
            { "Boot server", "Address others reach" }
        },
        {
            "netboot.netmask",
            { "Boot server", "Network mask" }
        },
        {
            "netboot.dhcp_range",
            { "Boot server", "Addresses handed out" }
        },
        {
            "netboot.router",
            { "Boot server", "Router" }
        },
        {
            "netboot.dns",
            { "Boot server", "Name servers" }
        },
        {
            "netboot.lease_minutes",
            { "Boot server", "An address is kept for (min)" }
        },
        {
            "netboot.http_port",
            { "Boot server", "Port" }
        },
        {
            "netboot.ipxe.bios",
            { "Boot server", "Boot file, BIOS" }
        },
        {
            "netboot.ipxe.efi",
            { "Boot server", "Boot file, UEFI" }
        },
        {
            "netboot.ipxe.arm64",
            { "Boot server", "Boot file, ARM" }
        },
        {
            "netboot.dnsmasq",
            { "Boot server", "dnsmasq program" }
        },
        {
            "netboot.work_dir",
            { "Boot server", "Folder" }
        },
        {
            "netboot.report_clients",
            { "Boot server", "Report addresses of machines" }
        },
        {
            "netboot.agent_config",
            { "Boot server", "Settings for new machines" }
        },
        {
            "netboot.windows",
            { "Boot server", "Windows installation" }
        },
        {
            "vms.pools",
            { "Virtual machines", "Build pools" }
        },
        {
            "vms.proxmox",
            { "Virtual machines", "Proxmox server" }
        },
        {
            "vms.vmcli",
            { "Virtual machines", "VMware vmcli" }
        },
        {
            "vms.vmrun",
            { "Virtual machines", "VMware vmrun" }
        },
        {
            "vms.virsh",
            { "Virtual machines", "virsh" }
        },
        {
            "vms.qemu_img",
            { "Virtual machines", "qemu-img" }
        },
        {
            "vms.powershell",
            { "Virtual machines", "PowerShell" }
        },
        {
            "vms.tart",
            { "Virtual machines", "Tart" }
        },
        {
            "vms.qemu",
            { "Virtual machines", "QEMU's folder" }
        },
        {
            "vms.vboxmanage",
            { "Virtual machines", "VBoxManage" }
        },
        {
            "applications",
            { "Updates", "Applications folder" }
        },
        {
            "scope",
            { "This agent", "Runs for" }
        },
        {
            "state_dir",
            { "This agent", "Records" }
        },
        {
            "ipc_name",
            { "This agent", "Socket" }
        },
        {
            "platform",
            { "This agent", "System" }
        },
    };

    return all;
}

}

SettingWords::Words SettingWords::of(const std::string& path)
{
    const auto it = names().find(path);

    return it == names().end() ? Words{} : Words{ it->second.section, it->second.name };
}

const std::vector<std::string>& SettingWords::sections()
{
    static const std::vector<std::string> all =
    {
        "Fleet", "Machine", "Updates", "Where updates come from", "Network", "Updraft", "Software", "Self-service",
        "Messages", "Reports", "Restart", "Operating system", "System updates", "System packages", "Vendor installers",
        "Scripts", "Terminal", "Services and logs", "Remote desktop", "Accounts", "Automation", "Files", "Wake",
        "Virtual machines", "Boot server", "Agent's own record", "This agent"
    };

    return all;
}

std::string SettingWords::choice(const std::string& path, const std::string& value)
{
    static const std::map<std::string, std::map<std::string, std::string>> all =
    {
        {
            "install_mode",
            { { "auto", "By itself" }, { "ask", "Ask first" }, { "download-only", "Only download" } }
        },
        {
            "log.level",
            { { "error", "Errors" }, { "warning", "Warnings and errors" }, { "info", "Everything" } }
        },
        {
            "source.kind",
            { { "github", "GitHub" }, { "https", "An update server" } }
        },
        {
            "os_packages.manager",
            { { "auto", "The system's own" } }
        },
        {
            "system.apply",
            { { "off", "Leave alone" }, { "watch", "Only say what differs" }, { "keep", "Keep as set" } }
        },
        {
            "system.firewall",
            { { "on", "On" }, { "leave", "Leave alone" } }
        },
        {
            "system.screen_lock",
            {
                { "1", "1 minute" },
                { "2", "2 minutes" },
                { "3", "3 minutes" },
                { "5", "5 minutes" },
                { "10", "10 minutes" },
                { "15", "15 minutes" },
                { "20", "20 minutes" },
                { "30", "30 minutes" },
                { "60", "60 minutes" },
                { "leave", "Leave alone" }
            }
        },
        {
            "system.updates",
            { { "automatic", "By itself" }, { "leave", "Leave alone" } }
        },
        {
            "scope",
            { { "system", "Everybody here" }, { "user", "One person" } }
        },
        {
            "netboot.dhcp",
            {
                { "dnsmasq", "This computer" },
                { "proxy", "The network's router" },
                { "none", "The hypervisor" },
                { "helper", "The boot helper" }
            }
        }
    };

    const auto it = all.find(path);

    if (it == all.end())
    {
        return value;
    }

    const auto word = it->second.find(value);

    return word == it->second.end() ? value : word->second;
}

std::string SettingWords::value(const Entry& e, const Json& v)
{
    if (v.isNull())
    {
        return {};
    }

    if (e.type == Type::Flag)
    {
        return v.asBool() ? "On" : "Off";
    }

    if (e.type == Type::Text || e.type == Type::Choice)
    {
        return v.asString();
    }

    if (e.type == Type::Number)
    {
        return std::to_string(v.asInt());
    }

    if (e.type != Type::Texts && std::string(e.path) != "products")
    {
        return v.dump();
    }

    std::vector<std::string> words;

    for (const Json& one : v.array())
    {
        words.push_back(one.isString() ? one.asString() : one["name"].asString());
    }

    return words.empty() ? "None" : base::Text::join(words, ", ");
}

std::string SettingWords::line(const Entry& e, const Json& shown)
{
    if (shown.isNull())
    {
        return {};
    }

    if (LocalSettings::isKept(shown))
    {
        return "Set";
    }

    if (e.type == Type::Choice || std::string(e.path) == "scope")
    {
        return choice(e.path, shown.asString());
    }

    if (std::string(e.path) == "assigned")
    {
        return shown.size() == 0 ? "None"
                                 : std::to_string(shown.size()) + (shown.size() == 1 ? " package" : " packages");
    }

    const SettingShape* shape = SettingShape::of(e.path);

    return shape ? shape->summary(shown) : value(e, shown);
}

} // namespace updraft::settings
