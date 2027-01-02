# The files of a machine

Look around on a machine's disks from the console, and copy files both ways. It is off until the machine's owner turns it on.

| | Files window | Command `file-job` |
|---|---|---|
| For | one machine that is on | one or many machines, also ones that are off |
| Can | look around, search, look into a file, and every operation | every operation |
| Where | **Files…** on a machine | **Send… > Files**, **New…** on the page **Transfers**, [`updraftctl`](#with-updraftctl) |
| Right | `command:files` | `command:file-job` |

The operations are get, send, copy, move, new folder, rename and delete. Each takes several files, and folders with all that is in them.

## Turning it on

In the machine's agent config, or for many machines from the [console's settings](central-control.md#settings). `"locks": ["files"]` keeps it as the file says.

```json
"files": {"enabled": true, "change": false, "folders": [], "at_once": 4, "max_minutes": 60, "max_gib": 16}
```

| Key | Default | Meaning |
|---|---|---|
| `enabled` | `false` | look and get |
| `change` | `false` | everything else |
| `folders` | none | only what is in these folders. None: every disk |
| `at_once` | `4` | operations beside each other, 1 to 16 |
| `max_minutes` | `60` | the longest session of a Files window |
| `max_gib` | `16` | the largest operation |

**The agent usually runs as root or SYSTEM.** Who may look sees every file, password files too; who may change can take the machine over. So the fleet can set the first three only with a person's approval.

The fleet server needs `--desk` for the window, the relay that terminals use too, and `--files-dir FOLDER` for commands that send or get. It keeps at most `--files-limit` GiB there (20).

**People only**, with one exception: [automation](central-control.md#automation) may send into and get out of the one folder that the machine's owner named for it (`automation.build_folder`). The server's approver may do nothing here, and an [AI client](mcp.md) has no tool for it. Where any action needs two people, one person may only look and get; `file-job` can itself be one that needs two.

## What is never touched

- **Updraft's own folders**: its keys, settings and records, whatever path or link leads there.
- **A link is shown, and never followed.** Each folder on the way is opened by itself, so nobody can put a link in between. Below a folder in `folders` no link counts as a way, on no system. On Windows this is checked by path: whoever can already change a folder there could swap it in that moment.
- Devices, pipes and folders like `/proc`.
- The system's own folders and the top of a disk can't be deleted, moved or renamed.

## How it copies

- A file that arrives is written beside its place under another name, compared with its SHA-256, and only then gets its name. Nothing half done ever has the real name.
- A file that is there is replaced only when that was chosen. It keeps its owner and its permissions. A new one can't be executed.
- Before it starts, the machine makes sure that the size and 1 GiB more are free.
- **Deleting is for good.** There is no trash. The window says how much it is first.
- A transfer that broke goes on where it stopped, also after a restart of the machine, when size, date and content still fit.
- What comes from a machine gets a name this computer can have, and the system's mark for files from elsewhere.

## The queue

Every operation waits in one queue on the machine, whoever asked for it: `at_once` run, up to 1,000 wait. One place is kept for small ones, below 1 MiB. Two on the same file or folder never run together.

- **Transfers** in the console shows each machine with a bar, and below it a bar for each operation. It is the same view for one machine, for many, and for one command.
- Pause, resume and remove work there, in an open Files window at once, else as a `job` command. Who may only look can remove only their own.
- When a Files window closes, copying and deleting on the machine go on. What goes to or from that computer waits 24 hours for its next session.
- What is over stays listed for a day.

## Whoever sits there

They aren't asked. They are told when somebody opens their files and when that ends. Their Updraft lists each operation on its page **Files**, where they can pause and stop it. The machine's history has every file that was looked into, got or changed, and by whom.

## Many machines

A path may begin with a place that each system fills in, so that one command fits all:

| | Mac | Linux | Windows | Haiku |
|---|---|---|---|---|
| `{programs}` | `/Applications` | `/opt` | `C:\Program Files` | `/boot/system/apps` |
| `{people}` | `/Users` | `/home` | `C:\Users` | `/boot/home` |
| `{shared}` | `/Users/Shared` | `/srv` | `C:\Users\Public` | none |
| `{settings}` | `/Library/Application Support` | `/etc` | `C:\ProgramData` | `/boot/system/settings` |
| `{logs}` | `/Library/Logs` | `/var/log` | `C:\Windows\Logs` | `/boot/system/var/log` |
| `{temp}` | `/private/tmp` | `/tmp` | `C:\Windows\Temp` | `/boot/system/cache/tmp` |

One command reaches up to 256 machines. What they send is saved with **Save files…**, in a folder for each machine.

## With updraftctl

```
updraftctl fleet push --server URL --action file-job --machine M --send report.pdf --to "{shared}"
updraftctl fleet push --server URL --action file-job --group office --get "{logs}/app.log"
updraftctl fleet files --server URL --command ID --out FOLDER      # what came
updraftctl fleet file-queue --server URL --machine M               # what it has to do
updraftctl fleet push --server URL --action job --machine M --operation 12 --op stop
```

`--copy`, `--move`, `--make-folder`, `--rename` and `--delete` do the rest; `--replace` replaces. Looking around needs the console.

## What the server knows

**No name, path or content.** A session is encrypted from the machine to the console. For a command, the files are encrypted once on the sender's computer, and key, names and paths go to each machine in a letter of its own. That needs the machine's [vouched](central-control.md#machines) key. What comes back is encrypted for whoever approved. What [automation](central-control.md#automation) sends is the exception: the server can read that.

It does see who did it, when, on which machines, how large it was, how far it is, and how it ended.

Files that no command named are removed after 24 hours, all others after 7 days.

## On old systems

[Their clients](old-systems.md#files) do all of it, one operation after another. The window has [the same kind of line](live.md#the-line-of-an-old-client) as their screen.

## When it refuses

| | |
|---|---|
| `files-off`, `files-change-off` | its owner hasn't allowed it |
| `build-folder-off`, `build-folder` | [no person approved it](central-control.md#automation): its owner has named no folder for that, or it is something else than sending into it and getting out of it |
| `cosign` | this needs a second person |
| `own`, `not-listed`, `system-folder`, `volume` | [never touched](#what-is-never-touched), or not in `folders` |
| `no-place` | this system has no such `{place}` |
| `full`, `name`, `same` | not enough room; this system can't have such a name; from and to are the same |
| `exists`, `gone`, `permission`, `in-use`, `link`, `special` | there is one already; it isn't there any more; the system doesn't let the agent; another program has it; it is a link; it isn't an ordinary file |
