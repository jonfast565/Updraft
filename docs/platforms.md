# What works on which system

What Updraft can do today on each system. The tables say what is built in; many things are off until a machine's owner turns them on ([agent-settings.md](agent-settings.md)).
There are two kinds of program: the **agent**, for current systems, and small **clients for old systems** ([old-systems.md](old-systems.md)). Each has its own tables.

| Word | Means |
|---|---|
| Yes | it is there |
| Part | it is there with limits: the number leads to a note below the table |
| Untried | it is written, but nobody has run it on that system |
| No | it isn't there, or the system has no such thing |

"Yes" doesn't mean tried on every version and processor: the next two tables say where each program has run. The guides say more, and [not-tried.md](not-tried.md) has a list.

## Systems

**The agent**

| System | Versions | Processors | Tried |
|---|---|---|---|
| macOS | current | Apple silicon; Intel can be built, but there is no release | on Apple silicon |
| Windows | 10 and later on x64, 11 on ARM | x64, arm64 | on Windows 11 ARM; the x64 release never ran |
| Linux | made for Debian 13 and later | x64, arm64 | in virtual machines and containers, mostly arm64 |
| Haiku | R1/beta6 | x86_64 | in an emulator ([haiku.md](haiku.md#tried)) |

**The clients for old systems**

| Short name | Versions | Installer | Tried |
|---|---|---|---|
| NT | Windows NT 3.1 to 4, 2000, XP, Vista, 7, 8, 8.1 | `.exe`; `.msi` from 2000 on | **never run**: read each "Yes" in its column as "Untried" |
| 95 | Windows 95, 98, Me | the same `.exe` | Windows 95; not 98 and Me |
| 3.1 | Windows 3.1 and 3.11 | a 16-bit `.exe` | 3.1 in an emulator; not 3.11 |
| Mac OS X | 10.9 and later on Intel; 10.4 to 10.8 on PowerPC and Intel | `.pkg` | the first under Rosetta on a new Mac; the second is **not built yet** |
| Classic Mac | System 6.0.4 to Mac OS 8.1 on 68K, Mac OS 7.1.2 to 9 on PowerPC | Updraft Installer (`.bin`), one for each processor | both on Mac OS 9.2 only |
| RISC OS | 5, on ARM with VFPv3 (Raspberry Pi 2 and later) | `.zip` with `!Updraft`, to drag into place | 5.30 in an emulator |

They have the client and its window; on the classic Mac and RISC OS both are one application. There is no console, packager, fleet server or `updraftctl` for them.

## Programs

| Program | macOS | Windows | Linux | Haiku |
|---|---|---|---|---|
| Agent `updraftd` | Yes | Yes | Yes | Yes |
| Agent's window | Yes | Yes | Yes | Yes |
| Fleet console | Yes | Yes | Yes | No (1) |
| Packager, script editor in the console | Yes | Yes | Yes | No (1) |
| Packager, script editor as programs of their own | Part (2) | Yes | Part (2) | No (1) |
| Fleet server | Yes | Yes | Yes | Untried |
| Set up a fleet from the console | Yes | No (3) | Yes | No |
| `updraftctl` | Yes | Yes | Yes | Yes |
| Setup wizard for `.upkg` files | Yes | Yes | Yes | Yes |
| Installer | `.dmg` | `.msi` | one program, or `.deb` (4) | none (5) |

(1) The documented build leaves the console out, and with it the packager and the script editor. (2) They can be built, but aren't in the release. (3) The server has [an installer of its own](windows.md), which runs it as a service. (4) The `.deb` holds the agent alone. There is no `.rpm` of it. (5) [Built on the computer itself](haiku.md#install).

## Updating software

**The agent**

| | macOS | Windows | Linux | Haiku |
|---|---|---|---|---|
| From GitHub, a web server (https) or a folder | Yes | Yes | Yes | Yes |
| From gopher, or http from another computer | No | No | No | No |
| From [a machine nearby](nearby.md) | Yes | Yes | Yes | Untried |
| Only the changed parts (delta), and going on with a broken download | Yes | Yes | Yes | Yes (6) |
| Wait on a metered line | Yes | Yes | Part (1) | No |
| Updraft packages (`.upkg`) | Yes | Yes | Yes | Yes |
| `.msi`, Inno Setup | No | Yes | No | No |
| `.pkg`, `.dmg` | Yes | No | No | No |
| Other vendors' installers and scripts (NSIS, Qt, custom) | Yes | Yes | Untried | Untried |
| Check of the vendor's own signature | Yes | Yes | No (2) | No (2) |
| Going back to the version before | Yes (3) | Yes (3) | Yes (3) | Yes (3) |
| Health check, then back by itself | Yes | Yes | Yes | Yes |
| Ask first, pause, skip, maintenance window, schedule | Yes | Yes | Yes | Yes |
| The agent [updates itself](self-update.md) | Yes (4) | Yes | Yes | Yes (6) |
| Leave files of system packages alone | No | No | Yes (5) | Yes |

(1) Where the build has sd-bus. (2) An installer that names a signer is refused there. (3) Updraft packages always; a [vendor's installer](external-installers.md) only if it names a way to uninstall. An app from a `.dmg` names none. (4) Not tried for an agent that runs as root with System Integrity Protection on. (5) With `dpkg` or `rpm`. (6) The same code as elsewhere; no guide says that it was tried on Haiku.

**The clients for old systems**

| | NT | 95 | 3.1 | Mac OS X | Classic Mac | RISC OS |
|---|---|---|---|---|---|---|
| From https | Yes | Untried | Untried | Yes | Untried | Yes |
| From http and gopher | Yes | Yes | Yes | Yes | Yes | Part (1) |
| From a folder, CD or file server | Yes | Yes | No | Yes | Yes | Untried |
| From GitHub's API or a machine nearby, delta | No | No | No | No | No | No |
| Updraft packages (`.upkg`) | Yes | Yes | Part (2) | Yes | Yes | Yes |
| Vendors' files | `.exe`, `.msi`, `.bat`, `.cmd` (3) | `.exe`, `.msi`, `.bat` (3) | 16-bit `.exe`, `.bat` | `.pkg`, `.sit`, `.dmg`, scripts | `.sit`, `.bin`, `.applescript` (4) | none |
| Check of the vendor's own signature | Part (5) | Part (5) | No | Yes (5) | No | No |
| Going back, within `undo_window_hours` | Yes | Yes | Yes | Yes | Yes | Yes |
| Health check, then back by itself | Yes | Yes | Yes | Yes | Part (6) | No |
| Ask first, pause, skip, maintenance window, schedule | Yes | Yes | Yes | Yes | Yes | Yes |
| The client updates itself | Yes | Yes | Yes | Yes | Yes | Yes |
| Leave files of system packages alone | No | No | No | No | No | Yes (7) |
| Looks for updates | every hour (8) | every hour while open | every hour while open | every hour | every hour while open | every hour while open |
| Hears from its fleet server within seconds | Yes (8) | Yes (9) | Yes (9) | Yes | Yes (9) | Yes (9) |

(1) Gopher is untried there. (2) No registry. (3) `.msi` needs Windows Installer on the computer, and is untried on all of them. (4) A `.bin` runs only with somebody there, and is never recorded as installed. System 6 takes packages and `.sit` only. (5) `.msi` only from Windows 2000 on. On Mac OS X: `.pkg` from 10.7, apps from 10.9.5. Where it can't be checked, an installer that names a signer is refused. (6) Only an AppleScript can be the check, so System 6 has none. (7) Those of PackMan. (8) With its service; without one, while its window is open. (9) While it is open; a slow processor [asks less often](live.md#old-systems).

## System packages and the system's own updates

Only the agent has these: [packages.md](packages.md). A client for an old system has none of it.

| Manager | System | Install, remove, update | Hold a version | Show what else a removal takes |
|---|---|---|---|---|
| apt | Linux | Yes | Yes | Yes |
| dnf | Linux | Yes | Yes (1) | Yes |
| zypper | Linux | Yes | Yes | Yes |
| yum | Linux | Yes | No | Yes |
| Homebrew | macOS | Yes (2) | No | No |
| winget | Windows | Yes | No | No |
| pkgman | Haiku | Yes (2) | No | Yes |

(1) With its `versionlock` plugin. (2) The newest version only. Homebrew never runs as root.

| The operating system's own updates | macOS | Windows | Linux | Haiku |
|---|---|---|---|---|
| Install what waits | Untried (1) | Untried | Yes | Untried |
| Hold one back, or force it | No | Untried | No | No |

(1) Not a new version of macOS itself.

## In a fleet

**The agent**

| | macOS | Windows | Linux | Haiku |
|---|---|---|---|---|
| Join, report its state, take settings | Yes | Yes | Yes | Yes |
| [Find the server](finding-servers.md): with only a code, and when it has moved | Yes | Untried | Yes | Untried |
| Hear of changes at once ([live channel](live.md)) | Yes | Yes | Yes | Yes |
| Telemetry, list of software | Yes | Yes | Yes | Yes |
| Computer details (maker, serial number, addresses, ...) | Yes | Yes | Part (1) | Part (1) |
| Disks | Yes | Yes | Yes (2) | Part (2) |
| Security facts (encryption, firewall, updates, ...) | Part (3) | Yes | Yes | Part (3) |
| List of local accounts | Yes | Yes | Yes | No |
| Compliance rules | Yes (4) | Yes (4) | Yes (4) | Yes (4) |
| Software from the catalogue, assigned software | Yes | Yes | Yes | Yes |
| Self-service: health, ending own programs, asking for help | Yes | Yes | Yes | Yes |
| Self-service: restart services | Yes | Yes | Yes (5) | No |
| Self-service: administrator for a time | Untried | Untried | Yes | No |

(1) Linux tells the serial number only to root. Haiku has no maker, model, serial number or processor. (2) Health on Linux comes from `smartctl`. Haiku reports volumes, not health. (3) macOS can't say whether Secure Boot is on or a restart waits. Haiku reports only its last start. (4) The server judges by what a machine reports. What it doesn't report is unknown, never a pass. (5) With systemd.

**The clients for old systems**

| | NT | 95 | 3.1 | Mac OS X | Classic Mac | RISC OS |
|---|---|---|---|---|---|---|
| Join, report its state | Yes | Yes | Untried | Yes | Yes | Yes |
| [Find the server](finding-servers.md): with only a code, and when it has moved | Untried | Yes | Untried | Untried | Yes | Untried |
| Take settings | Part (1) | Part (1) | Part (1) | Part (1) | Part (1) | Part (1) |
| Hear of changes at once | No | No | No | No | No | No |
| Telemetry: versions of client and system only | Yes | Yes | Yes | Yes | Yes | Yes |
| List of software | Yes | Yes | Yes | Yes | Yes | Yes |
| Computer details (2) | Part | Part | Part | Part | Part | Part |
| Disks, without their health | Yes | Yes | Yes | Yes | Part (3) | Yes |
| Security facts, local accounts | No | No | No | No | No | No |
| Software from the catalogue, assigned software | Yes | Yes | Yes | Yes | Yes | Yes |
| Self-service: health, asking for help | Yes | Yes | Yes | Yes | Yes | Yes |
| Self-service: ending programs | Yes | Yes | Part (4) | Yes | Part (4) | Part (4) |
| Self-service: restart services | Yes | No | No | No | No | No |
| Self-service: administrator for a time | No | No | No | No | No | No |

(1) Those that mean something there. The console shows the others as not possible. (2) Name and system everywhere. Also the processor on NT, from 98 on and on Mac OS X; who is signed in on 95 to Me and Mac OS X; maker and model on Mac OS X; maker and owner's name on Mac OS 9. No serial number, no addresses. (3) Volumes over 2 GB are left out. (4) They can be asked to end, not forced; 3.1 lists those with a window. System 6 has nothing to end.

## Commands from the fleet

Every action a person can approve ([commands.md](commands.md)), by its name in `updraftctl fleet push --action`. Most need a switch of the machine's owner.

**The agent**

| Action | macOS | Windows | Linux | Haiku |
|---|---|---|---|---|
| `check-now`, `pause`, `resume`, `install`, `rollback`, `uninstall` | Yes | Yes | Yes | Yes |
| `run-script`, `job` (stop, pause or resume work) | Yes | Yes | Yes | Yes |
| `message`, `fetch` (download a file), [`collect`](collect.md) (bring back files) | Yes | Yes | Yes | Yes |
| `packages` | Yes | Yes | Part (1) | Yes |
| [`restart`](restarts.md) (2) | Yes | Yes | Yes | Yes |
| [`wake`](wake.md) others on its network | Yes (3) | Yes (3) | Yes (3) | Yes (3) |
| [`local-account`](local-accounts.md): lock, make administrator | Yes | Yes | Yes | No |
| [`desktop`](desktop.md): see and control the screen; `macro` | Yes (4) | Yes | Part (5) | Yes |
| [`terminal`](terminal.md) | Yes | Part (6) | Yes | Yes |
| [`files`, `file-job`](files.md): look around, send, get, change | Yes | Yes | Yes | Untried |
| [`manage`](manage.md): services, processes, log | Yes | Yes | Part (7) | No |
| `vm` | Yes | Untried (8) | Yes | No |
| `netboot` | Yes | No | Yes | No |

(1) Where there is a manager from the table above. (2) Needs an agent for the whole computer. (3) Not tried with a computer that really slept. (4) From macOS 12.3 on, once the system's permissions are given. (5) X11, and Wayland with GNOME or KDE. Not sway and others built on wlroots. (6) Windows 10 from version 1809. (7) With systemd. (8) See [virtual machines](#virtual-machines-and-network-boot) below.

**The clients for old systems** take commands [within seconds](live.md#old-systems), and only while they run.

| Action | NT | 95 | 3.1 | Mac OS X | Classic Mac | RISC OS |
|---|---|---|---|---|---|---|
| `check-now`, `pause`, `resume`, `install`, `rollback`, `uninstall`, `message`, `collect` | Yes | Yes | Yes | Yes | Yes | Yes (4) |
| `run-script`, `job` (scheduled scripts only) | Yes | Yes | Yes | Yes | Part (1) | No |
| [`files`, `file-job`](old-systems.md#files) | Untried | Yes | Untried | Yes | Yes | Yes |
| `desktop`: see the screen | Untried | Yes | Yes | Part (5) | Yes (2) | No |
| `desktop`: control it | Untried | Yes | Part (3) | Untried | Yes (2) | No |
| [`restart`](restarts.md#old-systems) | Untried | Yes | Yes | Untried | Yes | Yes |
| All others | No | No | No | No | No | No |

(1) AppleScript, so not on System 6. (2) Tried on 9.2. A 68000 with 8 MHz is too slow for it. (3) Needs `updinput.exe` beside the client. Not tried on a real computer. (4) `collect` is untried there. (5) Tried on a new Mac only, [with its helper](old-systems.md#the-screen-of-an-old-mac-os-x).

A screen is shared only while somebody is signed in there: [more](old-systems.md#seeing-and-controlling-the-screen).

**Languages of scripts** ([more](fleet-console.md#script-languages)); each must be installed there and allowed by the owner:

| Language | Agent | Old systems |
|---|---|---|
| sh, bash, zsh | macOS, Linux, Haiku | Mac OS X |
| PowerShell 7, Python 3, Node.js | macOS, Windows, Linux, Haiku | none |
| Perl, Ruby | macOS, Linux, Haiku | none |
| Windows PowerShell | Windows | none |
| Batch (cmd) | Windows | NT, 95, 3.1 |
| AppleScript | macOS | Mac OS X, Mac OS 7 to 9 |

## Sharing the screen

Seeing, controlling and macros are in the table of commands. The [rest](desktop.md), for the agent only:

| | macOS | Windows | Linux | Haiku |
|---|---|---|---|---|
| With nobody there, and at the sign-in screen | Untried | Yes | Yes | No (1) |
| Hold the mouse and keyboard of the person there | Untried | Untried | Part (2) | No |
| [Sound](desktop.md#sound) both ways, and the machine's microphone | Untried (3) | Untried | Untried (3) | No |

(1) Haiku has no sign-in screen: turning `desktop.ask` off is enough. (2) X11 only. (3) macOS 13 or later; Linux with PulseAudio or PipeWire.

## Settings of the operating system

An agent keeps them as the fleet set them: [system-settings.md](system-settings.md).

| | macOS | Windows | Linux | Haiku |
|---|---|---|---|---|
| `system.firewall` | Yes | Yes | Yes (1) | No |
| `system.screen_lock` | No | Yes | Part (2) | No |
| `system.updates` | Yes | Yes | Yes (3) | No |
| `system.services` | Yes | Yes | Part (4) | No |
| `system.files` | Yes | Yes | Yes | Yes |
| `system.registry` | No | Yes | No | No |
| `system.preferences` | Yes | No | No | No |

(1) ufw or firewalld. (2) GNOME and KDE. (3) unattended-upgrades or dnf-automatic. (4) With systemd.

Of the clients for old systems, NT keeps files, the registry and services, 95 files and the registry, Mac OS X files. The others keep none.

## Virtual machines and network boot

An agent makes and runs VMs with these ([vms.md](vms.md)). Haiku and the old systems have none.

| Host | On | Suspend | Snapshots | Pictures | From a disk image | State |
|---|---|---|---|---|---|---|
| VMware Fusion | macOS | Untried | Yes | Yes | Yes | tried |
| UTM | macOS | Untried | No | No | Yes | tried |
| Tart | macOS | No | No | No | No (1) | tried |
| VirtualBox | macOS, Linux, Windows | Yes | No | Yes | Yes | tried on Apple silicon only |
| QEMU | macOS, Linux | No | No | Yes | Yes | tried on a Mac |
| libvirt | Linux | Yes | Yes | Yes | Yes | tried without KVM |
| Hyper-V | Windows | Untried | No | No | Part (2) | **no VM made yet** |
| Proxmox VE | any agent but Haiku's, over the network | Yes | Yes | No | Yes | tried on ARM, in a VM |

(1) Tart copies a template. (2) `.vhdx` only. A Windows host makes no boot disks and no seed disks.

[Build pools](build-pool.md) are on Proxmox VE only, with VMs of Debian, Ubuntu or Windows. **Untried** with GitHub itself.

[Network boot](netboot.md) runs on macOS and Linux. It installs Ubuntu, Debian, the RHEL family, Proxmox VE and Windows 11. It was tried with virtual machines, not with a real computer.

## What a machine can't do

A machine tells the fleet itself which actions its system can't do, and why; nobody guesses it from its name. The console switches those off and shows the reason, and the server refuses such a command ([more](fleet-console.md#what-a-machine-cant-do)).
What a machine's owner has switched off is something else: the machine answers with that when it is asked.
