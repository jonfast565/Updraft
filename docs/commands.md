# Approved commands

A command asks machines to do something now: check for updates, install or go back, run a script, download a file. A person approves it with their own key, in the console or with [`updraftctl`](updraftctl.md#sending-commands).
The fleet server only passes it on and can't make one. The one exception is [automation](central-control.md#automation), which each machine's owner has to allow.

A machine takes commands once `report.commands` is on. They come with the answer to a report: at the next check, or [within a second](live.md) with `report.live`. [Old systems](live.md#old-systems) have them within seconds.

## What there is

| Action | Does | Needs on the machine | More |
|---|---|---|---|
| `check-now`, `pause`, `resume` | looks for updates; stops and starts automatic installs | | |
| `install`, `rollback`, `uninstall` | a product to a version, back, or off the machine | | [below](#installing-by-command) |
| `run-script` | runs a script | `scripts` | [below](#scripts) |
| `message` | shows a text to the people there | `messages`, on from the start | [below](#messages) |
| `fetch` | downloads a file | `downloads` | [below](#downloads) |
| `job` | stops, pauses or resumes such work | | [below](#stopping-and-pausing) |
| `packages` | system packages, and the system's own updates | a grant; `os_updates` | [packages.md](packages.md) |
| `restart` | restarts the machine | `restart` | [restarts.md](restarts.md) |
| `collect` | brings back listed files | `collect` | [collect.md](collect.md) |
| `files` | opens the machine's files | `files` | [files.md](files.md) |
| `file-job` | sends, gets, copies, moves and deletes files | `files` | [files.md](files.md) |
| `local-account` | locks accounts, makes administrators | `accounts` | [local-accounts.md](local-accounts.md) |
| `desktop`, `macro` | shows and controls the screen | `desktop` | [desktop.md](desktop.md) |
| `terminal` | opens a shell | `terminal` | [terminal.md](terminal.md) |
| `manage` | services, processes and the log | `manage` | [manage.md](manage.md) |
| `vm` | makes and runs virtual machines, pauses [build pools](build-pool.md) | `vms` | [vms.md](vms.md) |
| `netboot` | installs machines over the network | `netboot` | [netboot.md](netboot.md) |
| `wake` | wakes others | `wake.send` | [wake.md](wake.md) |

## What a machine checks

In this order: the signature, whether that account may approve this, when the command ends, its number (each account's must grow), and whether this machine is meant: all, some by number, or a group. Then what its owner allows.

It answers `applied`, `refused` or `failed`, with a short word for the reason. About approvals these are `no-trust-file`, `unknown-key`, `certificate-ended`, `clock-wrong`, `bad-signature`, `not-allowed`, `cosign-missing`, `serial-ahead` and
`automation-off`: [what each means](approval-keys.md#what-a-machine-says-when-it-refuses). Results name the keys that approved, never people.

**Two people.** The trust file can say which actions need two. The first sends with `--two-people`, the second approves with `updraftctl fleet approve ID` or in the console. Both approve the same bytes: [approval-keys.md](approval-keys.md#two-people).

## Installing by command

The install goes the usual way: health check, going back, recalls. While the machine is paused or outside its window it is refused, unless the command sets `override_window`.
**It doesn't outlive the policy:** the next check brings the machine back to what the policy says. To make it last, change the policy: [updraftctl.md](updraftctl.md#the-policy).

## Scripts

A script in one of [these languages](fleet-console.md#script-languages), up to 48 KiB, with arguments, a time limit (up to 4 hours) and named checks:

| Check | Passes when |
|---|---|
| `exit-code N` | it ended with N |
| `output-contains TEXT` | its output has the text |
| `file-exists /abs/path` | the file is there |
| `program /abs/path [args]` | that program ends with 0 |

```json
"scripts": {"enabled": true, "interpreters": ["sh"], "max_output_kib": 1024}
```

- It runs with the agent's rights, one at a time, in a clean environment and a private folder. `UPDRAFT_DOWNLOADS` names the folder that [downloads](#downloads) go to.
- The whole output goes to the server, at least every 2 seconds, up to `max_output_kib`. **It can hold anything the script prints:** allow scripts only where you may collect that.
- `applied` means that it ended with 0 and every check passed. Otherwise `failed` with `exit`, `check`, `timeout`, `cancelled`, `crash` or `start`. Refusals are `scripts-off`, `interpreter`, and a word such as `no-perl` when that language isn't installed.
- Only the machines and whoever approves can read script and output, not the fleet server. That needs a machine whose key somebody vouched for. `clear-text` and `sealed-key` are its refusals: [encrypted-scripts.md](encrypted-scripts.md).

**On a schedule.** With `--at 03:00 --on mon,fri`, `--every 60` or `--when "the last business day at 18:00"` ([days in words](schedule-rules.md)), and `--until`, the machine keeps the script and runs it by itself, in its own time, for at most 366 days.
If it was off, it catches up within `--catch-up` minutes. Each run has a result of its own, and the approver's right is checked again before each. **Stop**, **Pause** and **Resume** work on it, too.

## Messages

`updraftctl fleet push --action message --title "Printer moved" --text "…" [--urgent]`, or **Send…** in the console. The people at the machines see it with the name of who approved it; there are no links and no formatting.
An urgent one stays until somebody closes it. The result is `queued`, then `shown`, or `not-shown` when nobody saw it in time. `"messages": {"enabled": false}` refuses them (`messages-off`). **The fleet server can read a message.**

## Downloads

`fetch` brings a file, such as an ISO, to a machine. The command has its name, its https address, its SHA-256 and its size.

```json
"downloads": {"enabled": true, "hosts": ["mirror.example.com"], "dir": "/srv/isos", "max_gib": 64}
```

- The address and every redirect have to be on `hosts`. The command never names a folder.
- One downloads at a time and up to 32 wait (`queued`, then `busy`). The queue survives a restart, and a broken download goes on where it stopped. `max_bytes_per_sec` limits it. The maintenance window and metered lines don't hold it back.
- The file gets its name only once the approved hash fits. If one of that name is there, it stays: `present` when it is the same, `exists` when it isn't.
- Refusals: `downloads-off`, `host`, `size`. Failures: `hash`, `size`, `host`, `network`, `io` and `disk` (the file's size and 1 GiB more have to be free).

## Stopping and pausing

A `job` command names an earlier command and stops, pauses or resumes its work. It allows nothing new, and the machine has the last word.

| Work | Stop | Pause and resume |
|---|---|---|
| A running script | yes, with everything it started | yes. Its time limit stands still |
| A download | yes; what is there is kept | yes, it goes on where it was |
| An install or rollback of a package | yes: everything it changed is undone | yes, between two steps |
| A vendor's installer, Updraft's own update, a health check | no | no |
| Running system packages or a `vm` command | no, they are never cut off half-way | no |
| Whatever waits its turn | yes | yes |

- A pause ends when it is resumed or its command ends, after 24 hours at the latest. Then the work goes on by itself. A restart of the agent ends it, too.
- `applied` with `pending` means that it happens at the next safe point. Refusals: `no-job`, `not-stoppable`, `not-pausable`, `cannot-pause`, `already-paused`, `not-paused`.
- The console offers this for a running install only when the machine sends [install logs](reports.md#install-logs); `updraftctl` always does.
- **At the machine** the same is under *Working* in the agent's window, and `updraftctl agent work`, `stop`, `pause-work` and `resume-work`. It takes an administrator or the agent's own user.

![Paused work](screenshots/agent-paused-light.png)

A VM itself is suspended and resumed with a `vm` command: [vms.md](vms.md#the-command).
