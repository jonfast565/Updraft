# Fleet console

`updraft-fleet` is the desktop console for a fleet of Updraft agents (`updraftd`). It talks to `updraft-fleet-server`'s
admin API and shows what the fleet looks like, whether it is compliant, and lets you push software to it.

![Overview](screenshots/fleet-1-overview-light.png)

## Running it

```
updraft-fleet-server --port 8444 --data fleet.sqlite --report-token AGENTS --admin-token ADMIN
updraft-fleet --server https://fleet.example.com --token ADMIN      # or fill in Settings; it is remembered
```

Plain `http` is accepted only for `localhost`. The server address and admin token are kept in the app's settings
(not yet in the Keychain). Agents must opt in to what they share (`report.telemetry`, `report.identify`,
`report.commands`; all off by default), see the README's "Fleet reports".

## Sections (⌘1 to ⌘8)

| Section | What it is for |
|---|---|
| Overview | Online / needs attention / compliant / pending commands, how each product's versions are spread, who needs a person |
| Machines | Searchable (⌘F) and filterable table; select one for its load charts (CPU and memory sparklines, a disk pie), compliance findings and evidence, its recent installs with their logs, and **Script history** |
| Software | Per product: version spread and how many machines are behind; **Push update…** |
| Rollouts | Every command sent, with applied / refused / failed / running counts; flags a high failure rate; **Roll back…**; a script's output and an install's log per machine |
| Scripts | Every script and job the console's signed commands ran, across the fleet or for one machine: when, which machine, the interpreter, state, exit code and checks; select one for its script text (coloured for sh/bash/zsh, PowerShell, cmd and Python) and its output |
| Compliance | Rules with pass / fail / can't-tell counts, the failing machines with evidence, rule editor |
| Activity | What happened in this session (connections, pushes, rule changes) |
| Settings | Server address and token |

![Machines](screenshots/fleet-2-machines-light.png) ![Software](screenshots/fleet-5-software.png)
![Rollouts](screenshots/fleet-6-rollouts.png) ![Compliance](screenshots/fleet-8-compliance.png)

## Pushing software

The **Push** wizard asks what (install a version, roll back, check now, pause, resume), who (everyone, host groups or
chosen machines, with a live count of who would receive it and who is skipped and why), then asks for your signing key.

![Review and sign](screenshots/fleet-4-push-review.png)

The command is **signed on your machine** with the publisher's Ed25519 key (a file with the base64 secret key, or
`UPDRAFT_SIGNING_KEY` for the CLI). The server only relays it and cannot forge one; agents verify the signature with their
configured public key, then expiry, a strictly increasing serial and the target, and run it through the normal engine, so
health checks, automatic rollback and the recall list still apply. A fast push does not outlive the signed policy: the next
check returns a machine to the policy's target, so make a change durable with `updraftctl policy promote/rollout`.

Delivery takes up to one `check_interval_minutes`. Machines that are offline get the command only if they are back before
it expires (1 hour, 24 hours or 7 days, your choice).

**Guard rail.** The Rollouts page flags a command when failures reach 20% of the machines that answered (at least three
answers). Refusals (window, hold, signature) are counted separately because they are not the update failing. The flag is a
warning: it does not stop a command already sent, so use **Roll back…** (a new signed command) to undo.

## Scripts, downloads and install logs

**Download a file** in the Push wizard takes the file's address and its identity: the SHA-256 and the size, typed in
(many mirrors publish a `SHA256SUMS`) or taken from a local copy with **From a local copy…**. Machines download it into
their owner's downloads folder only if the owner turned `downloads` on and listed the host; the file must match the
signed hash before it takes its name. Its progress shows on the Rollouts page like a script's output.

![Download a file](screenshots/fleet-10-push-fetch.png)

**Network boot** takes a profiles file (start one with `updraftctl fleet netboot example`) and sends it to a boot server,
a machine whose owner turned `netboot` on. The wizard shows the host names it lists. On the Rollouts page the command
reads "Network boot web01, web02", and its output follows each machine from network boot to the installer's call back.
See [netboot.md](netboot.md).

![Network boot](screenshots/fleet-11-push-netboot.png)

**Install OS packages** takes an operation (install, remove, refresh the lists) and package names, with `name=version` to
pin one. Only machines whose owner turned `os_packages` on and allows those names take it. The result says which version
each machine has afterwards. On the Rollouts page it reads "OS packages: install htop". See [packages.md](packages.md).

![Install OS packages](screenshots/fleet-12-push-packages.png)

**Create virtual machines** takes a VM list (start one with `updraftctl fleet vm example`) for a VM host, a Mac whose
owner turned `vms` on with VMware Fusion or UTM. It reads "VMs: create lab01" on the Rollouts page, with one output line
per VM. See [vms.md](vms.md).

![Create virtual machines](screenshots/fleet-13-push-vms.png)

**Run a script** in the Push wizard picks a script file, its interpreter, arguments, a time limit and checks, one per line
as `NAME KIND VALUE` (`exit-code`, `output-contains`, `file-exists`, `program`), for example `nginx program /usr/bin/pgrep nginx`.
The script is signed with the command. Machines run it only if their owner turned on `scripts` for that interpreter.

Select a run-script, install or rollback command on the Rollouts page for each machine's result, exit code and checks, and
the chosen machine's whole output, streamed while it runs (stderr in the warning colour). Install logs need
`report.install_logs` on the agent. The Machines inspector lists the selected machine's last installs; the newest install's log
shows at once and follows while it is running.

![Script output](screenshots/fleet-7-script-output-light.png) ![Install log](screenshots/fleet-9-install-log-light.png)

## Compliance

