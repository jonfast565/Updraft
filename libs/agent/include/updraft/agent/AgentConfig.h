#pragma once
#include "updraft/live/Messages.h"
#include "updraft/agent/NearbyConfig.h"
#include "updraft/agent/NetbootConfig.h"
#include "updraft/agent/Export.h"
#include "updraft/agent/Schedule.h"
#include "updraft/base/AppPaths.h"
#include "updraft/fleet/CommandKeys.h"
#include "updraft/github/GitHubClient.h"
#include "updraft/uds/SystemContext.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft {
using Scope = base::AppPaths::Scope;
}

namespace updraft::agent {

struct UPDRAFT_AGENT_EXPORT ProductConfig {
    std::string name;
    RepoRef repo;                  // GitHub repository holding the releases
    std::string channel = "stable";
    std::string installDir;        // overrides the script's InstallDir when set
    std::string tagPrefix = "v";   // release tag = tagPrefix + version
    std::vector<std::string> healthCheck;   // program + args run after an install; non-zero exit triggers an automatic rollback
    int healthCheckTimeoutMs = 60000;
    // The updater's own package. The agent does not install it itself: it hands the verified package to `updraft-swap`
    // and exits. The helper installs it (journaled, not committed), restarts the agent, and commits once the new agent
    // has stayed up for `selfConfirmMs`; with no confirmation within `selfSwapTimeoutMs` it rolls everything back.
    // auto: install as soon as the policy says (default); ask: download and verify, then wait for the user to approve
    // (the tray shows what is new); download-only: the same without notifying anyone. "" = the agent's install_mode.
    std::string installMode;
    // When this product may be installed (overrides the agent's install_schedule): the admin's own slot.
    InstallSchedule installSchedule;
    bool self = false;
    // A package product: an OS package (os_packages) the signed policy's "packages" section versions, in place of a
    // repository's releases. Only name, channel, health_check and install_schedule apply to it.
    std::string package;
    int selfConfirmMs = 30000;
    int selfSwapTimeoutMs = 180000;
};

struct UPDRAFT_AGENT_EXPORT AgentConfig {
    std::string stateDir;                               // SQLite db, package cache, journal backups
    Scope scope = Scope::System;
    RepoRef policyRepo;                                 // repository holding channels.json (+ .sig)
    std::string policyPath = "channels.json";
    std::int64_t minPolicySerial = 0;     // older policies are refused, also on a machine that never had one
    std::string policyRef = "main";
    std::string publicKey;                              // base64 Ed25519 publisher key (trust anchor)
    // Who may sign fleet commands (command_keys: each operator's public key, label and actions) and which actions need two
    // of them (require_cosign). Set, it replaces publicKey for commands; publicKey still signs policies and manifests.
    // Only this file sets it: no command can.
    fleet::CommandKeys commandKeys;
    std::string machineId;                              // default: core machineId()
    std::vector<std::string> hostGroups;
    std::vector<ProductConfig> products;
    std::vector<ProductConfig> packageProducts;         // products with "package" (kept apart: their versions are not semver)
    GitHubConfig github;
    // Where policy and releases come from: GitHub (default) or any static host / folder (see ReleaseSource.h).
    struct Source {
        std::string kind = "github";               // github | https
        std::string url;                            // https: the base (https://..., or file:/// for a local mirror), normalized
        std::string authorization;                  // https: optional Authorization header value; a secret, never logged
    } source;
    // Fleet reports (off unless url is set): after each job, one small record (machine hash, product, version,
    // channel, outcome, error code) is POSTed to <url>. Queued while offline (at most 100, oldest dropped first).
    struct Report {
        std::string url;          // https (or http://localhost for tests), normalized; "" = no reports
        std::string token;        // sent as "Authorization: Bearer <token>"; a secret, never logged
        bool state = true;        // also send a snapshot of this machine (installed, downloaded and waiting, install time) when it changes
        bool telemetry = false;   // also send scalar facts (agent version/uptime, free disk, OS) for the fleet console's compliance rules
        bool posture = false;     // also send the machine's protection settings (disk encryption, firewall, ...); they show an attacker where to aim
        bool identify = false;    // with telemetry or posture: add the label and the host name (otherwise the machine stays a hashed id)
        bool commands = false;    // accept signed commands (check-now, pause, install, rollback) from the fleet server's reply
        bool live = false;        // with commands: keep a line open to the server, which says when a command waits (WakeLine)
        std::vector<live::Transport> liveTransports = live::Transports::all();   // what the line may use, best first
        bool installLogs = false; // stream each install's log (installer output, the agent's lines about it) to the server; it may name paths
        std::string wakeNetwork;  // report this machine's hardware addresses, and that it is on this network, so that it can be woken; "" = off
        std::string label;        // admin-chosen display name, sent only with identify
    } report;
    // Vendor installers (MSI, setup .exe, .pkg, Qt's installer...) run as this agent's user, often root or SYSTEM, so they are
    // off until the machine's owner turns them on and says which products may use them and where pinned downloads may come from.
    struct ExternalInstallers {
        bool enabled = false;
        std::vector<std::string> products;   // product names allowed to use a vendor installer
        std::vector<std::string> hosts;      // host names a pinned download (and every redirect) may use (lower case)
        std::vector<std::string> licenses;   // licence names the owner has accepted; an installer whose manifest names another one is refused
    } externalInstallers;
    // Scripts sent in signed run-script commands. They run arbitrary code as this agent's user, so they are off until the
    // machine's owner turns them on and names the interpreters; their output goes to the fleet server, which may hold host data.
    struct Scripts {
        bool enabled = false;
        std::vector<std::string> interpreters;   // fleet::Script::interpreters() names; a command using another one is refused
        int maxOutputKib = 1024;                 // output past this is not sent (the result says truncated)
        // Scripts sealed to this machine, their output sealed to who signed them. On: the machine's public keys go into its
        // reports. Required: a script the fleet server could read is refused.
        enum class Encryption { Off, On, Required } encryption = Encryption::Off;
    } scripts;
    // Files sent for in signed fetch commands (ISOs, disk images). Off until the owner turns it on and names the hosts; a
    // command only names the file, its hash and size, never where it goes.
    struct Downloads {
        bool enabled = false;
        std::string dir;                         // absolute; "" = <state_dir>/downloads
        std::vector<std::string> hosts;          // host names a fetch (and every redirect) may use (lower case, ASCII)
        int maxGib = 64;                         // a larger file is refused
    } downloads;
    NetbootConfig netboot;                              // the boot server role (NetbootConfig.h): off by default
    NearbyConfig nearby;                                // packages from and for the machines nearby: off by default
    // OS packages (apt, dnf, zypper, brew, winget) that signed packages commands and package products may install, as
    // this agent's user (root for the system package managers). Off until the owner turns it on and lists the names.
    struct UPDRAFT_AGENT_EXPORT OsPackages {   // exported itself: MSVC does not export a nested type with its class
        bool enabled = false;
        std::string manager = "auto";            // auto | apt | dnf | yum | zypper | brew | winget
        std::vector<std::string> allow;          // package names, or "*" for any; a command never widens it
        bool remove = false;                     // removing needs its own yes
        bool upgrade = false;                    // so does upgrading everything, which goes past `allow`
        int timeoutMinutes = 30;
        bool allows(const std::string &name) const;
    } osPackages;
    // The operating system's own updates (macOS' softwareupdate, Windows Update, a Linux package manager's upgrade), when a
    // signed command asks for them. It never restarts the machine; that is `restart`.
    struct OsUpdates {
        bool enabled = false;
        int timeoutMinutes = 120;
        bool hold = false;       // commands may keep Windows updates away: its own yes, it leaves the machine without fixes
        int maxHoldDays = 35;    // the longest one hold may last
    } osUpdates;
    // The hypervisor's guest tools: with auto on, an agent in a VM whose tools are absent installs them through
    // os_packages (which must allow them).
    struct GuestTools {
        bool autoInstall = false;
    } guestTools;
    // Virtual machines signed vm commands may create, start, stop, snapshot and delete through the hypervisors here (the
    // system agent: only through those reached over the network, since the others run per user). Off until the owner turns it on; the agent only ever touches VMs it created.
    struct Vms {
        bool enabled = false;
        std::vector<std::string> hypervisors;           // of fleet::Vms::hypervisors()
        std::string dir;                                // absolute; "" = <state_dir>/vms
        std::map<std::string, std::string> templates;   // name -> what to clone: a Fusion .vmx path, a UTM, Tart, libvirt or VirtualBox VM name, a Hyper-V .vhdx path, a Proxmox VM number
        struct Network {
            std::string fusion;                         // nat | hostonly | bridged | vmnetN
            std::string utm;                            // shared | host | bridged:<interface>
            std::string libvirt;                        // user | bridge:<interface>
            std::string hyperv;                         // a virtual switch's name
            std::string tart;                           // shared | host | bridged:<interface>
            std::string virtualbox;                     // nat | natnetwork:<name> | hostonly:<adapter> | hostonlynet:<name> | bridged:<interface>
            std::string proxmox;                        // <bridge> | <bridge>:<vlan tag>
            const std::string &on(const std::string &hypervisor) const;   // "" = this network is not there
        };
        std::map<std::string, Network> networks;        // owner names
        int maxVms = 8, maxMemoryMib = 8192, maxDiskGib = 128, maxCpus = 8;
        // Snapshots of one VM: how many (0 = none may be taken, gone back to or deleted), and the space they may take. A
        // VM's whole folder, snapshots included, must also stay within maxDiskGib when one is taken.
        int maxSnapshots = 3, maxSnapshotGib = 32;
        bool pictures = false;                          // signed collect commands may ask what a VM's screen shows
        std::string vmcli = "/Applications/VMware Fusion.app/Contents/Library/vmcli";
        std::string vmrun = "/Applications/VMware Fusion.app/Contents/Public/vmrun";
        std::string virsh = "/usr/bin/virsh", qemuImg = "/usr/bin/qemu-img";
        std::string powershell;                         // "" = Windows' own
        std::string tart = "/opt/homebrew/bin/tart";
        std::string vboxmanage;                         // "" = where VirtualBox's installer puts it
        // The Proxmox VE server the agent may use, another machine or not.
        struct Proxmox {
            std::string url;       // https://<host>:8006
            std::string node, storage;
            std::string pool;      // new VMs go in here, so the token needs rights on nothing else; "" = none
            std::string caFile;    // PEM: trust these certificates instead of the system's ("" = the system's)
            std::string token;     // user@realm!name=secret; a secret, never logged
        } proxmox;
    } vms;
    // Screen sharing, mouse and keyboard control, and macros, from signed desktop and macro commands. All off until the
    // owner turns them on, and nothing in a command can change these.
    struct Desktop {
        bool enabled = false;    // seeing the screen
        bool control = false;    // also moving the mouse and typing
        bool macros = false;     // playing macros
        bool ask = true;         // the person at the machine must allow each session and macro
        int maxMinutes = 60;     // the longest one session may last
        int maxFps = 60;
    } desktop;
    // A shell as the agent's own account, from signed terminal commands. Off until the owner turns it on, whatever else is on.
    struct Terminal {
        bool enabled = false;
        int maxMinutes = 60;     // the longest one session may last
        std::string shell;       // absolute path; "" = the account's login shell (Windows: PowerShell)
    } terminal;
    // Restarting this machine for a signed restart command (machine-wide agents only). When, and how long the person at it may
    // put it off, is the owner's alone; the command carries neither.
    struct Restart {
        static constexpr int kMaxDeferHours = 7 * 24;
        bool enabled = false;
        int deferHours = 8;            // 0 = it cannot be put off
        int warnMinutes = 10;          // how long the last warning stands
        MaintenanceWindow window;      // default: maintenance_window; without either, any time
    } restart;
    // Sending Wake-on-LAN packets to others on report.wake.network for signed wake commands. Off until the owner turns it on.
    bool wakeSend = false;
    // Files a signed collect command may ask for. It names an entry; which files that means is the owner's alone.
    struct Collect {
        static constexpr int kMostKib = 2900;                      // the server keeps 4 MiB of output per command, as base64
        bool enabled = false;
        std::map<std::string, std::vector<std::string>> entries;   // name -> absolute paths, * and ? in the file name
        int maxKib = 2048;                                         // compressed; longer logs are cut to their newest part
    } collect;
    std::string platform;                               // default: current platform id
    int keepPackages = 3;                               // package cache size (offline rollback)
    // Going back to the version installed just before needs no downgrade_allowed on it while the current version was
    // installed less than this long ago (and its release did not say --no-undo). 0 turns that exemption off.
    int undoWindowHours = 72;
    int checkIntervalMinutes = 240;                     // +- jitterPercent
    int jitterPercent = 10;
    int startupDelayMs = 3000;
    MaintenanceWindow maintenanceWindow;                // automatic installs only start inside it (manual ones always run)
    // The admin's install slot ("Sundays at 03:00"): used instead of the maintenance window. The publisher's schedule in the
    // policy is a floor beneath it, and a time the user picks wins over it. See AgentEngine::installGate for the order.
    InstallSchedule installSchedule;
    std::string installMode = "auto";                   // auto | ask | download-only (per product: ProductConfig::installMode)
    bool deferOnMetered = true;                         // no automatic downloads on metered connections
    std::int64_t maxBytesPerSec = 0;                          // download bandwidth cap, 0 = unlimited
    std::optional<ProxySpec> proxy;                     // explicit proxy; default: the system proxy configuration
    bool noProxy = false;                        // "none": straight there, whatever the system says
    std::string ipcName;                                // default: paths::ipcSocketName(scope)
    uds::SystemContext system = uds::SystemContext::host();   // sandboxed in tests
    bool allowForeignTarget = false;                    // tests only
    // Self-update hand-off (see updraft/swap/Swap.h). Empty commands = the defaults for this OS and scope.
    std::string swapHelper;                             // default: updraft-swap next to the running executable
    std::vector<std::string> selfRestartCommand;
    std::vector<std::string> selfStopCommand;
    std::int64_t selfAgentPid = 0;                            // tests: the pid the helper waits for (0 = this process, -1 = none)

    std::string file;                                   // where it was read from, set by the host; "" = not from a file

    static std::optional<AgentConfig> fromJson(std::string_view json, std::string *error = nullptr);
};

} // namespace updraft::agent
