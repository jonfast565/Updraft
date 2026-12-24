# A terminal on a machine

From the fleet console's **Terminal** window an operator can use a shell on a machine: `bash`, `zsh`, PowerShell, with full-screen
programs, colours and history. It is off until the machine's owner turns it on. It also works where nobody is logged in and there
is no screen, because the agent itself runs the shell.

**Know what this is.** The shell has all the rights of the agent. On a machine-wide agent that is **root**, or **SYSTEM** on
Windows. Whoever may open it can do anything to the machine, so it is a setting of its own: neither `scripts` nor `desktop` turns
it on, and it is not limited by the software catalogue, `os_packages`, `downloads` or any other allowance.

## Turning it on

**On the machine**, in the agent's config, or for many machines from the [console's settings](central-control.md#settings) (`shell` needs a person's signature). To keep it off whatever the fleet says, add `"locks": ["terminal"]`:

```json
"report": {"url": "https://fleet.example.com:8444/v1/report", "commands": true},
"terminal": {"enabled": true, "max_minutes": 60}
```

| Key | Default | Meaning |
|---|---|---|
| `enabled` | `false` | Signed commands may open a terminal |
| `max_minutes` | `60` | The longest one may last (1 to 480), whatever the operator asked for |
| `shell` | `""` | The program to start, as an absolute path. Empty: the account's login shell, and on Windows PowerShell |

**On the fleet server**, the relay that screen sharing uses too: `--desk` (see [desktop.md](desktop.md#turning-it-on)).
It works over a WebSocket, server-sent events or long polling, whichever the machine and its network allow ([live.md](live.md)).
With `report.live` on in the agent's config it opens at once and not at the next report.

The signer's account needs the right `command:terminal` ([signing-keys.md](signing-keys.md)); `desktop` or `run-script` does not include it. If any action needs
two people, the machine opens **no** terminal: one person with a shell could do whatever two are wanted for. `terminal` itself can't need two, because a live
session can't wait for a second person.

## A session

1. In Machines, select one and press **Terminal…**. Choose how long, how long to wait for the machine, and the
   signing key. The console signs a `terminal` command for that one machine. The agent gets it with its next report, so a machine
   with a long `check_interval_minutes` needs a long wait. An agent from before there were terminals does not answer.
2. **Is it that machine?** When somebody [vouched](central-control.md#machines) for its key, or it joined with your own code, there is nothing to do. Otherwise the console says
   *Nobody has vouched for this machine*, and no shell runs until you press **They match**. Run this on the machine over a way in you already trust, and compare:
   `sudo updraftd fingerprint --config /etc/updraft/agent.json`. The machine waits 10 minutes. If your account may vouch, that also vouches for it, for everybody; otherwise you are asked again next time.
   The machine's **name** comes from the fleet server and is not vouched for. If in doubt, check with `hostname` before you do something that can't be undone.
3. Click the terminal to type. Every key goes there, Tab and Escape included, until you press **Ctrl+Alt+Shift+Esc**.

![Asking](screenshots/fleet-50-terminal-ask-light.png) ![A terminal](screenshots/fleet-51-terminal-live-dark.png)
![Comparing](screenshots/fleet-53-terminal-compare-light.png) ![Several lines](screenshots/fleet-54-terminal-paste-dark.png)

| | macOS | Windows, Linux |
|---|---|---|
| Copy, paste, select all | ⌘C, ⌘V, ⌘A | Ctrl+Shift+C, Ctrl+Shift+V, Ctrl+Shift+A |
| Scroll back | Shift+Page Up, or the wheel | the same |
| Select while a program uses the mouse | hold Shift | the same |

Text with a line break is shown to you before it is pasted, because a shell runs a line as soon as it is complete.

One terminal at a time can be open on a machine. The shell and what runs in it end when you press **End** or close the window, when
the shell exits, when the time is up, when the connection drops, or when either side does not answer for 12 seconds. On macOS
and Linux a program in the background can go on, as with SSH; use `nohup`, `tmux` or a service for one that must. On Windows
nothing started in it goes on. When the shell has
exited, what it showed stays in the window until you close it.

**What is recorded.** The machine's history and the command's output say who opened it, how it ended, for how long, and how many
bytes were typed and shown. **What was typed or shown is not recorded anywhere**, neither on the machine nor on the server, apart
from what the shell itself keeps, such as its history file. The Updraft app, when it runs there, tells the person at the machine
when a terminal is opened and when it ends. Nobody is asked first.

**Refusals** of the command: `terminal-off`, `cosign` (see above), `relay-host` (the relay is not on the fleet server's host), `busy`,
`no-shell`, `key` (the machine's own key can't be read), `unsupported`.

## How it is protected

The session is encrypted between the console and the agent, and the fleet server passes on only sealed messages: see
[Security audit](SECURITY-AUDIT.md#terminals-design-review-not-an-audit-of-the-code). The console treats what the machine prints as
untrusted: it can change what the terminal shows and its title, and nothing else. It cannot read or set the clipboard, and
sequences of an insane length are dropped before the terminal emulation (libvterm) sees them.
