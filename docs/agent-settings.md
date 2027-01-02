# Settings of an agent

They are in `agent.json`, which only the agent's user or root may write. There are three ways to change them:

- **At the computer:** **Settings** in the agent's window, with a control for each.
- **From the console,** for a machine that has joined a fleet: [how the fleet's settings and the file go together](central-control.md#settings).
- **In the file.** The agent refuses a file with anything it can't use, and says what.

`updraftctl fleet init --policy-repo acme/policy --root root.pem --product acme-app=acme/acme-app --server https://fleet.example.com -o agent.json` writes a first one, and never over one that is there.

A dot is a level: `report.state` is `{"report": {"state": true}}`. A test checks that every setting is in here.
**P** marks a protected one: from the console it needs a [person's approval](central-control.md#how-much-needs-a-person). **F** marks one that only this file or the window can set, never the fleet.

## This machine

| Setting | Default | |
|---|---|---|
| `host_groups` | none | groups that rollouts, schedules and commands can name |
| `categories` | none | such as `role.kiosk`; the fleet server sets them ([central-control.md](central-control.md#settings)) |
| `report.label` | none | the name people see in the console |
| `machine_id` **F** | the system's own | what the machine's number is made from |
| `scope` **F** | `system` | `system`, or `user` for one person's agent |
| `state_dir`, `ipc_name`, `platform` **F** | by system and scope | set by the installer |
| `self_restart_command`, `self_stop_command`, `swap_helper` **F** | the system's own | how the agent is started and stopped when it [replaces itself](self-update.md#a-self-product), and with which helper. For tests and installers |
| `applications` **F** | the system's | old Macs: where applications go |
| `locks` **F** | none | what the fleet can't change here: `["scripts", "terminal.shell"]`, or `"*"` for all |

## The fleet

| Setting | Default | |
|---|---|---|
| `root_certificate` **F** | required | the fleet's root: the one thing a machine is told to believe |
| `report.url` **F** | none | the fleet server: `https://fleet.example.com/v1/report` |
| `report.find` **F** | on | looks for the fleet server on this network when it doesn't answer: [finding-servers.md](finding-servers.md) |
| `enroll_code` **F** | none | joins with this code, then goes out of the file. The same as `updraftd enroll` |
| `min_policy_serial` **F** | 0 | older policies are refused, on a fresh machine, too |

What is sent is decided by these switches. What each one sends, and which are on from the start, is in [reports.md](reports.md):
`report.state`, `report.identify`, `report.details`, `report.telemetry`, `report.posture`, `report.disks`, `report.accounts`, `report.software`, `report.requests`, `report.install_logs`, `report.commands`, `report.live`, `report.wake.network`.

## Where updates come from

| Setting | Default | |
|---|---|---|
| `policy_repo` **P** | none | the GitHub repository with `channels.json` |
| `policy_ref` **P** | `main` | its branch or tag |
| `policy_path` **F** | `channels.json` | |
| `source.kind` **P** | `github` | or `https`: [any web server or folder](#updates-without-github) |
| `source.url` **P** | none | its address |
| `source.authorization` **F** | none | sent as the `Authorization` header to that address only |
| `github_api`, `github_token` **F** | GitHub's | a company's own GitHub; a token for private repositories |
| `proxy` **F** | the system's | [below](#proxy-and-tls) |
| `nearby` **P** | off | packages from a machine on the same network: [nearby.md](nearby.md) |
| `products` **P** | none | [below](#products) |

## When updates are installed

| Setting | Default | |
|---|---|---|
| `install_mode` | `auto` | `auto`, `ask` or `download-only`: [below](#asking-first) |
| `check_interval_minutes` | 240 | 5 minutes to a week |
| `jitter_percent` | 10 | spreads the checks of many machines, 0 to 50 |
| `maintenance_window` | any time | `{"start": "22:00", "end": "05:00", "days": ["mon", "tue"]}`: automatic installs start only in it |
| `install_schedule` | none | `{"days": ["sun"], "at": "03:00", "duration_minutes": 120}`: used in place of the window |
| `defer_on_metered` | on | automatic downloads and installs wait while the line [costs by volume](#metered-connections) |
| `max_bytes_per_sec` | 0, no limit | for downloads |
| `keep_packages` | 3 | old packages kept, to go back without a download |
| `undo_window_hours` | 72 | how long [the last update can be undone](security.md#older-versions) |
| `self_update.enabled` | on | the agent updates [Updraft itself](self-update.md) |

An install or rollback that somebody asks for never waits for the window, a pause or a metered line.

## What approved commands may do

| Setting | Default | |
|---|---|---|
| `scripts.enabled` | off | [scripts](commands.md#scripts) |
| `scripts.interpreters` | none | those that may be used, such as `["sh"]` |
| `scripts.max_output_kib` | 1024 | more is counted and not sent; at most 4096 |
| `messages.enabled` | on | [messages](commands.md#messages) for the people there |
| `downloads.enabled` | off | [downloads](commands.md#downloads) |
| `downloads.hosts` **P** | none | the only hosts they may come from, redirects included |
| `downloads.dir` **P** | `<state_dir>/downloads` | |
| `downloads.max_gib` | 64 | |
| `collect.enabled`, `collect.max_kib` | off, 2048 | [files that may be fetched from here](collect.md) |
| `collect.entries` **P** | none | which ones |
| `restart.enabled` | off | [restarts](restarts.md) |
| `restart.defer_hours`, `restart.warn_minutes` | 8, 10 | |
| `restart.window` | the maintenance window | |
| `accounts.enabled` **P** | off | lock [local accounts](local-accounts.md) and make administrators |
| `automation.enabled` **P** | off | commands that [no person approved](central-control.md#automation) |
| `automation.build_folder` **P** | none | the one folder such a command may send files into and get files from (`files.enabled`, and for sending `files.change`, have to be on); none: it moves no files |
| `wake.send` | off | [wakes others](wake.md) on its network |

## Seeing and controlling it from the console

| Setting | Default | |
|---|---|---|
| `desktop.enabled`, `desktop.control`, `desktop.macros` | off | [screen sharing](desktop.md): see, control, play macros |
| `desktop.sound` | off | [sound](desktop.md#sound): hear what the machine plays, and speak from its speakers |
| `desktop.microphone` **P** | off | listen to its microphone. The person there is asked every time, whatever `desktop.ask` says |
| `desktop.ask` | on | the person there has to allow it |
| `desktop.hold_input` | on | their mouse and keyboard wait meanwhile |
| `desktop.unattended` **P** | off | also with nobody there, and at the sign-in screen |
| `desktop.max_minutes`, `desktop.max_fps` | 60, 60 | |
| `terminal.enabled`, `terminal.max_minutes` | off, 60 | [a shell](terminal.md), with all the agent's rights |
| `terminal.shell` **P** | the account's | |
| `manage.enabled`, `manage.control` | off | [services, processes and the log](manage.md): look; start and stop, too |
| `manage.max_minutes` | 60 | |
| `files.enabled`, `files.change` **P** | off | [the files of this machine](files.md): look and get; send, copy, move and delete, too |
| `files.folders` **P** | none | only what is in these folders; none: all disks |
| `files.at_once` | 4 | operations with files beside each other, 1 to 16 |
| `files.max_minutes`, `files.max_gib` | 60, 16 | the longest session; the largest operation |

## Software and system packages

| Setting | Default | |
|---|---|---|
| `portal.enabled` | on | people can choose from the catalogue: [software-portal.md](software-portal.md) |
| `external_installers.enabled` | on | [vendors' installers](external-installers.md), where a grant allows one |
| `external_installers.without_grant` **P** | off | this machine's own `products` need no grant |
| `os_packages.enabled`, `os_packages.remove` | on | [system packages](packages.md) that a grant names |
| `os_packages.upgrade` **P** | off | installing every waiting update |
| `os_packages.manager` **P** | `auto` | apt, dnf, yum, zypper, brew, winget or pkgman |
| `os_packages.timeout_minutes` | 30 | |
| `os_updates.enabled` | off | [the operating system's own updates](packages.md#the-operating-systems-own-updates) |
| `os_updates.timeout_minutes` | 120 | |
| `os_updates.hold`, `os_updates.max_hold_days` | off, 35 | Windows: they can be held back |

## Self-service

What whoever sits there may do: [self-service.md](self-service.md).

| Setting | Default | |
|---|---|---|
| `self_service.health`, `self_service.programs` | on | see the computer's health, end their own programs. Nothing of it is sent |
| `self_service.help` | off | ask the fleet's people for help |
| `self_service.services` **P** | none | services they may restart |
| `self_service.admin` **P** | none | who may become administrator without asking, and for how long |

## The operating system's settings

[system-settings.md](system-settings.md) explains them. With `system.apply` at `off`, the others do nothing.

| Setting | Default | |
|---|---|---|
| `system.apply` **P** | `off` | `off`, `watch` or `keep` |
| `system.firewall`, `system.screen_lock`, `system.updates` | not set | |
| `system.services`, `system.files`, `system.registry`, `system.preferences` **P** | not set | |
| `system.give_back` **P** | none | what goes back to how it was |

## Virtual machines and network boot

[vms.md](vms.md) and [netboot.md](netboot.md) explain them.

| Setting | Default | |
|---|---|---|
| `vms.enabled` | off | approved commands may make and run VMs here |
| `vms.hypervisors` **P** | none | which ones they may use |
| `vms.max_vms`, `vms.max_cpus` | 8, 8 | |
| `vms.max_memory_mib`, `vms.max_disk_gib` | 8192, 128 | for each VM |
| `vms.max_snapshots`, `vms.max_snapshot_gib` | 3, 32 | for each VM |
| `vms.pictures` | off | what a VM's screen shows [can be fetched](collect.md#pictures-of-vm-screens) |
| `vms.dir` **P** | `<state_dir>/vms` | |
| `vms.templates`, `vms.images`, `vms.networks` **P** | none | what new VMs are made from, and their networks |
| `vms.copy_any` **P** | off | copy any VM of the host, with all that is in it |
| `vms.manage_others` **P** | off | [take over](vms.md#permanent-vms) VMs of a Proxmox server that the agent did not make |
| `vms.proxmox` **F** | none | the Proxmox server and its token |
| `vms.pools` **P** | none | [build pools](build-pool.md): VMs that are made for one build each, within limits a person approved |
| `vms.github` | none | the GitHub App of those pools; `updraftd github-setup` enters it. Never shown, never in a report |
| `vms.vmcli`, `vms.vmrun`, `vms.virsh`, `vms.qemu_img`, `vms.powershell`, `vms.tart`, `vms.vboxmanage`, `vms.qemu` **F** | the usual places | where the hypervisors' programs are |
| `guest_tools.auto` **P** | off | an agent in a VM installs its [guest tools](packages.md#the-owners-settings) |
| `netboot.enabled` **F** | off | this machine is a boot server |
| `netboot.dhcp` **F** | `dnsmasq` | `dnsmasq`, `proxy`, `none` or `helper` |
| `netboot.interface`, `netboot.address`, `netboot.serve_as`, `netboot.netmask`, `netboot.dhcp_range`, `netboot.router`, `netboot.dns`, `netboot.lease_minutes`, `netboot.http_port` **F** | | its network |
| `netboot.ipxe.bios`, `netboot.ipxe.efi`, `netboot.ipxe.arm64`, `netboot.dnsmasq`, `netboot.work_dir` **F** | | its programs and folder |
| `netboot.agent_config`, `netboot.windows` **F** | none | settings for the new machines; [Windows installs](windows.md#the-owners-settings) |
| `netboot.report_clients` **F** | off | names their addresses in the command's output |

## The agent's own record

| Setting | Default | |
|---|---|---|
| `log.level` | `error` | `error`, `warning` or `info`: [what is written down](manage.md#what-updraft-itself-writes-to-disk) |

`assigned` is written by the fleet server: the software it [puts on this machine](software-portal.md#assigning).

## Products

```json
"products": [{
  "name": "acme-app", "repo": "acme/acme-app", "channel": "stable",
  "health_check": ["/opt/acme/bin/acme", "--self-test"]
}]
```

| Key | Default | |
|---|---|---|
| `name`, `repo` | | the product, and the GitHub repository with its releases |
| `channel` | `stable` | the channel of the policy it follows |
| `tag_prefix` | `v` | a release's tag is this and the version |
| `install_dir` | the script's | |
| `health_check` | none | a program and its arguments, run after an install. If it fails, the version before comes back, and the failed one isn't tried again until the policy changes or somebody asks |
| `install_mode`, `install_schedule` | the agent's | for this product only |
| `package` | | in place of `repo`: a [system package](packages.md#package-products) whose version the policy decides |
| `self` | off | this is [the agent's own package](self-update.md#a-self-product) |

## Asking first

With `"install_mode": "ask"` a new release is downloaded, checked and then held. The tray says **Update ready**, and the window shows **What's new** with the release notes and
**Install now**, **Install at…**, **Install tonight** (with a maintenance window) and **Skip this version**. A skipped version isn't offered again; a newer one is.
`download-only` does the same without a notice.

In the notes only web and mail links open, and pictures show as their text. Whoever approves or skips needs the rights for an install: an administrator, or the agent's own user.

## What decides when an update installs

Every release is downloaded and checked as soon as it is offered. That waits for a pause and a metered line, never for the maintenance window. Then it is held until all of these let it go, in this order:

1. **The publisher's date.** In the policy, a channel's `install_at` and the `schedules` of a host group. Nothing installs earlier, whatever else was chosen.
   `2026-12-20T02:00:00Z` is one moment everywhere; without the `Z` it is each machine's own time.
2. **The approval,** with `ask` and `download-only`. A channel's `force_after_hours` (0 to 8760) ends the waiting. It counts from when the release is this machine's target and the publisher's date has passed.
3. **The user's time:** **Install at…**, or `updraftctl agent approve P --at "2026-12-20 02:00"`. **Install now** goes past the publisher's date, and the history says so.
4. **The machine's own slot:** `install_schedule`, else `maintenance_window`, else at once.

- A held release shows as *ready*, with the reason (`approval`, `window`, `scheduled`) and the time. A machine that was asleep then installs when it wakes.
- Before it installs, the stored policy is asked again: a recall or a newer target wins, and the package is checked again.
- **Fetching ahead of a rollout:** `predownload` on a channel lets machines outside the rollout fetch the version already, and `next` one that nobody targets yet. People there see neither as an update.
- Around a change to summer time, a time that doesn't exist means the first minute after it, and one that comes twice means the first.
- A policy with these keys says `"format": 2`. An agent that doesn't know a format refuses the policy and stays with the one it has.
- Going back and Updraft's own updates are never held.

[updraftctl.md](updraftctl.md#the-policy) has the publisher's commands.

## Metered connections

The operating system says whether a line costs by volume: on macOS one it calls expensive (a phone's hotspot) or that is in Low Data Mode, on Windows one with a fixed or variable cost, on Linux what NetworkManager says.
If it can't tell, the line counts as not metered.

## Proxy and TLS

`"proxy": "http://user:password@host:port"` or `socks5://…` sends every request through that proxy, `"none"` sends them straight out. Without it the agent asks the system for each request:

- macOS: the network settings, with their exceptions and a PAC script.
- Windows: the user's Internet settings, or for a service the computer's WinHTTP proxy, with WPAD and PAC.
- Linux: `http_proxy`, `https_proxy`, `all_proxy` and `no_proxy`.

This computer itself is never asked through a proxy. A PAC script that can't be fetched or run within 10 seconds means a direct connection.

**Certificates of servers** are checked against the system's own, so a company's root that was added there counts, too. On a Mac the agent offers TLS 1.2 at most.

## Updates without GitHub

```json
"source": {"kind": "https", "url": "https://cdn.example.com/updates", "authorization": "Bearer …"}
```

The address is `https`, `http` to this computer, or `file:` for a folder, such as a mirror for machines without a network. [The fleet server](software-portal.md#sending-releases-to-the-fleet-server) can hand out such a folder, too. In it are:

- the policy and its `.sig`;
- `releases/<product>/<tag>/index.json` with the release's files beside it.

`updraftctl release create --to dir:PATH` writes this and says what comes next. Everything is checked against the approved manifest, so a changed list, package or manifest is refused.
`authorization` goes to that server only, never along with a redirect. It is the only way to sign in: there are no signed S3 addresses.
