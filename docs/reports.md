# What leaves a machine

Without a fleet server in its settings, a machine reports nothing. With one, each kind of report has a switch under `"report"` in the [agent's settings](agent-settings.md). The machine's owner decides, and can lock it against the fleet.

| Switch | From the start | Sends |
|---|---|---|
| `url` | none | the fleet server. Without it nothing is sent |
| [`state`](#state) | on | which versions are installed and waiting |
| [`identify`](#names) | off; **on for a machine that joins with a code** | the computer's name and its label |
| [`details`](#details) | as `identify` | model, serial number, addresses, who is signed in |
| [`telemetry`](#telemetry) | off | load, memory, disk space, system version |
| [`posture`](#security-posture) | off | encryption, firewall and other protection |
| [`disks`](#disks) | off | volumes, disks and their health |
| [`accounts`](#local-accounts) | off | the local accounts |
| [`software`](#software), [`requests`](#software) | off | what was chosen from the catalogue, and what people ask for |
| [`install_logs`](#install-logs) | off | the log of each install |
| `commands` | off | takes [approved commands](commands.md), and sends their results |
| `live` | off | keeps a line open, so that commands arrive at once: [live.md](live.md). It shows the server when the machine is on. A list such as `["sse", "poll"]` names the ways it may use. The clients for old systems [ask every few seconds](live.md#old-systems) instead, and there it is on with `commands` unless set to false |
| `wake` | off | the hardware addresses of its network cards: [wake.md](wake.md) |

With [`files.enabled`](files.md) the list of its operations with files goes along, encrypted for whoever may see it. The server itself sees only how many there are and how far they are.

Results of scripts, terminals, screens, files and collected files have switches of their own; their guides say what they send.

## Always, for a machine that joined

A machine proves with a key of its own who sent each report ([central-control.md](central-control.md#machines)). At each check it says, without a switch:

- **Its number:** a hash with the root's key. It is not the system's own number, and can't be compared between fleets.
- **Which settings it runs with** (`settings_seen`): their numbers, its `locks`, and the names of settings it couldn't use, with the reason. Otherwise the console would show settings that aren't in force.
- **What its system can't do** (`lacks`): names of actions such as `terminal`, each with one of five reasons, so that nobody is offered them.
- **Which policy and catalogue it has** (`updates_seen`), when it gets its updates from that server.

While `system.apply` isn't `off`: names, states and reasons of the [operating system's settings](system-settings.md), never values, paths or texts.

When its server doesn't answer, the machine asks on its own network where it is ([finding-servers.md](finding-servers.md)). That question is random bytes to everybody but the fleet's own servers, and names no machine. `report.find` turns it off.

## After each job

After an install, update or rollback: product, versions, channel, platform, agent version, whether it was automatic, how it ended, the time, and a code for an error (`resolve`, `download`, `verify`, `preflight`, `install`, `health`, `cancelled`).
No paths, names, addresses or error texts.

## State

When something changes, and at least once a day: for each product what is installed, what is downloaded and waits, why and until when, whether a vendor's installer put it there, the install mode, and the machine's groups.

With it goes `trust`: which root the machine believes, and which trust file it has. A revoked account is gone only once every machine has the new file, so the fleet needs to see that.

## Names

`identify` adds the computer's name and `label`. Without it, people see the machine's number and its groups. It is on for a machine that joins with a code, so that the console shows names; `false` switches it off.

## Details

The computer's name, maker, model, serial number, processor, system version, IPv4 and MAC addresses, and the account of who is signed in. The server also keeps the address that the last report came from.
The console shows it on the machine's **Summary**, and the search finds it.

- Without a word of its own, `details` follows `identify`. With `false` the server forgets what it had.
- The agent's window shows the same under **This computer**, whether it is sent or not.
- What a system doesn't say is left out: Linux tells the serial number only to root, Haiku tells no maker, model or serial number.

## Telemetry

At most once an hour, and at most once per check. The console draws charts of it, and [compliance rules](rule-language.md) can ask for it. A fact that wasn't reported is *unknown*, never a pass.

| Facts | |
|---|---|
| Agent | version, how long it runs, check interval, waiting reports |
| `cpu.percent`, `memory.*_gb`, `disk.*_gb` | [load, memory and the agent's own volume](fleet-console.md#load-charts) |
| System | name and kernel version |
| `agent.fell` | [old systems](old-systems.md#when-nobody-is-there) only: why the client had to be opened again: the kind of error, never a text or a path |
| `machine.hypervisor`, `machine.guest_tools` | which one it runs under, and whether its guest tools run |
| `os.package_manager`, `package.<name>.version` or `.state` | the system packages the catalogue allows. Rules can check them against [known vulnerabilities](vulnerabilities.md) |
| `collect.lists` | the names of [lists of files](collect.md) that may be fetched, with `collect` on |

A VM host also sends, with `vms` on:

| Facts | |
|---|---|
| `vms.count`, `vm.<name>` | up to 16 VMs that commands made there, and what was last done to each. Never a path |
| `vmsnaps.<name>`, `vmsnap.<name>.<snapshot>` | how many snapshots, and time and size of up to 12. Those made by hand are only counted |
| `vms.on.<hypervisor>`, `vms.networks`, `vms.templates`, `vms.images` | the names the owner gave them, not what is behind them |
| `vms.permanent`, `vms.adopting` | which of them are permanent; that `vms.manage_others` is on |
| `vms.page.proxmox`, `vmpage.<name>` | only with `vms.proxmox.page` set: that address, and the VMs' numbers there |
| `vms.others.<hypervisor>` | with `vms.copy_any` or `vms.manage_others`: names of up to 32 other VMs of the host |
| `vmpool.<name>` | for each [build pool](build-pool.md): how many VMs wait, work, were done and failed, and a word for why it stands still. No job, no repository, no organization |
| `vms.pools_stopped`, `vms.pool_runner_days` | how many pools stopped after failures; days until GitHub gives the runner in the template no more jobs |

## Security posture

It is not part of `telemetry`, because these facts show an attacker where to aim. The agent reads them at the start and then at most every 6 hours. It only looks: it never changes a setting or asks for a password.

| Fact | macOS | Linux | Windows |
|---|---|---|---|
| `security.disk_encryption` | FileVault | LUKS under everything `/` is stored on | BitLocker on the system drive (needs the system agent) |
| `security.firewall` | the application firewall | firewalld or ufw, else the nft rules (needs root) | on for all three profiles |
| `security.secure_boot` | unknown | the EFI variable | the registry |
| `security.sip`, `security.gatekeeper` | System Integrity Protection, Gatekeeper | | |
| `os.reboot_pending` | unknown | `reboot-required` or `needs-restarting` | the marks in the registry |
| `os.updates_pending` | a count from its last check | from apt or dnf | from Windows Update's last check |
| `os.updates_waiting` | | | up to 10 KB numbers |
| `os.updates_held`, `os.updates_on_hold` | | | what this agent holds back, and whether anybody does |
| `os.last_boot` | yes | yes | yes |

- **On** means fully on: a disk that is still being encrypted is `off`.
- Checks for updates that are older than 7 days count as unknown.
- What can't be told is `unknown`, and `<fact>.reason` says why: `permission`, `timeout`, `no-tool`, `failed`, `output` (an answer the agent doesn't know), `unsupported`, `in-progress`, `custom` (SIP), `rules` (firewall rules it doesn't judge), `stale` or `stopped`.

[examples/rules/security.rules](../examples/rules/security.rules) has rules to start with.

## Disks

At most once an hour: every local volume with its name, size and used space, and every disk with model, size and health: *good*, *failing*, or *unknown* with a reason. It is off because people give volumes names.

- Network volumes are left out. Volumes that share their space (APFS, btrfs, ZFS) count once. At most 32 of each.
- Health comes from `diskutil` on a Mac, from Windows itself, and on Linux from `smartctl` where it is installed. A virtual disk is always unknown, and a sleeping one isn't woken.
- Rules can ask for `volume.system.free`, `volume.<name>.used_percent`, `disks.fullest_percent` and `disks.failing`.

Switched off, the server forgets it.

## Local accounts

The accounts people can sign in with: name, locked or not, administrator or not, last sign-in. Rules can ask for `accounts.admins` and `accounts.enabled`. See [local-accounts.md](local-accounts.md).

A machine where people can be [administrator for a time](self-service.md) also sends each such time, with the account, how long, who allowed it and the reason: whoever answers for the fleet has to see that.

## Software

- `software`: the catalogue's number, what was chosen here and whether by a person or the fleet, and what is assigned but missing, with a word why.
- `requests`: people here can ask for software. The package and their note go to the server, never who asked.

See [software-portal.md](software-portal.md#what-is-reported). Asking for **help** has a switch of its own, `self_service.help`, and sends something only when somebody asks: [self-service.md](self-service.md).

## Install logs

The log of each install, update and rollback, while it is written: what the installer says, and the agent's lines about it. They can name paths. `scripts.max_output_kib` limits it.
The server lists a machine's last 50.

## When the server can't be reached

Reports wait in the agent's database, at most 100; the oldest go first when there are more, so a long outage can cost some. They are sent in order, 20 at a time, at the next check.

How long the server keeps what it gets: [fleet-server.md](fleet-server.md#what-it-keeps). A switch that is turned off also takes the machine's [history](fleet-console.md#history) of that kind away.
