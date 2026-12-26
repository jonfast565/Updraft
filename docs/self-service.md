# Self-service

What people can do at their own computer without fleet rights: see how it is, end a program that hangs, restart a service that an administrator listed, ask for help, and be its administrator for a time. Nobody gets an account of the console or an approval key for it.

| Setting | From the start | Level | What it does |
|---|---|---|---|
| `self_service.health` | on | everyday | shows the computer's state on **This computer** |
| `self_service.programs` | on | everyday | the page **Programs**: their own programs, to look at and to end |
| `self_service.help` | off | everyday | **Ask for help…**, and asking for administrator rights |
| `self_service.services` | none | protected | services that people may restart, by the names the machine has for them: `cups.service` on Linux |
| `self_service.admin` | nobody | protected | accounts that may become administrator without asking, each with its longest time in minutes. Needs `accounts.enabled`, too |

```json
{"self_service": {"help": true, "services": ["cups.service"], "admin": {"anna": 60}}, "accounts": {"enabled": true}}
```

An administrator changes them in the agent's window under [Settings](central-control.md#at-the-computer). `"locks": ["self_service"]` keeps them as the machine's own file says. Only the person at the machine's screen reaches any of this, not somebody signed in from elsewhere.

## How the computer is

What needs attention comes first, then each disk with its space and health, memory, processor load, how long it has been on, and whether a restart is waiting. It is looked up on the machine and sent nowhere; a sleeping disk isn't woken for it.

**The fleet's rules.** A [rule](rule-language.md) can have **Show on the computer** and a line of advice, such as "Empty the bin". A machine that fails it shows both. Only the server judges rules, so it says this in its answer to a report, and the window says as of when.
It is text and never a button. An *unknown* rule isn't shown.

## Programs and services

- **Programs** lists what runs in the person's own account. **End…** asks a program to close, **Kill…** doesn't ask it. Both ask the person first. The window does this with that person's rights and never through the agent.
- **Services** are the listed ones. The agent restarts one, at most once a minute, with the same refusals as [from the console](manage.md); the machine's history says who asked. In **Services and logs…**, **Let people restart it…** puts a service on the list of that machine.

## Asking for help

A subject, a note of up to 1,000 characters if they like, and, if they tick it, the last problems from Updraft's own history, shown first exactly as they are sent. Lines of the system's log are never sent.

- It waits on the machine while the server can't be reached. A machine can ask five times a day, and the server counts, too.
- The console shows it under **Overview, Help requests**: **Take**, **Answer…**, **Close**. `updraftctl fleet help` lists them, with `--take NUMBER` and `--close NUMBER`. Viewers see them, operators take and close them.
- An answer is an approved [message](fleet-console.md#sending-a-command), so the server can't make one up. Whoever sits at the screen sees it.
- The person sees *sent*, *taken* and *closed*. On a shared computer only the account that asked sees that.
- An [alert](alerts.md) can tell you about new ones. It names the machine and the subject, not the note.
- The server deletes them 90 days after the last thing that happened (`--keep-help-days`), and when the machine is forgotten.

## Administrator for a time

A person's own account becomes an administrator of **that one computer**, and Updraft takes the rights back. Installers, scripts and terminals then work as they do for any administrator.

| | How | Needs |
|---|---|---|
| Asked | **Ask for administrator rights…**, with a reason and a length. **Allow…** in the console is an approved command and can shorten it | `self_service.help`, `accounts.enabled`, and somebody with the right `command:local-account` |
| Allowed ahead | **Become administrator…** works at once, also offline | the account in `self_service.admin`. In the console: the machine's **Accounts** tab |
| For good, or without being asked | **Make administrator…** on the **Accounts** tab, with **For how long** | the same right; for good or for more than 7 days also [`unlimited-time`](central-control.md#rights) |

- **The end** is written down before the rights are given. So it comes after a crash, a restart, or a changed clock as well: the time the machine has been on counts, too. If taking them back fails, the agent tries again and says so.
- Who was an administrator before stays one. **End now** is in the window and in the console.
- The window and the tray show the time left. The console shows who, why, how long and who allowed it, on the machine and in its history. Alerts can tell when rights were given and when they couldn't be taken back.

**What it can't promise.** While it lasts, the person can change anything on that computer, Updraft included, and could keep a way back in. At the end the agent compares the administrators with those from before and names new ones; it can't find everything. Give it to people you would trust with the computer anyway.

**What is open.** On Linux a new sign-in, terminal window or `su -` has the rights at once, a shell from before doesn't. At the end it is the same the other way round: nothing new gets them, but **a shell that was opened meanwhile can use `sudo` until the person signs out**. Restart the machine to end that at once.
How Windows and macOS do it hasn't been tried; expect the same.

Only for local accounts, not for those of a domain or a directory, and only where the machine-wide agent runs.

## On each system

| | Health | Programs | Services | Help | Administrator |
|---|---|---|---|---|---|
| macOS, Linux, Windows 10 and later | all | all | the listed ones; Linux: systemd | yes | yes |
| Haiku | a disk's health is unknown | yes | no | yes | no: its one user is root already |
| Windows NT 3.1 to 8.1 | space, time on, rules | yes | the listed ones, with the person's own rights | yes | no |
| Windows 95 to Me | the same | yes | no | yes | no |
| Windows 3.1 | the same | those with a window; it can only ask them to close | no | yes | no |
| Mac OS X, old client | the same | yes | no | yes | no |
| Mac OS 7 to 9 | the same | yes; it can only ask them to quit | no | yes | no |
| System 6 | the same | no | no | yes | no |

Systems without separate users need no administrator rights: whoever sits there can install anything. NT to 8.1 and old Mac OS X do have administrators, but their clients change no accounts. More on the old clients: [old-systems.md](old-systems.md#self-service).

## What was tried

| Where | What |
|---|---|
| Debian 13 with systemd, in a container | health; a listed service restarted, others refused; somebody not at the screen refused; help from the socket to the server, by mail, taken, and seen by the person who asked and nobody else; 15 minutes of administrator rights, asked for and allowed ahead, with the agent killed in between and stopped when they ended |
| Windows 95 in QEMU; Mac OS 9.2 in QEMU with the PowerPC and the 68K client; the Mac OS X client on a new Mac | a program ended when asked, one with unsaved text forced (not on Mac OS 9, which can't), help written down. No server took these requests: that is tested with a made-up computer only |
| **Not tried** | anything on Windows 10 and 11, Haiku, NT, Windows 3.1, System 6, a real old Mac; administrator rights on a Mac; restarting a service on a Mac |
