// +--------------------------------------------------------------------------------------------------+
// | File:        AgentConfig.h                                                                       |
// | Description: The agent's configuration as read from the machine's own file.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/CollectConfig.h"
#include "updraft/agent_config/DesktopConfig.h"
#include "updraft/agent_config/DownloadsConfig.h"
#include "updraft/agent_config/Export.h"
#include "updraft/agent_config/FilesConfig.h"
#include "updraft/agent_config/ManageConfig.h"
#include "updraft/agent_config/NearbyConfig.h"
#include "updraft/agent_config/NetbootConfig.h"
#include "updraft/agent_config/OsPackagesConfig.h"
#include "updraft/agent_config/OsUpdatesConfig.h"
#include "updraft/agent_config/OwnUpdatesConfig.h"
#include "updraft/agent_config/ProductConfig.h"
#include "updraft/agent_config/ProxySpec.h"
#include "updraft/agent_config/Scope.h"
#include "updraft/agent_config/SelfServiceConfig.h"
#include "updraft/agent_config/TerminalConfig.h"
#include "updraft/build_pool/GitHubApp.h"
#include "updraft/build_pool/PoolSettings.h"
#include "updraft/github/GitHubConfig.h"
#include "updraft/github/RepoRef.h"
#include "updraft/live/Transport.h"
#include "updraft/live/Transports.h"
#include "updraft/model/HomeFleet.h"
#include "updraft/model/RestartConfig.h"
#include "updraft/model/SystemItems.h"
#include "updraft/model/UndoRule.h"
#include "updraft/uds/SystemContext.h"
#include "updraft/vm_hosts/VmSettings.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::agent
{

struct UPDRAFT_AGENT_CONFIG_EXPORT AgentConfig
{
    std::string stateDir; // SQLite db, package cache, journal backups
    Scope scope = Scope::System;
    RepoRef policyRepo; // repository holding channels.json (+ .sig)
    std::string policyPath = "channels.json";
    std::int64_t minPolicySerial = 0; // older policies are refused, also on a machine that never had one
    std::string policyRef = "main";
    HomeFleet home = HomeFleet::builtIn(); // Updraft's own, which serves a machine without a fleet
    std::string rootCertificate;           // DER; the one thing a machine is set up to trust. Only this file sets it.
    std::string machineId;                 // default: core machineId()
    std::vector<std::string> hostGroups;
    std::vector<std::string> categories;        // "role.kiosk": what the fleet sorts this machine by
    std::vector<std::string> audiences() const; // both: a package may be for either
    std::vector<ProductConfig> products;
    std::vector<ProductConfig> packageProducts; // products with "package" (kept apart: their versions are not semver)
    GitHubConfig github;

    // Where policy and releases come from: GitHub (default) or any static host / folder (see ReleaseSource.h).
    struct Source
    {
        std::string kind = "github"; // github | https
        std::string url;             // https: the base (https://..., or file:/// for a local mirror), normalized
        std::string authorization;   // https: optional Authorization header value; a secret, never logged
    } source;

    // Fleet reports (off unless url is set): after each job, one small record (machine hash, product, version,
    // channel, outcome, error code) is POSTed to <url>. Queued while offline (at most 100, oldest dropped first).
    struct Report
    {
        std::string url; // https (or http://localhost for tests), normalized; "" = no reports
        bool state =
            // also send a snapshot of this machine (installed, downloaded and waiting, install time) when it changes
            true;
        bool telemetry =
            // also send scalar facts (agent version/uptime, free disk, OS) for the fleet console's compliance rules
            false;
        bool posture =
            // also send the machine's protection settings (disk encryption, firewall, ...); they show an attacker where
            // to aim
            false;
        bool disks =
            // also send every local volume with its space, and the health of the disks (DiskReport); volumes have names
            false;
        bool accounts =
            false; // also send the local accounts: names, who administers, who is locked, last sign-ins (AccountReport)
        bool identify =
            // reports say the label and the host name (otherwise the machine stays a hashed id); on when a machine
            // joins a fleet
            false;
        bool details =
            // make, serial number, addresses, who is signed in (ComputerDetails); without a word of its own as identify
            false;
        bool commands =
            false;         // accept signed commands (check-now, pause, install, rollback) from the fleet server's reply
        bool live = false; // with commands: keep a line open to the server, which says when a command waits (WakeLine)
        std::vector<live::Transport> liveTransports = live::Transports::all(); // what the line may use, best first
        bool installLogs =
            // stream each install's log (installer output, the agent's lines about it) to the server; it may name paths
            false;
        std::string
            // report this machine's hardware addresses, and that it is on this network, so that it can be woken; "" =
            // off
            wakeNetwork;
        bool find = true;      // look for the server on the local network when it does not answer (ServerFinder)
        std::string label;     // admin-chosen display name, sent only with identify
        bool software = false; // which packages of the catalogue were chosen here, and which catalogue this machine has
        bool requests =
            false; // people here may ask for a package: its id, their note and the hashed machine, never who
    } report;

    // Vendor installers (MSI, setup .exe, .pkg, Qt's installer...) run as this agent's user, often root or SYSTEM.
    // Which products may use one, from which hosts and with which licences is said by each package's grant
    // (model/Catalog.h), signed by a person; without one none runs, unless without_grant is on. `enabled` is the
    // machine's own no to all of them.
    struct ExternalInstallers
    {
        bool enabled = true;
        bool withoutGrant = false; // the products of these settings need none: the signed release and policy are enough
    } externalInstallers;

    // "Get software": the catalogue's packages, for whoever sits at this machine to choose from.
    struct Portal
    {
        bool enabled = true;
    } portal;

    SelfServiceConfig selfService;

    SystemItems systemItems; // how the operating system is to be (SystemKeeper)

    // Scripts sent in signed run-script commands. They run arbitrary code as this agent's user, so they are off until
    // the machine's owner turns them on and names the interpreters; their output goes to the fleet server, which may
    // hold host data.
    struct Scripts
    {
        bool enabled = false;
        std::vector<std::string>
            interpreters;        // fleet::Script::interpreters() names; a command using another one is refused
        int maxOutputKib = 1024; // output past this is not sent (the result says truncated)
    } scripts;

    DownloadsConfig downloads;

    NetbootConfig netboot; // the boot server role (NetbootConfig.h): off by default
    NearbyConfig nearby;   // packages from and for the machines nearby: off by default

    OsPackagesConfig osPackages;

    OsUpdatesConfig osUpdates;

    // The hypervisor's guest tools: with auto on, an agent in a VM whose tools are absent installs them. That is the
    // owner's yes to these few packages: they need no grant.
    struct GuestTools
    {
        bool autoInstall = false;
    } guestTools;

    // Virtual machines signed vm commands may create, start, stop, snapshot and delete through the hypervisors here
    // (the system agent: only through those reached over the network, since the others run per user). Off until the
    // owner turns it on; the agent only ever touches VMs it created.
    vm_hosts::VmSettings vms;
    std::map<std::string, build_pool::PoolSettings> pools; // vms.pools
    build_pool::GitHubApp gitHubApp;                       // vms.github: with a secret, never logged

    DesktopConfig desktop;

    TerminalConfig terminal;

    // What the agent writes in its own record besides what was done to this machine and by whom: this and worse.
    struct Log
    {
        std::string level = "error"; // error, warning or info

        bool keeps(std::string_view of) const { return rank(of) <= rank(level); }

        static bool valid(std::string_view l) { return l == "error" || l == "warning" || l == "info"; }

    private:
        static int rank(std::string_view l) { return l == "error" ? 0 : l == "warn" || l == "warning" ? 1 : 2; }
    } log;

    ManageConfig manage;

    FilesConfig files;

    RestartConfig restart;

    // Messages for the people here, from signed message commands.
    bool messagesEnabled = true;
    // Signed commands may lock and unlock local accounts here and say who administers. Off until the owner turns it on.
    bool accountsEnabled = false;
    // Commands of an automation account (Account::Kind::Automation) run here. Off until the owner turns it on; what
    // they may do has its own switches.
    std::string buildFolder; // automation.build_folder: where commands that no person approved may put and get files
    bool automationEnabled = false;

    OwnUpdatesConfig ownUpdate;

    // Sending Wake-on-LAN packets to others on report.wake.network for signed wake commands. Off until the owner turns
    // it on.
    bool wakeSend = false;

    CollectConfig collect;

    std::string enrollCode; // joins the fleet with it when it has not yet, then takes it out of the file
    std::string platform;   // default: current platform id
    int keepPackages = 3;   // package cache size (offline rollback)
    // Going back to the version installed just before needs no downgrade_allowed on it while the current version was
    // installed less than this long ago (and its release did not say --no-undo). 0 turns that exemption off.
    int undoWindowHours = UndoRule::kHours;
    int checkIntervalMinutes = 240; // +- jitterPercent
    int jitterPercent = 10;
    int startupDelayMs = 3000;
    MaintenanceWindow maintenanceWindow; // automatic installs only start inside it (manual ones always run)
    // The admin's install slot ("Sundays at 03:00"): used instead of the maintenance window. The publisher's schedule
    // in the policy is a floor beneath it, and a time the user picks wins over it. See ReleaseDesk::gate for the
    // order.
    InstallSchedule installSchedule;
    std::string installMode = "auto"; // auto | ask | download-only (per product: ProductConfig::installMode)
    bool deferOnMetered = true;       // no automatic downloads on metered connections
    std::int64_t maxBytesPerSec = 0;  // download bandwidth cap, 0 = unlimited
    std::optional<ProxySpec> proxy;   // explicit proxy; default: the system proxy configuration
    bool noProxy = false;             // "none": straight there, whatever the system says
    std::string ipcName;              // default: paths::ipcSocketName(scope)
    uds::SystemContext system = uds::SystemContext::host(); // sandboxed in tests
    bool allowForeignTarget = false;                        // tests only
    // Self-update hand-off (see updraft/swap/Swap.h). Empty commands = the defaults for this OS and scope.
    std::string swapHelper; // default: updraft-swap next to the running executable
    std::vector<std::string> selfRestartCommand;
    std::vector<std::string> selfStopCommand;
    std::int64_t selfAgentPid = 0; // tests: the pid the helper waits for (0 = this process, -1 = none)

    std::string file;   // where it was read from, set by the host; "" = not from a file
    std::string own;    // agent.json itself, before the fleet's settings (CentralSettings); "" = not from a file
    std::string undone; // the last change of that file was taken back: why. Set by the host

    static std::optional<AgentConfig> fromJson(std::string_view json, std::string* error = nullptr);
};

} // namespace updraft::agent
