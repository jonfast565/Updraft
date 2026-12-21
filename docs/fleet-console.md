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
(not yet in the Keychain). Agents must opt in to what they share (`report.telemetry`, `report.posture`, `report.identify`,
`report.commands`; all off by default), see the README's "Fleet reports".

## Sections (⌘1 to ⌘8)

| Section | What it is for |
|---|---|
| Overview | Online / needs attention / compliant / pending commands, how each product's versions are spread, who needs a person |
| Machines | Searchable (⌘F) and filterable table; select one for its load charts (CPU and memory sparklines, a disk pie), compliance findings and evidence, its recent installs with their logs, and **Script history** |
| Software | Per product: version spread and how many machines are behind; **Push update…** |
| Rollouts | Commands **waiting for a second signature**; **Staged rollouts** ring by ring, then every command sent, with applied / refused / failed / running counts; flags a high failure rate; **Roll back…**; a script's output and an install's log per machine |
| Scripts | Every script and job the console's signed commands ran, across the fleet or for one machine: when, which machine, the interpreter, state, exit code and checks; select one for its script text (coloured for sh/bash/zsh, PowerShell, cmd and Python) and its output |
| Compliance | Rules with pass / fail / can't-tell counts, the failing machines with evidence, rule editor |
| Activity | **This session**: what happened in this console since it started (connections, pushes, rule changes). **Server record**: what the server says every admin did |
| Settings | Server address and token; the operators' keys file |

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

## Staged rollouts

A staged rollout takes one change through rings: for example 5%, then 25% after 4 healthy hours, then everyone. Make one with
**New rollout…** on the Rollouts page or `updraftctl fleet rollout create`; both use the same plans, so you can start in one
and go on in the other.

![A new rollout](screenshots/fleet-rings-new-dark.png) ![A halted rollout](screenshots/fleet-rings-halted-light.png)

**A ring advances only when someone signs it.** The console says what may be signed next. It does not sign ahead for later
rings, it does not keep the key, and the fleet server, which holds no key, never advances anything. If nobody signs, the
rollout stays where it is.

**Each ring has**

| | In the dialog | On the command line | Default |
|---|---|---|---|
| Who it adds | `5%`, `everyone`, `group:lab+qa` | the same | 5%, 25%, everyone |
| How long it must stay healthy | Healthy for | `,soak=4h` | 4 h |
| Highest failure rate, of the machines that answered | Highest failure rate | `,max-failures=10%` | 10% |
| Fewest results before it is judged | Fewest results | `,min-results=3` | 3 |

Rings are cumulative: a machine in an early ring stays in it, and later rings add machines. A plan can be edited until its
first ring is signed; after that only the next ring can be signed.

**What the states mean**

| State | Meaning | What you can do |
|---|---|---|
| Not started, Ready | the next ring may be signed | Sign ring N… |
| Waiting | too few results to judge the newest ring | wait, or override |
| Soaking | enough results, within the guard rail, but not for long enough. The time counts from the result that reached the minimum, not from the signature | wait, or override |
| Halted | a ring failed more often than its guard rail allows | recall, roll back, or override |
| Done | every ring is signed and stayed healthy; it is no longer watched | |

