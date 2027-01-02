#include "updraft/agent/SettingValues.h"

#include "updraft/agent_config/AgentConfig.h"

#include "updraft/settings/LocalSettings.h"

#include <map>

namespace updraft::agent
{

using base::Json;
using settings::LocalSettings;
using C = AgentConfig;

namespace
{

using Read = Json (*)(const C&);

Json text(const std::string& s)
{
    return s.empty() ? Json() : Json(s);
}

Json texts(const std::vector<std::string>& all)
{
    Json list = Json::Array{};

    for (const std::string& s : all)
    {
        list.push(s);
    }

    return list;
}

Json nothing(const C&)
{
    return {};
}

bool boots(const C& c)
{
    return c.netboot.enabled;
} // what else is in there is not even read before

bool ownNetwork(const C& c)
{
    return c.netboot.enabled && !c.netboot.helper;
}

const std::map<std::string, Read>& table()
{
    static const std::map<std::string, Read> all =
    {
        {
            "install_mode",
            [](const C& c) -> Json
            {
                return c.installMode;
            }
        },
        {
            "install_schedule",
            &nothing
        },
        {
            "maintenance_window",
            &nothing
        },
        {
            "check_interval_minutes",
            [](const C& c) -> Json
            {
                return c.checkIntervalMinutes;
            }
        },
        {
            "jitter_percent",
            [](const C& c) -> Json
            {
                return c.jitterPercent;
            }
        },
        {
            "defer_on_metered",
            [](const C& c) -> Json
            {
                return c.deferOnMetered;
            }
        },
        {
            "max_bytes_per_sec",
            [](const C& c) -> Json
            {
                return c.maxBytesPerSec;
            }
        },
        {
            "keep_packages",
            [](const C& c) -> Json
            {
                return c.keepPackages;
            }
        },
        {
            "undo_window_hours",
            [](const C& c) -> Json
            {
                return c.undoWindowHours;
            }
        },
        {
            "host_groups",
            [](const C& c)
            {
                return texts(c.hostGroups);
            }
        },
        {
            "categories",
            [](const C& c)
            {
                return texts(c.categories);
            }
        },
        {
            "portal.enabled",
            [](const C& c) -> Json
            {
                return c.portal.enabled;
            }
        },
        {
            "report.label",
            [](const C& c)
            {
                return text(c.report.label);
            }
        },
        {
            "report.state",
            [](const C& c) -> Json
            {
                return c.report.state;
            }
        },
        {
            "report.telemetry",
            [](const C& c) -> Json
            {
                return c.report.telemetry;
            }
        },
        {
            "report.posture",
            [](const C& c) -> Json
            {
                return c.report.posture;
            }
        },
        {
            "report.disks",
            [](const C& c) -> Json
            {
                return c.report.disks;
            }
        },
        {
            "report.accounts",
            [](const C& c) -> Json
            {
                return c.report.accounts;
            }
        },
        {
            "report.identify",
            [](const C& c) -> Json
            {
                return c.report.identify;
            }
        },
        {
            "report.details",
            [](const C& c) -> Json
            {
                return c.report.details;
            }
        },
        {
            "report.commands",
            [](const C& c) -> Json
            {
                return c.report.commands;
            }
        },
        {
            "report.live",
            [](const C& c) -> Json
            {
                return c.report.live;
            }
        },
        {
            "report.install_logs",
            [](const C& c) -> Json
            {
                return c.report.installLogs;
            }
        },
        {
            "report.software",
            [](const C& c) -> Json
            {
                return c.report.software;
            }
        },
        {
            "report.requests",
            [](const C& c) -> Json
            {
                return c.report.requests;
            }
        },
        {
            "report.wake.network",
            [](const C& c)
            {
                return text(c.report.wakeNetwork);
            }
        },
        {
            "external_installers.enabled",
            [](const C& c) -> Json
            {
                return c.externalInstallers.enabled;
            }
        },
        {
            "external_installers.without_grant",
            [](const C& c) -> Json
            {
                return c.externalInstallers.withoutGrant;
            }
        },
        {
            "self_service.health",
            [](const C& c) -> Json
            {
                return c.selfService.health;
            }
        },
        {
            "self_service.programs",
            [](const C& c) -> Json
            {
                return c.selfService.programs;
            }
        },
        {
            "self_service.help",
            [](const C& c) -> Json
            {
                return c.selfService.help;
            }
        },
        {
            "self_service.admin",
            &nothing
        },
        {
            "self_service.services",
            [](const C& c)
            {
                return texts(c.selfService.services);
            }
        },
        {
            "os_packages.enabled",
            [](const C& c) -> Json
            {
                return c.osPackages.enabled;
            }
        },
        {
            "os_packages.remove",
            [](const C& c) -> Json
            {
                return c.osPackages.remove;
            }
        },
        {
            "os_packages.timeout_minutes",
            [](const C& c) -> Json
            {
                return c.osPackages.timeoutMinutes;
            }
        },
        {
            "os_packages.manager",
            [](const C& c) -> Json
            {
                return c.osPackages.manager;
            }
        },
        {
            "os_packages.upgrade",
            [](const C& c) -> Json
            {
                return c.osPackages.upgrade;
            }
        },
        {
            "guest_tools.auto",
            [](const C& c) -> Json
            {
                return c.guestTools.autoInstall;
            }
        },
        {
            "scripts.enabled",
            [](const C& c) -> Json
            {
                return c.scripts.enabled;
            }
        },
        {
            "scripts.interpreters",
            [](const C& c)
            {
                return texts(c.scripts.interpreters);
            }
        },
        {
            "scripts.max_output_kib",
            [](const C& c) -> Json
            {
                return c.scripts.maxOutputKib;
            }
        },
        {
            "terminal.enabled",
            [](const C& c) -> Json
            {
                return c.terminal.enabled;
            }
        },
        {
            "terminal.max_minutes",
            [](const C& c) -> Json
            {
                return c.terminal.maxMinutes;
            }
        },
        {
            "terminal.shell",
            [](const C& c)
            {
                return text(c.terminal.shell);
            }
        },
        {
            "log.level",
            [](const C& c) -> Json
            {
                return c.log.level;
            }
        },
        {
            "manage.enabled",
            [](const C& c) -> Json
            {
                return c.manage.enabled;
            }
        },
        {
            "manage.control",
            [](const C& c) -> Json
            {
                return c.manage.control;
            }
        },
        {
            "manage.max_minutes",
            [](const C& c) -> Json
            {
                return c.manage.maxMinutes;
            }
        },
        {
            "files.enabled",
            [](const C& c) -> Json
            {
                return c.files.enabled;
            }
        },
        {
            "files.change",
            [](const C& c) -> Json
            {
                return c.files.change;
            }
        },
        {
            "files.folders",
            [](const C& c) -> Json
            {
                return texts(c.files.folders);
            }
        },
        {
            "files.at_once",
            [](const C& c) -> Json
            {
                return c.files.atOnce;
            }
        },
        {
            "files.max_minutes",
            [](const C& c) -> Json
            {
                return c.files.maxMinutes;
            }
        },
        {
            "files.max_gib",
            [](const C& c) -> Json
            {
                return c.files.maxGib;
            }
        },
        {
            "desktop.enabled",
            [](const C& c) -> Json
            {
                return c.desktop.enabled;
            }
        },
        {
            "desktop.control",
            [](const C& c) -> Json
            {
                return c.desktop.control;
            }
        },
        {
            "desktop.macros",
            [](const C& c) -> Json
            {
                return c.desktop.macros;
            }
        },
        {
            "desktop.sound",
            [](const C& c) -> Json
            {
                return c.desktop.sound;
            }
        },
        {
            "desktop.microphone",
            [](const C& c) -> Json
            {
                return c.desktop.microphone;
            }
        },
        {
            "desktop.ask",
            [](const C& c) -> Json
            {
                return c.desktop.ask;
            }
        },
        {
            "desktop.hold_input",
            [](const C& c) -> Json
            {
                return c.desktop.holdInput;
            }
        },
        {
            "desktop.unattended",
            [](const C& c) -> Json
            {
                return c.desktop.unattended;
            }
        },
        {
            "desktop.max_minutes",
            [](const C& c) -> Json
            {
                return c.desktop.maxMinutes;
            }
        },
        {
            "desktop.max_fps",
            [](const C& c) -> Json
            {
                return c.desktop.maxFps;
            }
        },
        {
            "restart.enabled",
            [](const C& c) -> Json
            {
                return c.restart.enabled;
            }
        },
        {
            "restart.defer_hours",
            [](const C& c) -> Json
            {
                return c.restart.deferHours;
            }
        },
        {
            "restart.warn_minutes",
            [](const C& c) -> Json
            {
                return c.restart.warnMinutes;
            }
        },
        {
            "restart.window",
            &nothing
        },
        {
            "messages.enabled",
            [](const C& c) -> Json
            {
                return c.messagesEnabled;
            }
        },
        {
            "accounts.enabled",
            [](const C& c) -> Json
            {
                return c.accountsEnabled;
            }
        },
        {
            "automation.enabled",
            [](const C& c) -> Json
            {
                return c.automationEnabled;
            }
        },
        {
            "automation.build_folder",
            [](const C& c) -> Json
            {
                return c.buildFolder;
            }
        },
        {
            "self_update.enabled",
            [](const C& c) -> Json
            {
                return c.ownUpdate.enabled;
            }
        },
        {
            "system.apply",
            [](const C& c) -> Json
            {
                return c.systemItems.apply == SystemItems::Apply::Keep    ? "keep"
                       : c.systemItems.apply == SystemItems::Apply::Watch ? "watch"
                                                                          : "off";
            }
        },
        {
            "system.firewall",
            &nothing
        },
        {
            "system.screen_lock",
            &nothing
        },
        {
            "system.updates",
            &nothing
        },
        {
            "system.give_back",
            &nothing
        },
        {
            "system.services",
            &nothing
        },
        {
            "system.files",
            &nothing
        },
        {
            "system.registry",
            &nothing
        },
        {
            "system.preferences",
            &nothing
        },
        {
            "wake.send",
            [](const C& c) -> Json
            {
                return c.wakeSend;
            }
        },
        {
            "os_updates.enabled",
            [](const C& c) -> Json
            {
                return c.osUpdates.enabled;
            }
        },
        {
            "os_updates.timeout_minutes",
            [](const C& c) -> Json
            {
                return c.osUpdates.timeoutMinutes;
            }
        },
        {
            "os_updates.hold",
            [](const C& c) -> Json
            {
                return c.osUpdates.hold;
            }
        },
        {
            "os_updates.max_hold_days",
            [](const C& c) -> Json
            {
                return c.osUpdates.maxHoldDays;
            }
        },
        {
            "downloads.enabled",
            [](const C& c) -> Json
            {
                return c.downloads.enabled;
            }
        },
        {
            "downloads.max_gib",
            [](const C& c) -> Json
            {
                return c.downloads.maxGib;
            }
        },
        {
            "downloads.hosts",
            [](const C& c)
            {
                return texts(c.downloads.hosts);
            }
        },
        {
            "downloads.dir",
            [](const C& c)
            {
                return text(c.downloads.dir);
            }
        },
        {
            "collect.enabled",
            [](const C& c) -> Json
            {
                return c.collect.enabled;
            }
        },
        {
            "collect.max_kib",
            [](const C& c) -> Json
            {
                return c.collect.maxKib;
            }
        },
        {
            "collect.entries",
            &nothing
        },
        {
            "vms.enabled",
            [](const C& c) -> Json
            {
                return c.vms.enabled;
            }
        },
        {
            "vms.max_vms",
            [](const C& c) -> Json
            {
                return c.vms.maxVms;
            }
        },
        {
            "vms.max_memory_mib",
            [](const C& c) -> Json
            {
                return c.vms.maxMemoryMib;
            }
        },
        {
            "vms.max_disk_gib",
            [](const C& c) -> Json
            {
                return c.vms.maxDiskGib;
            }
        },
        {
            "vms.max_cpus",
            [](const C& c) -> Json
            {
                return c.vms.maxCpus;
            }
        },
        {
            "vms.max_snapshots",
            [](const C& c) -> Json
            {
                return c.vms.maxSnapshots;
            }
        },
        {
            "vms.max_snapshot_gib",
            [](const C& c) -> Json
            {
                return c.vms.maxSnapshotGib;
            }
        },
        {
            "vms.pictures",
            [](const C& c) -> Json
            {
                return c.vms.pictures;
            }
        },
        {
            "vms.copy_any",
            [](const C& c) -> Json
            {
                return c.vms.copyAny;
            }
        },
        {
            "vms.manage_others",
            [](const C& c) -> Json
            {
                return c.vms.manageOthers;
            }
        },
        {
            "vms.hypervisors",
            [](const C& c)
            {
                return texts(c.vms.hypervisors);
            }
        },
        {
            "vms.dir",
            [](const C& c)
            {
                return text(c.vms.dir);
            }
        },
        {
            "vms.templates",
            &nothing
        },
        {
            "vms.images",
            &nothing
        },
        {
            "vms.networks",
            &nothing
        },
        {
            "vms.pools",
            &nothing
        },
        {
            "vms.proxmox",
            &nothing
        },
        {
            "vms.vmcli",
            [](const C& c)
            {
                return text(c.vms.vmcli);
            }
        },
        {
            "vms.vmrun",
            [](const C& c)
            {
                return text(c.vms.vmrun);
            }
        },
        {
            "vms.virsh",
            [](const C& c)
            {
                return text(c.vms.virsh);
            }
        },
        {
            "vms.qemu_img",
            [](const C& c)
            {
                return text(c.vms.qemuImg);
            }
        },
        {
            "vms.powershell",
            [](const C& c)
            {
                return text(c.vms.powershell);
            }
        },
        {
            "vms.tart",
            [](const C& c)
            {
                return text(c.vms.tart);
            }
        },
        {
            "vms.qemu",
            [](const C& c)
            {
                return text(c.vms.qemu);
            }
        },
        {
            "vms.vboxmanage",
            [](const C& c)
            {
                return text(c.vms.vboxmanage);
            }
        },
        {
            "products",
            &nothing
        },
        {
            "source.kind",
            [](const C& c) -> Json
            {
                return c.source.kind;
            }
        },
        {
            "source.url",
            [](const C& c)
            {
                return text(c.source.url);
            }
        },
        {
            "source.authorization",
            [](const C& c)
            {
                return text(c.source.authorization);
            }
        },
        {
            "policy_repo",
            [](const C& c)
            {
                return c.policyRepo.isValid() ? text(c.policyRepo.toString()) : Json();
            }
        },
        {
            "policy_ref",
            [](const C& c)
            {
                return text(c.policyRef);
            }
        },
        {
            "policy_path",
            [](const C& c)
            {
                return text(c.policyPath);
            }
        },
        {
            "min_policy_serial",
            [](const C& c) -> Json
            {
                return c.minPolicySerial;
            }
        },
        {
            "nearby",
            &nothing
        },
        {
            "assigned",
            &nothing
        },
        {
            "report.find",
            [](const C& c) -> Json
            {
                return c.report.find;
            }
        },
        {
            "report.url",
            [](const C& c)
            {
                return text(c.report.url);
            }
        },
        {
            "root_certificate",
            &nothing
        },
        {
            "machine_id",
            &nothing
        },
        {
            "proxy",
            &nothing
        },
        {
            "github_token",
            [](const C& c)
            {
                return text(c.github.token);
            }
        },
        {
            "github_api",
            &nothing
        },
        {
            "netboot.enabled",
            [](const C& c) -> Json
            {
                return c.netboot.enabled;
            }
        },
        {
            "netboot.dhcp",
            [](const C& c) -> Json
            {
                return boots(c) && c.netboot.helper                   ? "helper"
                       : c.netboot.dhcp == NetbootConfig::Dhcp::Proxy ? "proxy"
                       : c.netboot.dhcp == NetbootConfig::Dhcp::None  ? "none"
                                                                      : "dnsmasq";
            }
        },
        {
            "netboot.interface",
            [](const C& c)
            {
                return text(c.netboot.interfaceName);
            }
        },
        {
            "netboot.address",
            [](const C& c)
            {
                return text(c.netboot.address);
            }
        },
        {
            "netboot.serve_as",
            [](const C& c)
            {
                return text(c.netboot.serveAs);
            }
        },
        {
            "netboot.netmask",
            [](const C& c)
            {
                return ownNetwork(c) ? text(c.netboot.netmask) : Json();
            }
        },
        {
            "netboot.dhcp_range",
            &nothing
        },
        {
            "netboot.router",
            [](const C& c)
            {
                return text(c.netboot.router);
            }
        },
        {
            "netboot.dns",
            [](const C& c)
            {
                return texts(c.netboot.dns);
            }
        },
        {
            "netboot.lease_minutes",
            [](const C& c)
            {
                return ownNetwork(c) ? Json(c.netboot.leaseMinutes) : Json();
            }
        },
        {
            "netboot.http_port",
            [](const C& c)
            {
                return ownNetwork(c) ? Json(c.netboot.httpPort) : Json();
            }
        },
        {
            "netboot.ipxe.bios",
            &nothing
        },
        {
            "netboot.ipxe.efi",
            &nothing
        },
        {
            "netboot.ipxe.arm64",
            &nothing
        },
        {
            "netboot.dnsmasq",
            [](const C& c)
            {
                return text(c.netboot.dnsmasq);
            }
        },
        {
            "netboot.work_dir",
            [](const C& c)
            {
                return text(c.netboot.workDir);
            }
        },
        {
            "netboot.report_clients",
            [](const C& c) -> Json
            {
                return c.netboot.reportClients;
            }
        },
        {
            "netboot.agent_config",
            &nothing
        },
        {
            "netboot.windows",
            &nothing
        },
        {
            "scope",
            [](const C& c) -> Json
            {
                return c.scope == Scope::User ? "user" : "system";
            }
        },
        {
            "state_dir",
            [](const C& c)
            {
                return text(c.stateDir);
            }
        },
        {
            "ipc_name",
            [](const C& c)
            {
                return text(c.ipcName);
            }
        },
        {
            "platform",
            [](const C& c)
            {
                return text(c.platform);
            }
        },
    };

    return all;
}

} // namespace

// Programs that are only on some systems.
bool SettingValues::elsewhere(const std::string& path)
{
#ifdef __APPLE__
    return path == "vms.virsh" || path == "vms.powershell";
#elif defined(_WIN32)
    return path == "vms.vmcli" || path == "vms.vmrun" || path == "vms.tart" || path == "vms.virsh" ||
           path == "vms.qemu";
#else
    return path == "vms.vmcli" || path == "vms.vmrun" || path == "vms.tart" || path == "vms.powershell" ||
           path == "vms.qemu";
#endif
}

bool SettingValues::known(const std::string& path)
{
    return table().contains(path);
}

std::vector<std::string> SettingValues::paths(const Json& own)
{
    std::vector<std::string> all;

    for (const auto* e : LocalSettings::all())
    {
        if (known(e->path) && (!elsewhere(e->path) || !SettingsSchema::at(own, e->path).isNull()))
        {
            all.emplace_back(e->path);
        }
    }

    return all;
}

Json SettingValues::at(const AgentConfig& config, const std::string& path)
{
    const auto it = table().find(path);

    return it == table().end() ? Json() : it->second(config);
}

} // namespace updraft::agent
