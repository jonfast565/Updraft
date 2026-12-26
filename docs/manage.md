# Services, processes and the log

**Services and logs…** on a machine shows, live, which services it runs, its processes, and its system log, and starts, stops or ends them. It is off until the machine's owner turns it on.

## Turning it on

In the machine's agent config, or for many machines from the [console's settings](central-control.md#settings). `"locks": ["manage"]` keeps it as the file says.

```json
"report": {"url": "https://fleet.example.com:8444/v1/report", "commands": true},
"manage": {"enabled": true, "control": false, "max_minutes": 60}
```

| Key | Default | Meaning |
|---|---|---|
| `enabled` | `false` | Approved commands may open it, to look |
| `control` | `false` | They may also start, stop and restart services, change whether one starts with the system, and end processes |
| `max_minutes` | `60` | The longest a session may last (1 or more; over 480, whoever approves needs the right [`unlimited-time`](central-control.md#rights)), whatever was asked for |

The fleet server needs `--desk`, the relay that terminals use too. The approver's account needs the right `command:manage`; `command:terminal`, `command:desktop` and `run-script` don't include it.

**Two people.** Where any action needs two people's approvals, one person may only look: a machine refuses *Look, start and stop* with `cosign`. `manage` itself can't need two, because a live session can't wait for a second person.

## A session

Choose **Only look** (the default) or **Look, start and stop**. The machine is checked as for a [terminal](terminal.md#a-session): by its vouched key, or by comparing its fingerprint. Nobody at the
machine is asked, but they are told, and one session at a time can be open. What was asked for and not allowed is refused; it is never quietly less.

| Tab | Shows | Can do |
|---|---|---|
| Services | name, state, whether it starts with the system, description; again every 10 seconds | start, stop, restart, start with the system or not, its lines in the log |
| Processes | name, CPU, memory, user, number, command; again every 3 seconds | end, kill |
| Log | the newest lines that match | search |

- Whatever interrupts something asks first. Afterwards the machine looks again and says what became of it: a service that ended right after its start, or came back after it was stopped, is not a success.
- A process is ended by its number **and** the time it started, so a number that was given to another one meanwhile hits nothing.
- **Let people restart it…** lets whoever sits at that machine [restart this service](self-service.md#programs-and-services) themselves.
- The agent's own service and process, and those the system can't do without (on Linux the journal, D-Bus, logind and udev; all of Apple's on a Mac), can't be stopped here.
- CPU is worked out from two looks, so it is empty at first. 100 % is all cores.

### The log is searched, not copied

The machine searches its own log and sends only the newest lines that match: 200, or 2,000 with **Show more**. Choose the level (errors only, from the start), how far back (up to 30 days), the
source, and words in the text. While it searches, a bar shows how far back it is, and **Stop** ends the search with what was found. After 45 seconds it ends by itself and says how far back it came: whether older lines match is then not known.
**Follow** also shows new lines as they are written.

## On each system

| | Services | Log |
|---|---|---|
| Linux | systemd's, by `systemctl` | the journal, by `journalctl` |
| macOS | launchd's, by `launchctl`. One with `KeepAlive` comes back when it is stopped, and the console says so | the unified log, by `log`. It is large: a search far back takes long. Between the past and what is followed, up to a second can be missing |
| Windows | the Service Control Manager's | the Event Log: Application and System |
| Linux without systemd, Haiku | not known | not known |
| [Old systems](old-systems.md) | refused with `old-system` | the same |

An agent of one user sees that user's services, and of the log what that user may read.

## What is written down

- **On the machine**, in the agent's history: who opened it, each thing done with its result, and the end.
- **On the fleet server:** that it was opened, by whom, how long it was, and how it ended.
- **Nowhere:** command lines, log lines and what was searched for. They can hold passwords. They exist only inside the session, which is encrypted from the machine to the console; the relay can't read it.

Refusals: `manage-off`, `manage-control-off`, `cosign`, `relay-host`, `busy`, `unsupported`, `key`.

## What Updraft itself writes to disk

Updraft never changes what the operating system logs or how long it keeps it. Its own record is small on purpose:

| What | Kept |
|---|---|
| The agent's history | errors, and always what was done to the machine and by whom (installs, commands, sessions, accounts, trust). `"log": {"level": "warning"}` or `"info"` writes down more, such as a failed check for updates or why one is held back. At most 5,000 lines |
| The agent's and fleet server's output file on a Mac (`updraftd.log`, `server.log`) | past 1 MiB, only the newest 256 KiB stay |
| The same on Linux | in the journal, which has limits of its own (`SystemMaxUse=` in `journald.conf`) |
| The same on Windows and Haiku, and all clients for old systems | nothing is written |
| The fleet server's record and results | as long as its `--keep-…-days` options say |