A rule is `<fact> <operator> <value>`, optionally for one host group. Agents report facts, never verdicts; a fact a machine
did not report is **Unknown**, never a pass. The editor validates with the same parser the server uses. **Copy as JSON**
exports the rules; `PUT /admin/rules` imports them.

## Scripting

```
updraftctl fleet machines   --server URL --token ADMIN [--json]
updraftctl fleet compliance --server URL --token ADMIN [--json] [--fail-on-noncompliant]
updraftctl fleet push --server URL --token ADMIN --key KEY --action install --product P --version V --group lab [--dry-run]
updraftctl fleet push ... --action run-script --script provision.sh --check done:output-contains:READY
updraftctl fleet push ... --action fetch --url https://mirror.example.com/os.iso --from-file os.iso
updraftctl fleet push ... --action netboot --profiles profiles.json --machine BOOT_SERVER
updraftctl fleet output   --server URL --token ADMIN (--command ID | --log ID) --machine M --follow
updraftctl fleet installs --server URL --token ADMIN --machine M
```

Compliance rules can be written in a small typed language with highlighting, completion and strict error messages; see [rule-language.md](rule-language.md).

## Tray, Dock icon and notifications

The console lives in the system tray / menu bar as well as the Dock: closing the window keeps it running (Quit is in the tray
menu). The tray icon says healthy, needs attention (with the count in the tooltip and menu), can't reach the server, or not set up.
Notifications go through the tray and are announced only for changes **between polls**, never for how the fleet already was
when you connected:

| Category | Event |
|---|---|
| Machines going offline or coming back | a machine stops reporting (grouped: "12 machines stopped reporting"), or is back |
| Compliance failures | a machine starts failing a rule it passed |
| Failing pushes | a command passes the 20% failure threshold |
| Fleet server connection | the server becomes unreachable, or reachable again |

Settings has a switch per category and "Mute all" (also in the tray menu). The same event is not repeated within 10 minutes, and
more than 4 in a minute collapse into "N more notifications". Clicking one opens the relevant page. The agent app (`updraft`) uses
the same notifier for update ready / scheduled / complete / failed / rolled back and for losing or regaining the agent
(tray menu: Notifications…). On macOS an unsigned build may have notifications suppressed by the system; Linux needs a
notification daemon and a tray that supports `StatusNotifierItem`.

The apps have different icons: the agent is the blue arrow over air currents, the console is a teal arrow over three linked
machines. On macOS the agent is a menu-bar app and shows a Dock icon only while its window is open.

## Accessibility and look

* Light and dark follow the system palette; the style sheet is rebuilt when it changes.
* Status is never colour alone: pills carry a dot and a word, the Activity log writes "Done" or "Problem".
* Every control has an accessible name; a test fails if one doesn't. Tone colours are tested for 3:1 contrast against the
  window in both modes.
* Keyboard: ⌘1…⌘7 sections, ⌘F search, ⌘R refresh. The sidebar is a normal list, so arrow keys work.
* Screenshots: `UPDRAFT_SCREENSHOTS=dir ctest -R tst_fleet_ui` saves every view to `dir`.

## Known limits

* Rollouts are single commands to a target; there are no staged rings yet. Staged exposure still comes from the signed
  policy (`updraftctl policy rollout`).
* The admin token is stored in the app settings, not the Keychain; the signing key is read from a file each time.
* Charts are painted with Qt Widgets; no QML components are used.
* Verified on macOS only; other platforms follow the repository's "not verified" convention.

## Script history

The **Scripts** page lists what the console's signed commands ran: scripts, installs, rollbacks, downloads, network boots,
OS packages and VMs (not check now, pause or resume), newest first, with the machine, the interpreter, the state, the exit
code and the checks. Filter it to one machine with the box at the top, or press **Script history** in the Machines
inspector. Select a job to read its script and its output side by side. The script is read-only and coloured for the
interpreter (sh, bash and zsh, PowerShell, cmd, Python); nothing is run or followed.

![Script history](screenshots/fleet-15-script-history-bash-light.png) ![PowerShell, dark](screenshots/fleet-15-script-history-powershell-dark.png)

**Where the text comes from.** The fleet server is a relay that holds no key, so what it stores is a copy of the signed
command, and the console cannot verify it. The line above the script says which it is:

- *Signed by this console*: this console signed that command in this session, and the text shown is the text it signed.
- *The server's copy*: the command was signed earlier or elsewhere. The server could have changed it; agents run only what
  they verified themselves.
- *The server's copy differs from what this console signed*: a warning; the text shown is the one this console signed.

The server keeps the list and the text for the commands it still stores (the newest 500) and a machine's output up to
4 MiB per command; the list is `GET /admin/jobs[?machine=<id>]` and the text `GET /admin/commands/<id>/script` (admin token).

## Load charts

With `"report": {"telemetry": true}` an agent also reports its processor load, memory and the space of the volume that holds
its state, at most once per check interval and at most hourly. The server keeps each as a numeric history of 500 points.
The Machines inspector shows CPU and memory as sparklines (hover a point for its value and time) and the disk as a pie of
used and free space; each has an accessible name and a description that states its values in words. The charts show what
the machine reported and do not judge it; write a compliance rule (`cpu.percent`, `memory.used`, `disk.used`) for that.

![Load charts](screenshots/fleet-14-machine-charts-light.png)

| Fact | Meaning |
|---|---|
| `cpu.percent` | Share of the time since the agent's previous telemetry report that the processors were busy (0 to 100); left out until there are two measurements |
| `memory.used_gb`, `memory.total_gb` | Memory in use (not counting what the system can reclaim) and installed memory |
| `disk.used_gb`, `disk.total_gb` | Used space and size of the volume that holds the agent's state directory (`disk.free_gb` is its free space) |
