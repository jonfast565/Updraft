#pragma once
#include "updraft/live/Messages.h"
#include "updraft/agent/NearbyConfig.h"
#include "updraft/agent/NetbootConfig.h"
#include "updraft/agent/Export.h"
#include "updraft/agent/Schedule.h"
#include "updraft/base/AppPaths.h"
#include "updraft/github/GitHubClient.h"
#include "updraft/model/SystemItems.h"
#include "updraft/model/UndoRule.h"
#include "updraft/uds/SystemContext.h"

#include <cstdint>
#include <optional>
#include <map>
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
    // repository's releases. Only name, channel, health_check and install_schedule apply to it. The catalogue has to grant it.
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
    std::string rootCertificate;                        // DER; the one thing a machine is set up to trust. Only this file sets it.
    std::string machineId;                              // default: core machineId()
    std::vector<std::string> hostGroups;
    std::vector<std::string> categories;                     // "role.kiosk": what the fleet sorts this machine by
    std::vector<std::string> audiences() const;              // both: a package may be for either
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
        bool state = true;        // also send a snapshot of this machine (installed, downloaded and waiting, install time) when it changes
        bool telemetry = false;   // also send scalar facts (agent version/uptime, free disk, OS) for the fleet console's compliance rules
        bool posture = false;     // also send the machine's protection settings (disk encryption, firewall, ...); they show an attacker where to aim
        bool disks = false;       // also send every local volume with its space, and the health of the disks (DiskReport); volumes have names
        bool accounts = false;    // also send the local accounts: names, who administers, who is locked, last sign-ins (AccountReport)
        bool identify = false;    // reports say the label and the host name (otherwise the machine stays a hashed id); on when a machine joins a fleet
        bool details = false;         // make, serial number, addresses, who is signed in (ComputerDetails); without a word of its own as identify
        bool commands = false;    // accept signed commands (check-now, pause, install, rollback) from the fleet server's reply
        bool live = false;        // with commands: keep a line open to the server, which says when a command waits (WakeLine)
        std::vector<live::Transport> liveTransports = live::Transports::all();   // what the line may use, best first
        bool installLogs = false; // stream each install's log (installer output, the agent's lines about it) to the server; it may name paths
        std::string wakeNetwork;  // report this machine's hardware addresses, and that it is on this network, so that it can be woken; "" = off
        std::string label;        // admin-chosen display name, sent only with identify
        bool software = false;    // which packages of the catalogue were chosen here, and which catalogue this machine has
        bool requests = false;    // people here may ask for a package: its id, their note and the hashed machine, never who
    } report;
    // Vendor installers (MSI, setup .exe, .pkg, Qt's installer...) run as this agent's user, often root or SYSTEM. Which products may use
    // one, from which hosts and with which licences is said by each package's grant (model/Catalog.h), signed by a person; without one
    // none runs, unless without_grant is on. `enabled` is the machine's own no to all of them.
    struct ExternalInstallers {
        bool enabled = true;
        bool withoutGrant = false;        // the products of these settings need none: the signed release and policy are enough
    } externalInstallers;
    // "Get software": the catalogue's packages, for whoever sits at this machine to choose from.
    struct Portal {
        bool enabled = true;
    } portal;
    // What whoever sits at this machine may see and do there without being its administrator (SelfService).
    struct SelfServe {
        bool health = true;       // its disks, memory and load, and which of the fleet's rules it fails; nothing of it is sent anywhere
        bool programs = true;     // their own ones; their window does it, with their own rights
        std::vector<std::string> services;                                       // may be restarted; none unless an administrator lists them
        static constexpr std::size_t kMostServices = 32;
        bool help = false;        // ask whoever looks after this computer: the note goes to the fleet server, which shows it to people there
        // Who may become an administrator of this computer without asking anybody, and for how many minutes at most. Works only with
        // accounts.enabled, and only for accounts of this computer.
        std::map<std::string, int> admin;
        static constexpr std::size_t kMostAdmins = 32;
        bool any() const { return health || programs || help || !services.empty() || !admin.empty(); }
    } selfService;
    SystemItems systemItems;                    // how the operating system is to be (SystemKeeper)
    // Scripts sent in signed run-script commands. They run arbitrary code as this agent's user, so they are off until the
    // machine's owner turns them on and names the interpreters; their output goes to the fleet server, which may hold host data.
    struct Scripts {
        bool enabled = false;
        std::vector<std::string> interpreters;   // fleet::Script::interpreters() names; a command using another one is refused
        int maxOutputKib = 1024;                 // output past this is not sent (the result says truncated)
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
    // OS packages (apt, dnf, zypper, brew, winget, pkgman), installed as this agent's user (root for the system package managers). Only those
    // the catalogue has a grant for.
    struct OsPackages {
        bool enabled = true;
        std::string manager = "auto";            // auto | apt | dnf | yum | zypper | brew | winget | pkgman
        bool remove = true;
        bool upgrade = false;                    // upgrading everything needs its own yes: it goes past the grants
        int timeoutMinutes = 30;
    } osPackages;
    // The operating system's own updates (macOS' softwareupdate, Windows Update, a Linux package manager's upgrade), when a
    // signed command asks for them. It never restarts the machine; that is `restart`.
    struct OsUpdates {
        bool enabled = false;
        int timeoutMinutes = 120;
        bool hold = false;       // commands may keep Windows updates away: its own yes, it leaves the machine without fixes
        int maxHoldDays = 35;    // the longest one hold may last
    } osUpdates;
    // The hypervisor's guest tools: with auto on, an agent in a VM whose tools are absent installs them. That is the owner's yes to these
    // few packages: they need no grant.
    struct GuestTools {
        bool autoInstall = false;
    } guestTools;
    // Virtual machines signed vm commands may create, start, stop, snapshot and delete through the hypervisors here (the
    // system agent: only through those reached over the network, since the others run per user). Off until the owner turns it on; the agent only ever touches VMs it created.
    struct Vms {
        bool enabled = false;
        std::vector<std::string> hypervisors;           // of fleet::Vms::hypervisors()
        std::string dir;                                // absolute; "" = <state_dir>/vms
        std::map<std::string, std::string> templates;   // name -> what to clone: a Fusion .vmx path, a UTM, Tart, libvirt or VirtualBox VM name, a Hyper-V .vhdx path, a Proxmox VM number, the folder of a QEMU VM the agent made
        struct Image {                                  // a disk image to start new VMs from
            std::string file, format;                   // absolute path; of DiskImage::knownFormat
            std::string seed;                           // a cloud-init file for the new VM's first start; "" = none
            std::string proxmox;                        // the image as a volume of the Proxmox server, <storage>:import/<file>
        };
        std::map<std::string, Image> images;            // owner names
        struct Network {
            std::string fusion;                         // nat | hostonly | bridged | vmnetN
            std::string utm;                            // shared | host | bridged:<interface>
            std::string libvirt;                        // user | bridge:<interface>
            std::string hyperv;                         // a virtual switch's name
            std::string tart;                           // shared | host | bridged:<interface>
            std::string virtualbox;                     // nat | natnetwork:<name> | hostonly:<adapter> | hostonlynet:<name> | bridged:<interface>
            std::string proxmox;                        // <bridge> | <bridge>:<vlan tag>
            std::string qemu = {};                      // user
            const std::string &on(const std::string &hypervisor) const;   // "" = this network is not there
        };
        std::map<std::string, Network> networks;        // owner names
        int maxVms = 8, maxMemoryMib = 8192, maxDiskGib = 128, maxCpus = 8;
        // Snapshots of one VM: how many (0 = none may be taken, gone back to or deleted), and the space they may take. A
        // VM's whole folder, snapshots included, must also stay within maxDiskGib when one is taken.
        int maxSnapshots = 3, maxSnapshotGib = 32;
        // Signed vm commands may copy any VM the agent can see, with all the data in it, and start the copy. The original is only read.
        bool copyAny = false;
        bool pictures = false;                          // signed collect commands may ask what a VM's screen shows
        std::string vmcli = "/Applications/VMware Fusion.app/Contents/Library/vmcli";
        std::string vmrun = "/Applications/VMware Fusion.app/Contents/Public/vmrun";
        std::string virsh = "/usr/bin/virsh", qemuImg;   // qemuImg: "" = DiskImage::defaultTool()
        std::string powershell;                         // "" = Windows' own
        std::string tart = "/opt/homebrew/bin/tart";
        std::string qemu;                               // the folder of the qemu-system programs; "" = QemuHost::defaultFolder()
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
        bool unattended = false; // a machine-wide agent: also at the sign-in screen, a locked screen and the system's own prompts, and nobody is asked
        bool holdInput = true;   // while somebody controls it, the machine's own mouse and keyboard do nothing, where the system lets us
    } desktop;
    // A shell as the agent's own account, from signed terminal commands. Off until the owner turns it on, whatever else is on.
    struct Terminal {
        bool enabled = false;
        int maxMinutes = 60;     // the longest one session may last
        std::string shell;       // absolute path; "" = the account's login shell (Windows: PowerShell)
    } terminal;
    // What the agent writes in its own record besides what was done to this machine and by whom: this and worse.
    struct Log {
        std::string level = "error";   // error, warning or info
        bool keeps(std::string_view of) const { return rank(of) <= rank(level); }
        static bool valid(std::string_view l) { return l == "error" || l == "warning" || l == "info"; }
    private:
        static int rank(std::string_view l) { return l == "error" ? 0 : l == "warn" || l == "warning" ? 1 : 2; }
    } log;
    // This machine's services, processes and log for the console, from signed manage commands. Off until the owner turns it on.
    struct Manage {
        bool enabled = false;
        bool control = false;    // also start, stop and end them, not only look
        int maxMinutes = 60;
    } manage;
    // Restarting this machine for a signed restart command (machine-wide agents only). When, and how long the person at it may
    // put it off, is the owner's alone; the command carries neither.
    struct Restart {
        static constexpr int kMaxDeferHours = 7 * 24;
        bool enabled = false;
        int deferHours = 8;            // 0 = it cannot be put off
        int warnMinutes = 10;          // how long the last warning stands
        MaintenanceWindow window;      // default: maintenance_window; without either, any time
    } restart;
    // Messages for the people here, from signed message commands.
    bool messagesEnabled = true;
    // Signed commands may lock and unlock local accounts here and say who administers. Off until the owner turns it on.
    bool accountsEnabled = false;
    // Commands of an automation account (Account::Kind::Automation) run here. Off until the owner turns it on; what they may do has its own switches.
    bool automationEnabled = false;
    // The agent's own updates, from the package `updraft` a person granted (OwnUpdate).
    struct OwnUpdates {
        bool enabled = true;
        std::string dir;               // tests: where it is installed; "" = where the running program is
        int confirmMs = 30000;         // how long a new version stays up before it counts as working
        int timeoutMs = 180000;        // how long the helper waits for that before it puts the old version back
    } ownUpdate;
    // Sending Wake-on-LAN packets to others on report.wake.network for signed wake commands. Off until the owner turns it on.
    bool wakeSend = false;
    // Files a signed collect command may ask for. It names an entry; which files that means is the owner's alone.
    struct Collect {
        static constexpr int kMostKib = 2900;                      // the server keeps 4 MiB of output per command, as base64
        bool enabled = false;
        std::map<std::string, std::vector<std::string>> entries;   // name -> absolute paths, * and ? in the file name
        int maxKib = 2048;                                         // compressed; longer logs are cut to their newest part
    } collect;
    std::string enrolCode;                              // joins the fleet with it when it has not yet, then takes it out of the file
    std::string platform;                               // default: current platform id
    int keepPackages = 3;                               // package cache size (offline rollback)
    // Going back to the version installed just before needs no downgrade_allowed on it while the current version was
    // installed less than this long ago (and its release did not say --no-undo). 0 turns that exemption off.
    int undoWindowHours = UndoRule::kHours;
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
    std::string own;                                    // agent.json itself, before the fleet's settings (CentralSettings); "" = not from a file
    std::string undone;                                 // the last change of that file was taken back: why. Set by the host

    static std::optional<AgentConfig> fromJson(std::string_view json, std::string *error = nullptr);
};

} // namespace updraft::agent
