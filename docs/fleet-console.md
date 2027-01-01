# Fleet console

`updraft-fleet` is the desktop console for a fleet of Updraft agents (`updraftd`). It talks to `updraftfleetd`'s
admin API and shows what the fleet looks like, whether it is compliant, and lets you send software to it.

![Overview](screenshots/console-2-overview-light.png)

## A new fleet

**Set up a fleet…**, on the page that shows when nobody is signed in, makes a fleet on this computer (macOS and Linux):

1. Name the fleet and yourself, and choose a password.
2. Save a copy of the main key (the root's key) somewhere else, then add the first machine. A second factor is offered there, too: the server approves settings, versions and software for you only with one.

It makes the root, your approval key and the server's own, the trust file and the first admin, and starts `updraftfleetd` as a
service of your user account (launchd, or systemd's user services): it runs while you are logged in. Its files are in `fleet-server` in Updraft's
own folder of that account. If a step fails before you are signed in, everything made is removed again.

- **Other computers can join** takes this computer's address. They connect over https: without a certificate the server makes its own, which computers on the same network believe because [the fleet vouches for it](finding-servers.md). For computers elsewhere choose a bought one and its key. Without this, only this computer can join.
- A computer works for one fleet. If it has one already, the page says which and wants a yes.
- The console brings the server's program and runs it from a copy in that folder. A newer console brings a newer server; when that one doesn't work, the one before goes on ([self-update.md](self-update.md)).
- On Windows the server has [an installer of its own](windows.md).
- For a script: `updraftfleetd setup --config server.json --first first.json`, with `{"user", "name", "password_hash"}` in `first.json`, which is removed once it was read.

## Running it by hand

```
updraftfleetd --port 8444 --data fleet.sqlite
updraftfleetd user add alice --role admin --data fleet.sqlite    # the first account, once the server has run
updraft-fleet --server https://fleet.example.com                        # then sign in; it is remembered
```

**A server on this computer needs no address.** While it runs it notes its address in `updraft-fleet/servers` in your account's data folder (one that
runs as root or SYSTEM: `servers` in the computer's own Updraft folder), and the sign-in uses that. It then asks only for name and password and
offers no setup. Servers on other computers of this network are in the [list of servers](finding-servers.md); **Use another server** brings the address back. A server you used elsewhere stays the one it starts with. Only a note that nobody
else can write counts. A server on port 0, one with plain HTTP on another address, and one in a container or from the Linux package can't be found this way.

Plain `http` is accepted only for `localhost`. The server address is kept in the app's settings, the sign-in in the system's
secret store (macOS Keychain, Windows Credential Manager, Secret Service on Linux), or in memory where there is none.
Agents must opt in to what they share (`report.telemetry`,
`report.commands`; off by default). A machine added with a code sends its name (`report.identify`), others do so only when it is turned on; see [what leaves a machine](reports.md).

The window, the page, the filters and sorting of Machines, and the name you signed in with are as you left them. While a filter
hides machines, the page says how many of how many are shown, and each filter has its own button that clears it.

## Signing in

![Sign in](screenshots/session-1-company-light.png)

Signing in is a sheet of the window. It opens by itself when nobody is signed in, and from **Sign in…** at the bottom of the sidebar.

**Fleet servers…**, in the menu at the bottom of the sidebar, beside the address in the sign-in sheet and under *Settings*, *Server*, is the list of servers
you sign in to. **Add…** takes an address and, if you like, a name, which the sidebar then shows, too. The light and the word at the end of
a row say whether the server can be reached; the console asks again every 15 seconds while the list is open. **Sign in…** goes to the chosen one, without a password while your sign-in there is kept.
A server you signed in to goes on the list by itself. **Remove** also forgets the sign-in kept for it on this computer.

Type the server's address, then your user name and password, and a code when your account has a second factor. If the server's owner
set up company sign-in, **Sign in with …** opens your browser instead; the sheet waits, and **Cancel** stops waiting.
The edges between the parts of a window can be pulled, or moved with Tab and the arrow keys; a double click gives the usual size back. The sidebar folds to its icons.
The sizes are kept per program and computer.

The bottom of the sidebar says who is signed in and with which role. Its menu has **My account…** (password, second factor,
recovery codes, sessions, the fingerprint of your approval key) and **Sign out**.

Signing in decides what you may do on the fleet server: viewers look, operators also read scripts and output, send commands and edit rules,
admins also manage accounts. What your role can't do is disabled and says why. A command still needs your own approval key, and machines check
that approval, not who you are. When the server has an [approving account](central-control.md#the-servers-approver), a signed-in admin
needs no key for versions, rollouts and recalls: the review then says *The fleet server approves.*

When a session ends, the pages keep what they show and the console asks you to sign in again. Nothing is sent twice by itself: if
a rule change or a command was refused because of that, it asks whether to send it now.

![A viewer](screenshots/console-9-viewer-light.png) ![My account](screenshots/my-account-4-light.png)

## Sections (⌘1 to ⌘9)

| Section | What it is for |
|---|---|
| Overview | Online, needs attention, compliant, commands in progress, open [alerts](alerts.md), [help requests](self-service.md#asking-for-help), how each product's versions are spread, who needs a person |
| Machines | Searchable (⌘F) and filterable table. Select one for its load, security facts, software with the logs of recent installs, compliance findings, [local accounts](#local-accounts), [history](#history) and VMs; **Send…** and a button with an icon for each other action (terminal, desktop, services and logs, scripts, results, wake, tags, settings, forget); the tooltip has its name, and **⋯** lists them with names. Two more views: [**Joining** and **Settings**](#machines-that-join-and-their-settings) |
| Software | The [**Catalogue**](#the-software-page) that people can install from, what sorts it (**Categories**), what machines have (**Installed**: how the versions are spread, **Send to 12 behind…**) and what is put where (**Assigned**). **Add…** opens the [packager](packager.md), **Script IDE** the [IDE](ide.md); both work without a server |
| Rollouts | **Staged** rollouts ring by ring; **Commands** sent, with a search, how far each is ("28 of 40 finished"), who sent it, how many gave no answer, until when it is valid, a warning at a high failure rate, a script's output and an install's log per machine, **Results**, **Send again…**, **Retry failed…** and **Roll back…**; **Waiting** for a second approval, and [drafts](mcp.md#drafts-of-commands) of AI clients |
| Scripts | Every script and job the console's approved commands ran, across the fleet or for one machine, with a search: when, where, state, exit code and checks. Select one for its script (coloured for its language) and its output; **New** and **Open in editor** open the [script editor](#script-editor) |
| Compliance | Rules with their pass, fail and unknown counts, the failing machines with evidence (**Open** goes to the machine, and a machine's findings go to their rule), exceptions, the history, and the rule editor |
| Activity | **This session**: what happened in this console since it started (connections, commands, rule changes). **Server record**: what the server says every admin did |
| Settings | The server, where approved policies are [published](#publishing), whom the server [alerts](alerts.md), notifications, colors |
| Accounts | Admins only. People, their roles and sessions, second factors, company sign-in ([accounts.md](accounts.md)) |
| Keys | Every key, what **Needs you** first: the main key and its [root certificate](central-control.md), [your saved approval keys](approval-keys.md), who may approve and requests that wait ([central-control.md](central-control.md)), [access keys](mcp.md), the GitHub token, and whether keys of machines have to be looked at. **New key…** makes one or says how, **Lost or stolen** shows the steps. Whoever isn't an admin sees their own |

![Machines](screenshots/console-5-machine-light.png) ![Software](screenshots/catalogue-07-installed-light.png)
![Rollouts](screenshots/rollouts-6-commands-light.png) ![Compliance](screenshots/compliance-3-failing-light.png)

## The Software page

The [catalogue](software-portal.md) is where the console publishes (*Settings*): on a fleet server that approves, in a folder, or on GitHub.

![Catalogue](screenshots/catalogue-05-chosen-light.png) ![Categories](screenshots/categories-02-values-light.png)

**Catalogue** and **Installed** show software as icons or as a list; the choice is remembered. Search, category, state, publisher and tag go together, as in the agent's window.

- **Offer…** (or **Add to catalogue…** on a product that machines have) asks for three things: *About*, what people read, with a picture; *Who gets it*, groups, categories of machines and platforms, whether they see it, have to ask, and may remove it;
  and *May run*: releases, [uploaded or fetched from GitHub](software-portal.md#where-releases-come-from), the vendor's installer with its servers and licences, or a system package. *May run* is the grant, so it takes your own key.
- **Check now**, on a package from GitHub, looks for new releases. Beside it is where the newest one stands: in the library, coming, or why it can't be used.
- **Edit…** without a change to *May run* is saved by the server for a signed-in admin. Without a server that approves, your key approves everything.
- **Withdraw…** keeps the entry, and nobody can install it any more. **Remove…** takes the entry away. What is installed stays in both cases.
- When somebody else changed the catalogue meanwhile, yours is refused and theirs is shown.

**Categories** has everything that sorts, in one list; **New** makes one. Its id comes from its first name and stays.

| | Is | Who changes it |
|---|---|---|
| Software category | one for each package, at most two levels. A new catalogue starts with eight | as the catalogue |
| Collection | packages that belong together, such as "New developer" | as the catalogue |
| Machine category | Role, Environment, Site, Department, or your own. A machine has one value of each, or *Not set* | an admin: values decide which settings and software a machine gets |
| Smart group | a condition with a name, such as `disk.free < 10 GB`. Worked out each time, so nobody keeps a list | operators |

- A value is the tag `role.kiosk`, so conditions, filters and commands find it like any tag. Tags that look like a value but are none are listed when you edit the category; one click takes them over.
- What is still used can't be removed, and the page says by how many.
- A machine's values are in its **Tags and note**; the **Filters** of the Machines page have categories and smart groups.
- *Settings* of machines can be set for a value. When two categories set the same one, the lower in the list counts.

**Assigned** has the requests of people at machines, and which software is put where ([how it works](software-portal.md#assigning)).

![Assigned](screenshots/assigned-07-machines-light.png)

- **Assign…**, there or on a package of the catalogue, asks what, for whom, and once or also for machines that match later. Nobody is chosen to start with, and the button says how many machines it reaches.
- The chosen one shows each machine: installed, on its way, or why not. **Try again** is there when some gave up, **Confirm…** when many more match.
- A request has the machine and the note; **Approve** and **Deny** answer it. The sidebar counts what waits, and the Overview says it.
- It takes a signed-in admin. Operators see it all.

On the command line: `updraftctl catalog`, `fleet category`, `fleet smart-group`, `fleet assign` and `fleet requests`.

## Sending a command

**Send…** asks what (install a version, roll back, check now, pause, resume and the kinds below), who it is for (chosen machines,
host groups or every machine, with a live count of who would receive it and who is skipped and why), then shows what will be approved. Opened for machines you had
selected, it goes from *What* straight to the review; the step **For** changes them.

![Review and approve](screenshots/send-2-review-light.png)

The command is **approved on your machine** with your own Ed25519 key: the first time
you choose its file, and with **Remember on this computer** ticked that is the last time ([approval keys](approval-keys.md)). The server only relays it and cannot forge one; agents verify the approval, that its account may do
this, then expiry, a strictly increasing serial and the target, and run it through the normal engine, so
health checks, automatic rollback and the recall list still apply. A command does not outlive the approved policy: the next
check returns a machine to the policy's target, so make a change durable with `updraftctl policy promote/rollout`.

Delivery is immediate to machines with `report.live` on and takes up to one `check_interval_minutes` to the others. Machines that are offline get the command only if they are back before
it expires (1 hour, 24 hours or 7 days, your choice).

**Guard rail.** The Rollouts page flags a command when failures reach 20% of the machines that answered (at least three
answers). Refusals (window, hold, approval) are counted separately because they are not the update failing. The flag is a
warning: it does not stop a command already sent, so use **Roll back…** (a new approved command) to undo.

**Send again…** sends the selected command to the same target once more (everyone, or a group, is whoever that is now), **Retry failed…** only to those where it failed. Each is a new command with its
own id, serial, expiry and approval, and is asked about like the first one; a script goes through its own confirmation. The console takes the old
command's approved bytes from the server and uses them only if they carry the approval of a key this computer knows. It can't repeat screen sharing,
terminals, macros, wakes, network boot, collected files, encrypted scripts, a VM's revert or deleted snapshot, or a hold whose last day has passed.

## Staged rollouts

A staged rollout takes one change through rings: for example 5%, then 25% after 4 healthy hours, then everyone. Make one with
**New…** on the Rollouts page or `updraftctl fleet rollout create`; both use the same plans, so you can start in one
and go on in the other.

![A new rollout](screenshots/rollouts-1-plan-dark.png) ![A halted rollout](screenshots/rollouts-4-halted-light.png)

**A ring advances only when someone approves it.** The console says what may be approved next. It does not approve ahead for later
rings, and the fleet server, which holds no key, never advances anything. If nobody approves, the
rollout stays where it is.

**Each ring has**

| | In the console | On the command line | Default |
|---|---|---|---|
| Who it adds | `5%`, `everyone`, `group:lab+qa` | the same | 5%, 25%, everyone |
| How long it must stay healthy | Watch for | `,soak=4h` | 4 h |
| Highest failure rate, of the machines that answered | Stop above | `,max-failures=10%` | 10% |
| Fewest results before it is judged | after … results | `,min-results=3` | 3 |

Rings are cumulative: a machine in an early ring stays in it, and later rings add machines. A plan can be edited until its
first ring is approved; after that only the next ring can be approved.

**What the states mean**

| State | Meaning | What you can do |
|---|---|---|
| Not started, Ready | the next ring may be approved | Approve ring N… |
| Waiting | too few results to judge the newest ring | wait, or override |
| Soaking | enough results, within the guard rail, but not for long enough. The time counts from the result that reached the minimum, not from the approval | wait, or override |
| Halted | a ring failed more often than its guard rail allows | recall, roll back, or override |
| Done | every ring is approved and stayed healthy; it is no longer watched | |

**Waiting is not healthy.** A machine that has not reported, is offline, is still running the job, holds the update for
approval or reported something unknown counts as waiting and has its own column. An online machine is healthy only when
its latest report says the change succeeded (for a version: and it still has that version). A Stale machine counts by its
last report. *Refused* (the machine's owner does not allow it) is neither healthy nor failed. A failed health check counts as
failed, and so does a machine that went back to the old version.

**What a halt does.** It stops further rings, says why on the page, and sends a "Failing commands" notification. It stays, even when
later results look better. It does **not** undo anything: machines already changed stay changed, and machines of the approved
rings that have not taken the change yet still can, because those rings are approved. To take a version back for good use **Recall…**
(or `updraftctl fleet rollout recall ID`): it approves the version's recall into the same policy file and takes this plan's host-group
pins out with it. Machines go back only on a person's word, so your key approves that in the same step, even when the server approves the policy
([why](central-control.md#going-back-to-an-older-version)). A plain `updraftctl policy recall` leaves those pins in, and agents don't move a machine whose pin names a
recalled version. **Roll back…** prepares an approved command instead; it holds only until a machine's next policy check, because the
ring stays approved. Both are separate actions. A script can't be called back.

**Override.** Going on from Halted, Waiting or Soaking takes a reason, which is kept in the plan's record with what it overrode. It
accepts the failures seen so far; one more failure in that ring, still over the guard rail, halts the rollout again.

### Versions go through the policy, scripts through commands

- **A product version** is rolled out in the approved policy (`channels.json`), because that is what agents hold themselves to at
  every check; an install command would be undone by the next one. A percentage sets the channel's `rollout_pct`, a host group
  gets a pin, and the last ring (always everyone) sets 100% and takes the pins out again. Each ring edits and approves your
  **local** policy file, and the console [publishes it](#publishing). Without a place set there, or with `updraftctl fleet rollout
  advance`, **you publish it** (commit and push the file and its `.sig`) before any machine sees the ring. The
  approval is refused when the file is not approved by the same key, when somebody changed the version or percentage since
  the last ring, when the version is recalled, when the channel already has a newer version, or when another version is still
  part-way through its own rollout (starting then would send that one to everybody). A host group is refused when some of its
  machines follow another channel, or when the channel has a platform override: a pin reaches those machines, and taking it out
  at the end would send them back.
- **A script or an OS packages job** runs once, so each ring is an approved command that names the machines no earlier ring named.
  No machine is sent the job twice. The plan carries the script it was made with, so every ring runs the same text.

Both use the agents' own rule for percentages (`Rollout::bucket`: a hash below the percentage), but not on the same input. Agents hash
their raw machine id, which never leaves the machine, so for a **version** the console can say "about 40 machines" but not which.
A script's machines are picked by the console from the hashed ids it knows. The same 5% is therefore a different 5% in the two.

### Publishing

**Keys, GitHub token** has the GitHub token that the *fleet server* fetches releases with. It is another one than the token below, and nobody can read it back.

**Settings, Publishing** says where approved policies go: **By hand** (the default), **A folder** your web server hands out, or
**GitHub**. After a ring or a recall is approved, the console puts `channels.json` and its `.sig` there, reads them back and compares.

- **Before approving** it looks at what is published. If that is not the policy you are about to edit, nothing is approved. Your
  working copy of a policy on GitHub is brought up to date by itself; look at the rollout again, then approve.
- **A newer policy is never replaced**, nor a different one with the same serial. Two people who publish in the very same second
  are the exception: the later one wins.
- **If publishing fails after approving**, the notice says so and the ring stays approved. **Publish again** puts the same files there;
  nothing is approved twice. If somebody else published in between, the ring is taken back, your file becomes theirs,
  and you approve the ring again.
- A folder that is missing (a share that is not connected) is an error; it is not created.
- The GitHub token needs write access to the contents of that repository only. It is kept in the system's secret store, not in the settings.
  `updraftctl` uses the same one (`updraftctl key github`). Your approval key is never sent.

After an approved release the packager offers **Start rollout…** with the product and version filled in.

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
server's; `mark` is its newest report when the ring was approved.

## Second approvals

The [trust file](approval-keys.md#two-people) can name actions that need the approvals of two people.

For such an action the review has **Waits for a second approval** ticked and its last button reads
**Approve first**. Stop, Pause, Resume and the VM buttons do the same when the file says they need two. The command then
shows on the Rollouts page under **Waiting**, for everyone who uses the server, with its action,
targets, who approved first and until when it is valid. No machine gets it yet.

![Waiting for a second approval](screenshots/rollouts-7-waiting-light.png)

Another person selects it and presses **Review…**. The review shows every field and the full script, read from the bytes the
first person approved, not from the server's description. **Approve** approves those bytes with the reviewer's key and
the command goes out; **Deny…** takes it off the list; **Cancel** leaves it. It can't be approved when the first
approval is by an *unknown key* (one not in the fleet's trust file), is not genuine, or is your own, and Return never approves.

![Review before approving](screenshots/rollouts-8-review-light.png)

Results say who approved, by their names in the trust file, or by a short key fingerprint. Both the result and the list come
through the server, so treat them as a report; the check that counts is the one each machine made.

## Scripts, downloads and install logs

**Download a file** under **Send…** takes the file's address and its identity: the SHA-256 and the size, typed in
(many mirrors publish a `SHA256SUMS`) or taken from a local copy with **From a local copy…**. Machines download it into
their owner's downloads folder only if the owner turned `downloads` on and listed the host; the file must match the
approved hash before it takes its name. Its progress shows on the Rollouts page like a script's output.

![Download a file](screenshots/send-6-fetch-light.png)

**Network boot** sends boot profiles to a boot server, a machine whose owner turned `netboot` on. They
are a form: a list of machines, and for each its MAC, name, system, files and answer file, checked as you type. **Open…** and
**Save as…** exchange the file with `updraftctl`, and **Clear all profiles** is a separate choice that has to be agreed to. On the Rollouts page the command
reads "Network boot web01, web02", and its output follows each machine from network boot to the installer's call back.
See [netboot.md](netboot.md).

![Network boot](screenshots/netboot-3-windows-light.png)

**Packages and OS updates** takes an operation (install, remove, update software, update the operating system, hold Windows
updates back, let them go, install named ones now, refresh the lists) and package names, with `name=version` to pin one. Packages and updates the
chosen machines reported are there to tick; a hold has a last day. **Update software** without names installs every waiting update. Only machines whose owner
allows it take it (`os_packages`, or `os_updates` for the operating system). The result says which version
each machine has afterwards. On the Rollouts page it reads "OS packages: install htop". See [packages.md](packages.md).

![Packages and OS updates](screenshots/send-5-packages-light.png)

**Show a message** tells the people at the machines something: a title and up to 500 characters of plain text, with your name as the one who approved it. It comes as a notification;
an urgent one opens a window that stays until it is closed. The Rollouts page counts it as *Shown* once somebody at a machine saw it: when several people use a machine, the first one counts. Not encrypted.

**Restart** asks machines to restart. Only those whose owner turned `restart` on take it, at a time the owner allows, and
the person there is warned and can put it off. It is applied once the machine has started again. See [restarts.md](restarts.md).

**Collect files** brings back files such as logs, by the names the machine's owner gave them; lists the machines reported are there to tick. Choose the command and a machine, then
**Save files…**; it takes the key that approved the command. It can also picture the screens of VMs, as **Picture** does for one VM on the Machines page;
**Show pictures** then opens them. See [collect.md](collect.md).

**Virtual machines** creates, starts, stops, suspends, resumes and deletes VMs on a VM host, a machine whose owner turned `vms` on,
and takes, goes back to and deletes their snapshots. The list is a form that shows only the fields each
operation takes. A new one is made from an empty disk, a disk image, a template, a VM the agent made or, where the host's owner allows it, any VM there. What loses something has to be agreed to, and is then valid for an hour unless you choose otherwise. **Open…** and
**Save as…** exchange the file with `updraftctl`. It reads "VMs: create lab01" on the Rollouts page, with one output line
per VM. See [vms.md](vms.md).

![Virtual machines](screenshots/vms-2-create-light.png)

**A script** has its own way: the [script editor](#script-editor), or a [staged rollout](#staged-rollouts) of a script file. The script is approved with the command. Machines run it only if their owner turned on `scripts` for its language.
The language is chosen from the file's first line, then its extension; you can change it.

### On a schedule

**On a schedule** in the script's confirmation leaves it on the machines, to run every day or on some days at a time, every so many minutes, once later, or **on particular days** that you
write in words: `the last business day at 18:00` ([the language](schedule-rules.md)). The times are each machine's own.
It has a last day, at most 366 days off. Machines keep the script, opened, in their private state folder, and check before each run that you may still have it run there. Each run is listed with its
own output. A run that was missed because the machine was off isn't reported. **Stop** ends the schedule; **Pause** holds it until somebody resumes it.

![Days in words](screenshots/schedules-8-form-light.png)

**Rollouts > Schedules** lists every script that runs by itself, however long ago it was sent: when it runs, how it stands, its next and latest run, and for whom it is. **Runs** has the
output of each run, **Machines** what each machine said last. **Pause**, **Resume** and **Stop…** are for all its machines, or for the ones you tick. A machine that hasn't answered
yet can still take the schedule while the command is valid, and can be stopped only then; the page says how many there are. **Show ended** adds those that run nowhere any more, for as long as the server keeps them.
The server's list is also `GET /admin/schedules` and `updraftctl fleet schedules`.

On **Rollouts > Commands** a script with a schedule shows its latest five runs, each with its result and output, or the latest 200 results where that is fewer. Before the first run it shows what each machine answered.

![The latest runs](screenshots/schedules-6-runs-light.png)

On the machine, the Updraft window lists them under **This computer**: their names and when each runs next, or that it is paused. The script and its output are not shown there, and nothing can be changed.
Whoever may see the updates there may see this. With an agent for the whole computer that is an administrator, and on Windows everybody who signs in: give a script a name that tells nothing private.

A schedule can't be changed in place: stop it, and use **Send again…** for a new one.

![Schedules](screenshots/schedules-1-runs-light.png)

### Script languages

One table in the code (`fleet::ScriptLanguages`) says how each language is recognised and run; the parser, the agents, the
console, `updraftctl` and this list all read it. An agent runs a language only if its owner lists the `interpreter` in
`scripts.interpreters`: a new language is never allowed by an older setting. (An agent that is taken back to a version from
before Perl, Ruby, Node.js and AppleScript does not start with one of those in its list; take them out first.)

| `interpreter` | Language | Extensions | `#!` names | Runs on | Run as | New files | Refused as |
|---|---|---|---|---|---|---|---|
| `sh` | Shell (sh) | `.sh` | `sh` | macOS, Linux, Haiku, old Mac OS X | `sh script.sh` | LF | `no-sh` |
| `bash` | Bash | `.bash` | `bash` | macOS, Linux, Haiku, old Mac OS X | `bash --noprofile --norc script.sh` | LF | `no-bash` |
| `zsh` | Zsh | `.zsh` | `zsh` | macOS, Linux, Haiku, old Mac OS X | `zsh -f script.zsh` | LF | `no-zsh` |
| `powershell` | Windows PowerShell | `.ps1` | `powershell` | Windows | `powershell -NoProfile -NonInteractive -ExecutionPolicy Bypass -File script.ps1` | LF, agent adds a UTF-8 BOM | `no-powershell` |
| `pwsh` | PowerShell 7 | `.ps1` | `pwsh` | macOS, Linux, Windows, Haiku | `pwsh -NoProfile -NonInteractive -File script.ps1` | LF, agent adds a UTF-8 BOM | `no-pwsh` |
| `cmd` | Windows batch (cmd) | `.cmd`, `.bat` | - | Windows, Windows 3.1 to 8.1 (old client) | `cmd /d /c script.cmd` | CRLF | `no-cmd` |
| `python3` | Python 3 | `.py` | `python3`, `python` | macOS, Linux, Windows, Haiku | `python3 -I script.py` | LF | `no-python` |
| `perl` | Perl | `.pl` | `perl`, `perl5` | macOS, Linux, Haiku | `perl -f script.pl` | LF | `no-perl` |
| `ruby` | Ruby | `.rb` | `ruby`, `ruby2`, `ruby3` | macOS, Linux, Haiku | `ruby --disable=rubyopt script.rb` | LF | `no-ruby` |
| `node` | JavaScript (Node.js) | `.js`, `.cjs` | `node`, `nodejs` | macOS, Linux, Windows, Haiku | `node script.cjs` | LF | `no-node` |
| `osascript` | AppleScript | `.applescript` | `osascript` | macOS, old Mac OS X, Mac OS 9 | `osascript script.applescript` | LF | `no-applescript` |

- **Recognised** by the `#!` line first, then the extension. `.ps1` is Windows PowerShell unless the first line says `pwsh`. An
  unknown `#!` program or extension is asked about, not guessed; a file with neither runs as `sh` from the command line.
- **Run** with the fixed arguments shown and never through a shell; the options of a `#!` line are not used. The interpreter is looked
  up in the system's own folders, `/usr/local/bin` and `/opt/homebrew/bin`; on Windows also in `%ProgramFiles%` (`PowerShell\7`,
  `Python3*`, `nodejs`). Perl and Ruby are not run on Windows: their usual folders can be written by other users.
- **Not installed:** the agent refuses with the code in the last column before anything runs.
- **Older agents** ignore a command in a language they do not know. They log it and cannot say so, so the machine shows as
  "No answer". An older **server** refuses to queue the command, with a reason.
- Perl and Ruby scripts whose `#!` line names another program are refused everywhere: perl would hand them to that program.
- Node.js scripts run as CommonJS (`require`, not `import`).

### Script editor

**New** on the Scripts page, **Run script…** on the Machines page (with the selected machines) or **Open in
editor** on a past script opens the editor: write or open a script, press **Run…**, confirm once, and it is approved and sent.

![Script editor](screenshots/editor-1-script-light.png) ![The confirmation](screenshots/run-0-review-light.png)

- **Tabs:** every open script has one, with its own machines, limits, output and results. **Stop…** and **Run again** are about what that tab ran.
  **New** (⌘N) and **Open…** make a tab, ⌘W closes it, ⌃Tab goes to the next (elsewhere Ctrl+Tab). A script from the console opens beside the others,
  for nobody until you choose. A square on the tab marks unsaved changes, which are asked about before the tab or the window closes.
- **Editing:** line numbers, matching brackets, find and replace (⌘F, ⌥⌘F), go to line (⌘L), indent and unindent (Tab, ⇧Tab, ⌘] and
  ⌘[), comment out (⌘/), word completion (⌃Space), zoom (⌘+, ⌘−, ⌘0), tabs or spaces. F6 leaves the text for the next control.
  **New from template** has a few short scripts per language. For Bash there is **Prepare a Linux desktop for remote control** ([desktop.md](desktop.md)).
- **The exact text.** What is approved is the text on screen in UTF-8 with the line ends shown (LF or CRLF; new batch files get
  CRLF). Nothing is trimmed or added. The one exception is the UTF-8 byte order mark the agent writes before PowerShell
  scripts; the confirmation says so. A file with mixed line ends is changed to one kind and marked as edited; one the editor
  could not give back exactly is not opened. The confirmation and the Scripts page show the text's SHA-256, `updraftctl` prints it too.
- **Warnings** (they never stop a run): Windows line ends in a shell script, a first line that names another language,
  machines whose system can't run it, invisible or direction-changing characters, and text that looks like a password.
- **Check syntax** asks the interpreter on this computer, in a mode that runs none of the script (`sh -n`, `ruby -c`, `node
  --check`, Python's and PowerShell's parsers). Perl, cmd and AppleScript have no such mode and are not checked, nor is
  PowerShell with `using` or `configuration`, which can load modules just to be read.
- **Size:** a script can be 48 KiB, and the whole command 64 KiB written as JSON (quotes and new lines take two bytes there, and
  every machine named takes room). The figure under the text is whichever is fuller.
- **Who:** chosen machines (with search, or the Machines page's selection), host groups or everyone. The line below says how many
  will run it, are offline, or have a system that can't. Whether an owner allows a language only the agent knows.
- **Confirmation:** size, language, targets, fingerprint, and a key file when none is saved. Everyone, or more than 20 machines, needs the number typed in.
  **Run again** uses the same machines; it asks again unless it is the very same script (text, arguments, checks, limit) on one
  machine where it already ran in this session. **Stage as rollout…** makes a [staged rollout](#staged-rollouts) of it.
- **While it runs:** live output per machine, **Stop…** and **Stop everywhere…** (each its own approval), and the combined results.
- **Files:** recent files and the draft of unsaved text are in `updraft-fleet/scripts` in the data folder, readable only by you. After a
  crash the editor opens every draft in a tab. A draft goes away when the text is saved or discarded.

**Scripts are always encrypted**, for the machines they go to and whoever approves them. A machine gets one only once somebody [vouched](central-control.md#machines) for it; the
confirmation names the others and offers to leave them out. See [encrypted-scripts.md](encrypted-scripts.md).

### Results

**Results** shows what a command came to on all its machines together, whatever was sent: each command on the Rollouts page, a staged
rollout as a whole (with a filter by ring), a job on the Scripts page, a command that several selected machines share (Machines
page), the editor after a run, and the notice when a command was sent or is complete. **Show the results after sending** is remembered.

![Results, grouped](screenshots/results-2-groups-light.png) ![An install with failures](screenshots/results-6-install-light.png)

- **Complete** means every machine has a final result, or can't give one any more because the command expired. Until then the
  results are marked *Partial*. For groups and "everyone" the machines are the ones the console knows now.
- **A machine that has not answered is never a success.** *No answer* says why (offline, not yet, the command expired); *Refused*
  gives the agent's code; *Unconfirmed* means the agent took an install and nothing says how it ended.
- **Summary:** counts by outcome and exit code, failed checks, and run times from the first to the last word the server had from
  each machine (so they include the delay of reporting).
- **Groups:** scripts and OS package jobs by identical output, largest group first, with the difference from the largest group on
  request. *Ignore* leaves out trailing blanks, machine names, or what follows a word you give (`serial=*, pid *`), and
  says so. Everything else is grouped by outcome, reason and version, with a machine's log beside it.
- **Machines** one by one, and **Values** as a sortable table when every machine printed one line or one JSON object.
- Output that is cut short, incomplete, removed from the server or never sent is said to be so; it is not shown as empty.
- **Installs** are judged by their log's end, else by the machine's reports, else by the version it says it has. Without
  `report.install_logs` there is no log to show, and the results say that.
- **Staged rollouts** count healthy, failed, refused and waiting exactly as the rollout does. A version's ring is by percentage, so machines
  that have not reported can't be named; they are counted as waiting and the results stay partial.
- **Copy** and **Save…** (text, CSV with one row per machine, JSON) take the machines shown. A saved file is readable only by you;
  output can hold secrets. In CSV a value that a spreadsheet would take for a formula gets a `'` in front.
- Output is kept in a private temporary folder while a view is open, not in memory.

The JSON form (`"format": "updraft-results", "version": 1`; fields may be added, and a change of meaning raises the version):

```
{ "format": "updraft-results", "version": 1, "generated": "2026-12-21T09:00:00Z", "title": "Script", "complete": true,
  "commands": [ {"id", "action", "subject", "version", "sent", "expires", "expired", "known"} ],
  "rings":    [ {"name", "healthy", "failed", "refused", "waiting" (null: not known), "waiting_estimate"} ],
  "summary":  { "machines", "finished", "outcomes": {"succeeded": 41, …}, "exit_codes": {"0": 41, …},
                "typical_seconds", "slowest_seconds", "slowest" },
  "machines": [ {"machine", "name", "command", "ring", "outcome", "finished", "code", "reason", "exit_code", "timed_out", "seconds",
                 "failed_checks", "version", "output", "stdout", "stderr"} ],
  "texts":    { "<sha-256>": "the text" } }
```

`outcome` is `succeeded`, `failed`, `refused`, `unconfirmed`, `running`, `queued`, `paused` or `no-answer`. `output` is `complete`, `empty`,
`truncated`, `incomplete`, `removed`, `logs-off`, `pending`, `fetching`, `not-fetched`, `sealed`, `unchecked`, `forged`, `opened-by-server`, `opened-by-server-part`, `unproven` or `none`. `stdout` and `stderr` are keys into `texts`, where equal
texts appear once, or null.

### Following one machine

Select a script, install or rollback command on the Rollouts page for each machine's result, exit code and checks, and
the chosen machine's whole output, streamed while it runs (stderr in the warning colour). Install logs need
`report.install_logs` on the agent. **Software** on a machine lists its last installs; the newest install's log
shows at once and follows while it is running.

![Script output](screenshots/scripts-7-command-output-light.png) ![Install log](screenshots/console-13-installs-light.png)

## Stopping, pausing and resuming work

The **Scripts** page has **Stop**, **Pause** and **Resume** for the selected job. Each one approves a `job` command for that
one machine with your key and sends it through the
server, like any other. Only the buttons that can apply are enabled: nothing for a job that has ended; Resume, not
Pause, for one the machine reports as paused; nothing for a running VM command or a package manager that is already
running (they are never cut off part-way), with a line saying why. The agent has the last word: it refuses what it
cannot do safely and says why (`not-stoppable` for a vendor installer, `cannot-pause` where the platform cannot suspend a
process), and the refusal shows under the job command on the Rollouts page.

Select several jobs to stop, pause or resume them together: one question names every job and machine, and the line beside the buttons says how many each
can apply to. The same goes for several VMs of one host.

A paused job reads **Paused** in the list, and its output stops until it is resumed. A pause lasts at most 24 hours (the
command is valid that long), then the job goes on by itself. A paused [schedule](#on-a-schedule) stays paused until it is resumed. Stop and resume commands are valid for an hour.

![Job controls](screenshots/scripts-5-several-light.png)

**Virtual machines** on a VM host lists the VMs its agent made (its `vm.<name>` facts, which need `report.telemetry`)
with what the agent last did to each, and **Start**, **Stop**, **Suspend** and **Resume** for the selected one. That is
the agent's last action, not the VM's state now: someone may have used the hypervisor since. So Suspend is offered for a
VM it started, Resume and Start for one it suspended, and all four for one whose last action is not known; the
hypervisor answers in the command's result.

**Copy…** makes up to eight new VMs from the one that is ticked. It has to be shut down. The next free name is suggested, and
the others count on from it; the network is one the host's owner named. Each copy gets a MAC address of its own. A copy with the
agent in it [joins as a new machine](vms.md#a-clone-is-a-new-machine).

![Copy](screenshots/console-14-copy-light.png)

![VM controls](screenshots/console-14-vms-light.png)

Under them are the selected VM's **snapshots** (Fusion VMs only; for a UTM VM the panel says why there are none): the ones
the agent took, with time, size then, and whether the memory is in them, and how many more there are. Give a name after you
choose **New snapshot…** to take one. **Revert…** and **Delete…** write out what is lost, and approve only after you tick "I
understand that this cannot be undone". A revert loses everything in the VM since the snapshot, powers a running VM off first
and leaves it off or suspended. A VM list with a revert in it, sent with **Send…**, asks the same. The list is what
the agent saw after its last snapshot work; "not known" until then. See [vms.md](vms.md#snapshots).

![Revert](screenshots/vms-5-review-light.png)

The CLI does the same:

```
updraftctl fleet push --server URL --key KEY --machine ID --action job --op pause --job cmd-1a2b3c4d5e6f7a8b
updraftctl fleet push ... --machine ID --action vm --op suspend --vm lab01
updraftctl fleet push ... --machine ID --action vm --op revert --vm lab01 --snapshot before-2-1-0   # asks for the name
```

[What each kind of work supports](commands.md#stopping-and-pausing).

## Machines that join, and their settings

![Joining](screenshots/joining-light.png) ![Settings](screenshots/machine-settings-light.png)

**Machines, Joining.** *New code…* makes a code for one or more machines. It is shown once, with the command for a machine on the server's network, which needs nothing else, and the one for a machine elsewhere, or *Save settings file…* writes an `agent.json` with the code in it. **Old system** makes a
`config.jsn` for a [client on an old system](old-systems.md#joining-a-fleet).

- A machine that joined with **your** code can be vouched for with one click: the console checks that its key belongs to that code. For any other, type the fingerprint that the machine itself shows (`updraftd fingerprint`).
- Vouching covers the machine's **name**. When it changes, the state says so, and **Vouch…** shows the old and the new name before it approves.
- **Shut out** takes effect at once, **Let in** undoes it. **Let join again…** is for a machine that was set up anew or copied; it needs a new code.
- Making codes needs the role operator and your own key on this computer. Vouching needs the right `enroll`, shutting out the role admin.

**Machines, Settings.** On the left for whom: all machines, a value of a [category](#the-software-page), a group, or one machine (*Add*, or **Settings** on the machine itself). A later line wins over an earlier one; *Up* and *Down* change the order of the groups.

- *Value* is what that line sets. For a single machine, *On the machine* says what it gets and from where, or **Locked there** and **Not possible there**. Below: *In force*, *On their way*, *Being tried*, *Waiting for an approval* or *Not kept* with the reason.
- *Approved by* **Server**: done when you save, for a signed-in admin. **Person**: it could run a program or change where software comes from, so somebody with the right `protected-settings` has to read and approve it (**Approve for … machines…**).

Both are behind the switch on **Machines**, which counts what waits for a person: machines to vouch for, and machines whose settings wait for an approval.

- *Vouch for … with your code…* shows the names first, and approves those that stay ticked. *Vouch for … changed names…* lists the machines whose name is not the one vouched for; there none is ticked.
- **Settings** on a machine is among its buttons and in its **⋯** menu; *For…* opens a category, a group or a machine that nothing is set for yet. Every setting is a form, a product or a VM network too, and is checked as it is typed.
- The settings of a machine show where each value comes from. A small figure marks those that a person approves.

**Operating system** in the same list keeps the firewall, the screen lock, updates, services, files, registry values and Mac preferences as set, once *These settings* is on *Keep as set*. Beside each one stands where it isn't in place; choose it for the machines and the reasons.
More: [system-settings.md](system-settings.md).

![The operating system's settings](screenshots/system-settings-light.png)

How it works: [central-control.md](central-control.md#machines).

## Looking after machines

### What a machine is
A machine's **Summary** says under **Computer** what it is called, who is signed in, its system, maker, model, serial number, processor, addresses and network cards, and where its last report came from.
The search finds all of it. A machine sends this while its `report.details` is on (**Serial number, addresses, user** in its settings).

### Local accounts

With `report.accounts` on, a machine has a tab **Accounts**: who can sign in there, who administers it, who is locked, and the last sign-ins. Choose one to **Lock…**, **Unlock…**, **Make administrator…** or
**Take administrator rights…**. A button that the machine would refuse says why. Each asks first, with the account's and the machine's name, and is approved with your key. For several machines: **Send…**, **Lock or change an account**, where you choose among the accounts they report.
**For how long** makes somebody an administrator for a time, and **Let them become administrator…** allows it beforehand: see [self-service.md](self-service.md#administrator-for-a-time).
The machine's owner has to allow it (`accounts.enabled`). [local-accounts.md](local-accounts.md) has the details.

![Accounts](screenshots/console-17-accounts-light.png)

### History

The machine's **History** tab says what changed and when the server heard of it, newest first: "acme-app: 1.2.0 to 1.3.0", "Address: Added: 10.0.0.9". It holds the system's version, names, maker, model, serial number, processor and memory, disks that came, went or
started to fail, addresses, the agent's version, security settings, products and packages of the catalogue. Not in it: free space, load, who is signed in, and programs the agent doesn't know of. A value that is missing or unknown is not a change. It starts with the machine's first report,
is kept for 400 days (`--keep-changes-days`), at most 2,000 entries per machine, and goes with the report it came from when the machine's owner switches that off. `updraftctl fleet changes --csv` gives it for all machines.

![History](screenshots/console-16-history-light.png)

### Finding machines by a condition
**Condition** in the **Filters** of **Machines** takes one condition in the [rule language](rule-language.md):
`disk.free < 10 GB and os.reboot_pending == "yes"`. Completion and error marks work as in the rule editor. The server judges it and the
page lists the machines it holds for: *7 match, 3 unknown*. A machine that has not reported what the condition asks about is counted as
"unknown" and is not listed, not even for the opposite condition. **Send…** starts a command for the selected machines.

`updraftctl fleet machines --where CONDITION` lists the same. `updraftctl fleet push --where CONDITION` prints the machines, then approves a
command that **names** them: a machine that starts to match later doesn't get it. A command holds about 220 names (more for a script);
beyond that it is refused.

### Tags and notes
**Tags and note…** gives the selected machine tags and a note; **Tags…** adds and removes tags for several at once. They are kept on the fleet server,
with who changed them last; viewers can read them. The page filters by tag, and the search also looks through notes. A tag is up to 40
lower-case letters, digits, `.`, `_` or `-`; a machine has up to 20, and a note has up to 500 characters.

Rules and conditions can ask for a tag: `tag.lab.set == true`. A machine without it is a definite no, not "unknown". Machines never
learn their tags, and one that reports a `tag.` fact itself is ignored.

Tags are the server's word, so **an approved command never targets a tag**. `updraftctl fleet push --tag lab` prints the machines that have it
now and approves their names. From the command line: `updraftctl fleet tag --add lab --machine ID` (or `--where`, `--tag`), `updraftctl fleet note`.
The server's record says which tags changed and that a note changed, not what the note says.

### Exceptions from a rule
A machine that may fail a rule for a while: on Compliance, tick it under the rule, **Except…**, a last day (a year ahead at most) and a reason. It is then
listed under **Excepted**, with who allowed it, and counts neither as failing nor as compliant. **Run fix…** and `--fail-on-noncompliant` leave it out.
What cannot be judged stays "Unknown".

An exception ends on its last day (UTC), with **End exception…**, or when the rule is deleted or its test or group changes; a new title keeps it. After that
the machine fails again and you are told as usual. The server's record says who made one, for which machine and until when, not the reason; viewers can read the reason on the page.
From the command line: `updraftctl fleet except --rule ID --machine ID --until 2027-03-01 --reason "…"`, `--end`, or without `--rule` the list.

### Compliance over time
The server keeps, for each rule and UTC day, how many machines passed, failed, were unknown or were excepted. Compliance draws the selected rule's share that passes,
Overview all rules together, once two days are known. Days the server did not run are gaps. Counts are kept for 400 days and say nothing about a machine.
A rule keeps its line when its test changes; a deleted rule's no longer counts. `GET /admin/compliance/history?rule=ID` (viewer) has the numbers.

### Waking a machine
**Wake** is on when a selected machine is Stale or Offline. It says what is missing, or approves a command for a machine on the same network that is
awake. "Sent" is all it can say: a machine that woke shows Online at its next report. Setting it up: [wake.md](wake.md).

### CSV
**Export the list…** on Machines saves the machines shown, in the order shown; **Export results…** on Compliance every rule, with a line for each machine that fails it or is excepted.
Machines that can't be judged are in the counts only. The file is readable only by you, and a field that a spreadsheet would run as a formula starts with `'`.
From the command line: `updraftctl fleet machines --csv` (also with `--where` or `--tag`) and `updraftctl fleet compliance --csv`.

### Forgetting a machine
**Forget…** appears when the selected machines are Offline. It deletes what the server keeps about them: facts and their history, what is installed, public
keys, wake addresses, tags, note and exceptions. It can't be undone, so it needs an admin's sign-in. Install reports and
command results stay, because staged rollouts are judged from them, and so do **script output, install logs** and the server's record; the `--keep-…-days` limits remove
those. The machine no longer counts in the version summary.

Nothing is sent to the machine. Its key counts for nothing any more: to come back it has to join with a new code, and then starts without its tags, note and exceptions. From the
command line, signed in as an admin: `updraftctl fleet forget ID`.

## Compliance

A rule is `<fact> <operator> <value>`, optionally for one host group. Agents report facts, never verdicts; a fact a machine
did not report is **Unknown**, never a pass. The editor validates with the same parser the server uses. **Export rules…**, **Import rules…** and
**Copy rules as JSON** are in its **⋯** menu; `PUT /admin/rules` imports them, too.

A rule can carry a **fix**, chosen on the editor's **Fix** tab: a script (at most 16 KiB), or an operation on packages (install, update,
remove, or update the operating system). For an operation, **Run fix…** opens **Send** with it and the failing machines filled in; for a script it opens in the script
editor with exactly the failing machines chosen; machines that are **Unknown** are left out. Nothing runs by itself. The text is
the server's copy, and so is the list of failing machines, so read both before you approve. Agents treat it as any other script:
the owner must allow scripts and the language. Viewers see that a rule has a fix, not its text. The server stores it unencrypted.
Rules for versions with known vulnerabilities come from `updraftctl fleet rules from-osv` ([vulnerabilities.md](vulnerabilities.md)).

The rule language has no words for fixes: rules made with `updraftctl fleet rules check --json` carry none, and importing them
replaces the rules with their fixes.

## Scripting

```
updraftctl fleet login --server URL --user NAME       # or --sso; the other commands use this sign-in
updraftctl fleet machines   --server URL [--json | --csv]
updraftctl fleet compliance --server URL [--json | --csv] [--fail-on-noncompliant]
updraftctl fleet push --server URL --key KEY --action install --product P --version V --group lab [--dry-run]
updraftctl fleet rollout create --server URL --product P --version V --policy-file channels.json --ring 5% --ring 25%,soak=4h --ring everyone
updraftctl fleet rollout show ID          # exit 3 when halted
updraftctl fleet rollout advance ID --key KEY [--override REASON]
updraftctl fleet rollout recall ID --key KEY            # takes the version back in every ring
updraftctl fleet push ... --action run-script --script provision.sh --check done:output-contains:READY
updraftctl fleet push ... --action run-script --script audit.py --wait --group-output   # then the combined results
updraftctl fleet results  --server URL COMMAND... [--wait [--timeout 20m]] [--format text|csv|json] [--group] [--out FILE] [--root FILE [--trust FILE]]
updraftctl fleet results  --rollout ID [--ring N]          # a staged rollout as a whole
updraftctl fleet scripts languages                                       # the table of script languages
updraftctl fleet push ... --action fetch --url https://mirror.example.com/os.iso --from-file os.iso
updraftctl fleet push ... --action netboot --profiles profiles.json --machine BOOT_SERVER
updraftctl fleet push ... --two-people        # leave it waiting for a second person
updraftctl fleet pending  --server URL
updraftctl fleet approve  ID --server URL --key KEY
updraftctl fleet deny ID --server URL
updraftctl fleet output   --server URL (--command ID | --log ID) --machine M --follow
updraftctl fleet installs --server URL --machine M
updraftctl fleet help     --server URL [--take NUMBER | --close NUMBER]     # who asked for help
updraftctl fleet push ... --action local-account --op admin --account anna --for 60    # administrator for an hour
```

`--root` and `--trust` tell `fleet results` and `fleet output` [who approved a command](encrypted-scripts.md#what-automation-approved); without them it is the root this computer knows.

`fleet results` and `push --wait` (any action) end with 0 when every machine succeeded, 3 when some failed, 4 when some did not run or never
answered, 5 when `--timeout` ended the wait, and 1 or 2 for an error or bad usage. Waiting goes on while the server restarts. Text and
CSV leave out terminal control sequences unless `--raw` is given; JSON escapes them.

Compliance rules can be written in a small typed language with highlighting, completion and strict error messages; see [rule-language.md](rule-language.md).

## Tray and notifications

The console lives in the system tray, on a Mac in the menu bar: closing the window keeps it running (Quit is in the tray
menu). On a Mac it has a Dock icon, and a place in ⌘Tab, only while one of its windows is open; its window comes back from the menu bar or by opening the app again. Its icon is a tile over three machines, the agent's a single square, so that both can run side by side on one computer. It says healthy, needs attention (with the count in the tooltip and menu), can't reach the server, or not set up.
The console tells you while it runs; for [alerts](alerts.md) without it, ask the server.
Notifications go through the tray and are announced only for changes **between polls**, never for how the fleet already was
when you connected:

| Category | Event |
|---|---|
| Machines going offline or coming back | a machine stops reporting (grouped: "12 machines stopped reporting"), or is back |
| Compliance failures | a machine starts failing a rule it passed |
| Failing commands | a command passes the 20% failure threshold, or a staged rollout halts |
| Rings ready to approve | the newest ring of a staged rollout stayed healthy, so the next one can be approved; a person still approves it |
| Finished commands | a command to more than one machine is complete, with the counts and none of the output; clicking it opens the results |
| Fleet server connection | the server becomes unreachable, or reachable again |

Settings has a switch per category and "Mute all" (also in the tray menu). The same event is not repeated within 10 minutes, and
more than 4 in a minute collapse into "N more notifications". Clicking one opens the relevant page. The agent app (`updraft`) uses
the same notifier for update ready / scheduled / complete / failed / rolled back and for losing or regaining the agent
(tray menu: Notifications…). On macOS an unsigned build may have notifications suppressed by the system; Linux needs a
notification daemon and a tray that supports `StatusNotifierItem`.

The apps have different icons: the agent is the blue arrow over air currents, the console is a teal arrow over three linked
machines. On macOS both are menu-bar apps, with a Dock icon only while a window is open.

## Accessibility and look

* Light and dark follow the system.
* Status is never colour alone: a mark has a shape and a word, the Activity log writes "Done" or "Problem".
* Every control has an accessible name; a test fails if one doesn't. Tone colours are tested for 3:1 contrast against the
  window in both modes.
* Keyboard: ⌘1…⌘9 sections, ⌘F the search of this page (of the machines, where a page has none), ⌘R refresh. In a list the arrows,
  Home, End, Page Up and Page Down go on from the selected row; ← and → move between tabs.
* What is cut off is shown in full under the pointer, and "3 min ago" with its exact time.
* When the server can't be asked, machines found by a condition, a machine's details and the Scripts page keep what was there and say
  *Not updated since 14:05*, with **Try again**.
* The console opens as it was left: the page, its tab, filters and sorting, and each window where it was.
* Screenshots: `UPDRAFT_SCREENSHOTS=dir ctest --preset mac-debug -R "quick|fleet_window|tst_send"` saves every view to `dir`, light and dark.

## Choosing instead of typing
Where the choices are known the console offers them: versions, channels, groups, packages, facts and values the machines reported, servers used
before. Files such as the approval key have **Choose…** and the last five used. Something that is not in a list can still be typed.

## Known limits

* A script or package job that needs a second approval (`require_cosign`) can't be staged; the console and `updraftctl` say so instead of approving. Version rollouts are approved policies and are not affected.
* Staged rollouts advance only by hand. The console watches (and announces a halt, or a ring that can be approved) only while it runs; `updraftctl fleet rollout
  show` looks once.
* A version ring is approved into a local policy file. With **By hand** under [Publishing](#publishing) the console cannot
  tell whether the file was published, only that nobody has reported yet.
* For a version, the console cannot name the machines of a percentage, so their number is an estimate, and the waiting machines
  of an earlier percentage are not known. A machine belongs to the ring that was open when it first tried the version.
* A command ring reaches only the machines the server knew when it was approved. One that joins later is taken along by the next
  ring; after the last ring it is not sent anything. A machine that was offline until its command expired stays waiting.
* Host groups with machines on more than one channel, or on a channel with a platform override, can't be a version ring. A group's
  machine that moves to another channel during a rollout goes back to that channel's version at the last ring (you are warned).
* **New…** on the Rollouts page stages versions and scripts without checks; **Stage as rollout…** in the script editor keeps a
  script's checks and arguments. Use `updraftctl fleet rollout create` for OS packages. Downloads, network boot and VMs can't be staged.
* There is no QR code for setting up an authenticator app: type the key or copy the link.
* What nobody tried yet is in [not-tried.md](not-tried.md).

## Past scripts

The **Scripts** page lists what the console's approved commands ran: scripts, installs, rollbacks, downloads, network boots,
OS packages and VMs (not check now, pause or resume), newest first, with the machine, the state and the exit
code. Filter it to one machine with the box at the top, or choose **Past scripts** in a machine's **⋯**
menu. Select a job to read its script, its output and its checks, with the text's SHA-256. The script is read-only and coloured
for its language; nothing is run or followed. **Open in editor** takes the exact text, arguments and checks into the
[script editor](#script-editor) and keeps the line below that says whether the text is verified.

![A past script](screenshots/scripts-1-script-light.png) ![PowerShell, dark](screenshots/scripts-2-output-dark.png)

**Names.** A script sent from a file goes by the file's name ("Script: cleanup.sh") here, under Commands and in the results. The name
is kept only on the computer that sent it, readable only by you (`script-names.json` beside the drafts), and the server is never told.
Scripts sent from elsewhere, and those of a staged rollout, are called "Script" or "Run a script".

**Where the text comes from.** The fleet server is a relay that holds no key, so what it stores is a copy of the approved
command, and the console cannot verify it. The line above the script says which it is:

- *Approved by this console*: this console approved that command in this session, and the text shown is the text it approved.
- *The server's copy*: the command was approved earlier or elsewhere. The server could have changed it; agents run only what
  they verified themselves.
- *The server's copy differs from what this console approved*: a warning; the text shown is the one this console approved.

The server keeps the list and the text for the commands it still stores (at most 500; it refuses more) and a machine's output up to
4 MiB per command; the list is `GET /admin/jobs[?machine=<id>,<id>…]` (up to 100) and the text `GET /admin/commands/<id>/script` (operators and admins).

## Security

With `"report": {"posture": true}` (its own opt-in, see [reports.md](reports.md#security-posture)) a machine's **Summary** lists its
protection settings in words: *On*, *Off*, *3 waiting*, *Unknown (no permission)*, or *Not reported* for a fact the
agent did not send. SIP and Gatekeeper are listed for Macs only. The section shows facts without judging them; compliance rules
do that, and [examples/rules/security.rules](../examples/rules/security.rules) has some to start from. `updraftctl fleet compliance`
prints the same facts as the evidence of a failing rule.

**What is no longer there.** When the server's owner limits how long it keeps data (`--keep-output-days` and the others, see
[what the server keeps](fleet-server.md#what-it-keeps)), the page says so: the output reads
*The output was removed after 30 days*, and the list says how long finished jobs are listed. The Rollouts page
and a machine's recent installs do the same. Ages for reports and commands are at least 30 days, because staged rollouts are
judged from them; for a rollout that takes longer, the server's owner sets a longer age.

## Server record

The second view of the **Activity** page lists what the server wrote down, newest first: commands sent and refused, rule changes,
script texts, output and install logs that were read, requests refused for their token, and what a sweep removed. It covers every console
and `updraftctl`, not only this one, and survives a restart. It is asked for only while the view is on screen (every 10 seconds).

It is **the server's own record**, and the line at the top says so: the console cannot verify it, and
whoever runs it can change or lose entries. It names who acted by their account. *Not checked here*
means the server was not started with the fleet's root certificate (`--root`); agents check every approval
themselves either way. The view holds the newest 500 entries; `updraftctl fleet audit --after N` reads older ones, and the server can also
send each entry to a webhook or syslog ([how](fleet-server.md#sending-the-record-on)).

![Server record](screenshots/activity-2-record-light.png)

## What a machine can't do

A machine says what its system can't do, and the console switches that off for it, with the reason beside it. It holds for **Terminal…**, **Desktop…**, **Services and logs…**, accounts, virtual machines, the actions of **Send…**, and the answer to a request for help.

| Reason | Where |
|---|---|
| *Its system is too old for this.* | [the clients for old systems](old-systems.md): terminal, services and logs, macros, accounts, packages, virtual machines, downloads, network boot, restart, waking others; the screen where theirs can't be shown |
| *Not possible with its system.* | Windows: network boot. [Haiku](haiku.md): network boot, services and logs, accounts, virtual machines. Windows before 10 (1809): the terminal |
| *Its screen can't be shared.* | the session that is open there has no way to, such as Wayland without its portal. On Linux the script template **Prepare a Linux desktop for remote control** can help |
| *The Updraft window isn't installed there.* | a server without a desktop, unless `desktop.unattended` is on |
| *It has no package manager that Updraft knows.* | Linux without one |

- **Send…** to several machines leaves out those that can't, and names them. An action that none of them can do is off in the list.
- The server refuses such a command, too, when it names only machines that can't do it. So `updraftctl` and AI clients get the reason at once.
- What a machine's owner has **switched off** isn't in here, and neither is what passes, such as a locked screen: the machine answers with that when it is asked.
- A machine that says nothing, because its agent is older than 0.39, is offered everything as before.
- **Console and machine with different versions:** where one doesn't understand the other in a session, the console names the older side, which has to be updated. A console before 0.43 can't show the screen of a machine with 0.43 or later.

## Desktop

**Desktop…** among a machine's buttons, or in its **⋯** menu, opens a window for that machine's screen. It asks first: see or control, for how
long, how long to wait for the machine, and the approval key. The person there sees the name of your account. Then it waits until the
machine has the request and the person there allowed it, and says why when either does not happen.

![Asking](screenshots/session-20-desktop-ask-light.png) ![A session, dark](screenshots/session-21-desktop-live-dark.png)

- **The bar** has the display, fit or actual size, the six-digit code the machine's banner shows too, the measured frame rate
  and round trip, the codec, Macros and End.
- **The keyboard** goes to the machine while the picture has a blue frame. Ctrl+Alt+Shift+Esc gives it back.
- **Macros** records what you do on the picture, plays it, or sends it as an approved command.
- **A machine nobody vouched for:** nothing you do is sent until you compared the code with the
  person there (or the fingerprint on the machine) and pressed **It matches**.
- **Another key than the one vouched for** ends the connection: the machine has to join again.

![Comparing](screenshots/session-24-desktop-first-light.png) ![Another key](screenshots/session-5-terminal-changed-key-light.png)

A macro is a form: its name, display and
repeats, a list of steps in the order you give them, and the fields of the chosen step, each checked as you type. Record, Open…
and Save… fill and keep the same list; positions are in percent of the display. **Send…** approves it as a command that runs without a
session, and needs none to be open. Closing a window with a live session asks first.

The server needs `--desk` and the machine's owner must allow it: see [desktop.md](desktop.md).

## Files

**Files…** on a machine opens its disks: folders at the left, the files of one in the middle, and at the right what a chosen one is and has in it. The page **Transfers** has the operations of all machines. More in [files.md](files.md).

## Services and logs

**Services and logs…** on a machine shows its services and processes, live, and searches its log there. To start, stop or end something, ask for **Look, start and stop**. **Let people restart it…** puts a service on the list of what [people there may restart](self-service.md#programs-and-services) themselves.
The machine's owner must allow it: see [manage.md](manage.md).

![Services](screenshots/manage-2-services-light.png) ![The log](screenshots/manage-5-log-dark.png)

## Terminal

**Terminal…** on a machine opens a shell there, with all the rights of its agent. When nobody has
vouched for the machine, it asks you to compare its key first.

![A terminal](screenshots/trial-terminal-dark.png)

The server needs `--desk` and the machine's owner must allow it: see [terminal.md](terminal.md).

## Load charts

With `"report": {"telemetry": true}` an agent also reports its processor load, memory and the space of the volume that holds
its state, at most once per check interval and at most hourly. The server keeps each as a numeric history of 500 points.
With `"report": {"disks": true}` the **Summary** has a group **Disks**: every local volume with its free space, and every disk with its health (*Good*, *Failing*, or *Unknown* and why).

A machine's **Summary** shows CPU and memory as small charts and the disk as a bar of
used and free space; each states its values in words. The charts show what
the machine reported and do not judge it; write a compliance rule (`cpu.percent`, `memory.used`, `disk.used`) for that.

| Fact | Meaning |
|---|---|
| `cpu.percent` | Share of the time since the agent's previous telemetry report that the processors were busy (0 to 100); left out until there are two measurements |
| `memory.used_gb`, `memory.total_gb` | Memory in use (not counting what the system can reclaim) and installed memory |
| `disk.used_gb`, `disk.total_gb` | Used space and size of the volume that holds the agent's state directory (`disk.free_gb` is its free space) |