**Waiting is not healthy.** A machine that has not reported, is offline, is still running the job, holds the update for
approval or reported something unknown counts as waiting and has its own column. An online machine is healthy only when
its latest report says the change succeeded (for a version: and it still has that version). A Stale machine counts by its
last report. *Refused* (the machine's owner does not allow it) is neither healthy nor failed. A failed health check counts as
failed, and so does a machine that went back to the old version.

**What a halt does.** It stops further rings, says why on the page, and sends a "Failing pushes" notification. It stays, even when
later results look better. It does **not** undo anything: machines already changed stay changed, and machines of the signed
rings that have not taken the change yet still can, because those rings are signed. To take a version back for good use **Recall…**
(or `updraftctl fleet rollout recall ID`): it signs the version's recall into the same policy file and takes this plan's host-group
pins out with it. A plain `updraftctl policy recall` leaves those pins in, and agents don't move a machine whose pin names a
recalled version. **Roll back…** prepares a signed push instead; it holds only until a machine's next policy check, because the
ring stays signed. Both are separate actions. A script can't be called back.

**Override.** Going on from Halted, Waiting or Soaking takes a reason, which is kept in the plan's record with what it overrode. It
accepts the failures seen so far; one more failure in that ring, still over the guard rail, halts the rollout again.

### Versions go through the policy, scripts through commands

- **A product version** is rolled out in the signed policy (`channels.json`), because that is what agents hold themselves to at
  every check; an install command would be undone by the next one. A percentage sets the channel's `rollout_pct`, a host group
  gets a pin, and the last ring (always everyone) sets 100% and takes the pins out again. Each ring edits and signs your
  **local** policy file; **you publish it** (commit and push the file and its `.sig`) before any machine sees the ring. The
  signature is refused when the file is not signed by the same key, when somebody changed the version or percentage since
  the last ring, when the version is recalled, when the channel already has a newer version, or when another version is still
  part-way through its own rollout (starting then would send that one to everybody). A host group is refused when some of its
  machines follow another channel, or when the channel has a platform override: a pin reaches those machines, and taking it out
  at the end would send them back.
- **A script or an OS packages job** runs once, so each ring is a signed command that names the machines no earlier ring named.
  No machine is sent the job twice. The plan carries the script it was made with, so every ring runs the same text.

Both use the agents' own rule for percentages (`Rollout::bucket`: a hash below the percentage), but not on the same input. Agents hash
their raw machine id, which never leaves the machine, so for a **version** the console can say "about 40 machines" but not which.
A script's machines are picked by the console from the hashed ids it knows. The same 5% is therefore a different 5% in the two.

### Plan files

Plans are kept per user in `updraft-fleet/rollouts` in the data folder (macOS: `~/Library/Application Support`), one JSON file each,
readable only by you; a plan can contain a script. The whole file is refused, with the reason, if anything in it is wrong.

```
{ "format": 1, "id": "rollout-5f0c…", "name": "acme-app 2.1.0 (stable)", "server": "https://fleet.example.com",
  "revision": 3, "created": "2026-12-20T10:00:00Z",
  "change": { "type": "version", "product": "acme-app", "version": "2.1.0", "channel": "stable", "policy_file": "/srv/channels.json" },
  "rings": [ { "host_groups": ["canary"], "soak_minutes": 60, "max_failure_percent": 0, "min_results": 3 },
             { "percent": 25, "soak_minutes": 240, "max_failure_percent": 10, "min_results": 5 },
             { "percent": 100, "soak_minutes": 240, "max_failure_percent": 10, "min_results": 5 } ],
  "signed": [ { "at": "2026-12-20T10:05:00Z", "mark": 812, "policy_serial": 41 } ],
  "events": [ { "at": "2026-12-20T10:05:00Z", "text": "Signed Ring 1 (Group: canary), policy serial 41." } ] }
```

A command plan has `"change": {"type": "command", "action": "run-script"|"packages", "script"|"packages": {…}, "valid_for_minutes": 1440}`
and lists each ring's commands and machines under `signed`. `halt` and `finished` appear when they happen. Times are the fleet
server's; `mark` is its newest report when the ring was signed.

## Second signatures

Machines can be set to take some actions only with two people's signatures ([operator-keys.md](operator-keys.md)). Choose
the operators' keys file in **Settings** so the console knows which actions those are and whose key is whose.

For such an action the wizard ticks **Leave it waiting for a second person's signature** and its last button reads
**Sign first**. Stop, Pause, Resume and the VM buttons do the same when the file says they need two. The command then
shows on the Rollouts page under **Waiting for a second signature**, for everyone who uses the server, with its action,
targets, who signed first and until when it is valid. No machine gets it yet.

![Waiting for a second signature](screenshots/fleet-18-waiting-light.png) ![The same, dark](screenshots/fleet-18-waiting-dark.png)

Another person selects it and presses **Review…**. The review shows every field and the full script, read from the bytes the
first person signed, not from the server's description. **Approve and sign** signs those bytes with the reviewer's key and
the command goes out; **Decline** takes it off the list; **Not now** leaves it. It can't be approved when the first
signature is by an *unknown key* (one not in your keys file), is not genuine, or is your own, and Return never signs.

![Review before signing](screenshots/fleet-19-review-light.png)

Results say who signed, by the names in your keys file or a short key fingerprint. Both the result and the list come
through the server, so treat them as a report; the check that counts is the one each machine made.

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

## Stopping, pausing and resuming work

The **Scripts** page has **Stop**, **Pause** and **Resume** for the selected job. Each one signs a `job` command for that
one machine with your key (the console asks for the key file, and remembers only its path) and sends it through the
server, like the Push wizard. Only the buttons that can apply are enabled: nothing for a job that has ended; Resume, not
Pause, for one the machine reports as paused; nothing for a running VM command or a package manager that is already
running (they are never cut off part-way), with a line saying why. The agent has the last word: it refuses what it
cannot do safely and says why (`not-stoppable` for a vendor installer, `cannot-pause` where the platform cannot suspend a
process), and the refusal shows under the job command on the Rollouts page.

A paused job reads **Paused** in the list, and its output stops until it is resumed. A pause lasts at most 24 hours (the
command is valid that long), then the job goes on by itself. Stop and resume commands are valid for an hour.

![Job controls](screenshots/fleet-16-job-controls-light.png) ![Job controls, dark](screenshots/fleet-16-job-controls-dark.png)

The **Machines** inspector lists the VMs a VM host's agent made (its `vm.<name>` facts, which need `report.telemetry`)
with what the agent last did to each, and **Start**, **Stop**, **Suspend** and **Resume** for the selected one. That is
the agent's last action, not the VM's state now: someone may have used the hypervisor since. So Suspend is offered for a
VM it started, Resume and Start for one it suspended, and all four for one whose last action is not known; the
hypervisor answers in the command's result.

![VM controls](screenshots/fleet-17-vm-controls-light.png) ![VM controls, dark](screenshots/fleet-17-vm-controls-dark.png)

Under them are the selected VM's **snapshots** (Fusion VMs only; for a UTM VM the panel says why there are none): the ones
the agent took, with time, size then, and whether the memory is in them, and how many more there are. Type a name and
press **Snapshot** to take one. **Revert…** and **Delete snapshot…** write out what is lost, and sign only after you tick "I
understand that this cannot be undone". A revert loses everything in the VM since the snapshot, powers a running VM off first
and leaves it off or suspended. A VM list with a revert in it, sent through the Push wizard, asks the same. The list is what
the agent saw after its last snapshot work; "not known" until then. See [vms.md](vms.md#snapshots).

![Snapshots](screenshots/fleet-18-vm-snapshots-light.png) ![Snapshots, dark](screenshots/fleet-18-vm-snapshots-dark.png)
![Revert](screenshots/fleet-19-vm-revert-light.png) ![Revert, dark](screenshots/fleet-19-vm-revert-dark.png)

The CLI does the same:

```
updraftctl fleet push --server URL --token ADMIN --key KEY --machine ID --action job --op pause --job cmd-1a2b3c4d5e6f7a8b
updraftctl fleet push ... --machine ID --action vm --op suspend --vm lab01
updraftctl fleet push ... --machine ID --action vm --op revert --vm lab01 --snapshot before-2-1-0   # asks for the name
```

See the README's table of what each kind of work supports on each platform.

## Compliance

A rule is `<fact> <operator> <value>`, optionally for one host group. Agents report facts, never verdicts; a fact a machine
did not report is **Unknown**, never a pass. The editor validates with the same parser the server uses. **Copy as JSON**
exports the rules; `PUT /admin/rules` imports them.

## Scripting

```
updraftctl fleet machines   --server URL --token ADMIN [--json]
updraftctl fleet compliance --server URL --token ADMIN [--json] [--fail-on-noncompliant]
updraftctl fleet push --server URL --token ADMIN --key KEY --action install --product P --version V --group lab [--dry-run]
updraftctl fleet rollout create --server URL --token ADMIN --product P --version V --policy-file channels.json --ring 5% --ring 25%,soak=4h --ring everyone
updraftctl fleet rollout show ID --token ADMIN          # exit 3 when halted
updraftctl fleet rollout advance ID --token ADMIN --key KEY [--override REASON]
updraftctl fleet rollout recall ID --key KEY            # takes the version back in every ring
updraftctl fleet push ... --action run-script --script provision.sh --check done:output-contains:READY
updraftctl fleet push ... --action fetch --url https://mirror.example.com/os.iso --from-file os.iso
updraftctl fleet push ... --action netboot --profiles profiles.json --machine BOOT_SERVER
updraftctl fleet push ... --keys keys.json --cosign        # leave it waiting for a second person
updraftctl fleet pending  --server URL --token ADMIN --keys keys.json
updraftctl fleet cosign  ID --server URL --token ADMIN --key KEY --keys keys.json
updraftctl fleet decline ID --server URL --token ADMIN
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
| Failing pushes | a command passes the 20% failure threshold, or a staged rollout halts |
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

* A script or package job that needs a second signature (`require_cosign`) can't be staged: give the console or `--keys` the
  operators' keys file and it says so instead of signing. Version rollouts are signed policies and are not affected.
* Staged rollouts advance only by hand. The console watches (and can announce a halt) only while it runs; `updraftctl fleet rollout
  show` looks once. There is no notice when a ring becomes ready to sign.
* A version ring is signed into a local policy file; publishing it is up to you. The console does not push to GitHub and cannot
  tell whether the file was published, only that nobody has reported yet.
* For a version, the console cannot name the machines of a percentage, so their number is an estimate, and the waiting machines
  of an earlier percentage are not known. A machine belongs to the ring that was open when it first tried the version.
* A command ring reaches only the machines the server knew when it was signed. One that joins later is taken along by the next
  ring; after the last ring it is not sent anything. A machine that was offline until its command expired stays waiting.
* Host groups with machines on more than one channel, or on a channel with a platform override, can't be a version ring. A group's
  machine that moves to another channel during a rollout goes back to that channel's version at the last ring (you are warned).
* The console's dialog stages versions and scripts (without checks); use `updraftctl fleet rollout create` for script checks and OS
  packages. Downloads, network boot and VMs can't be staged.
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

The server keeps the list and the text for the commands it still stores (at most 500; it refuses more) and a machine's output up to
4 MiB per command; the list is `GET /admin/jobs[?machine=<id>]` and the text `GET /admin/commands/<id>/script` (admin token).

## Security

With `"report": {"posture": true}` (its own opt-in, see the README's "Security posture") the Machines inspector lists the
machine's protection settings in words: *On*, *Off*, *3 waiting*, *Unknown (no permission)*, or *Not reported* for a fact the
agent did not send. SIP and Gatekeeper are listed for Macs only. The section shows facts without judging them; compliance rules
do that, and [examples/rules/security.rules](../examples/rules/security.rules) has some to start from. `updraftctl fleet compliance`
prints the same facts as the evidence of a failing rule.

![Security facts](screenshots/fleet-18-machine-security-light.png)

**What is no longer there.** When the server's owner limits how long it keeps data (`--keep-output-days` and the others, see
the README's "What the fleet server keeps"), the page says so: the Output column reads *Removed*, the line under the output
*The output was removed after 30 days*, and the line at the top how long finished jobs are listed. The Rollouts page
and a machine's recent installs do the same. Ages for reports and commands are at least 30 days, because staged rollouts are
judged from them; for a rollout that takes longer, the server's owner sets a longer age.

![Output that was removed](screenshots/fleet-17-removed-output-light.png)

## Server record

The second view of the **Activity** page lists what the server wrote down, newest first: commands sent and refused, rule changes,
script texts, output and install logs that were read, requests refused for their token, and what a sweep removed. It covers every console
and `updraftctl`, not only this one, and survives a restart. It is asked for only while the view is on screen (every 10 seconds).

It is **the server's own record**, and the line at the top says so: the console cannot verify it, the server is only a relay, and
whoever runs it can change or lose entries. It cannot say who acted (there is one admin token). *Signing key not known to
the server* means the server was not started with that key's public half (`--publisher-key`); agents check every signature
themselves either way. The view holds the newest 500 entries; `updraftctl fleet audit --after N` reads older ones, and the server can also
send each entry to a webhook or syslog (README, "Sending the record on").

![Server record](screenshots/fleet-16-server-record-light.png) ![Server record, dark](screenshots/fleet-16-server-record-dark.png)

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
