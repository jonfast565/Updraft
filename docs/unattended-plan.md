# Plan: screen sharing on servers nobody sits at

**Steps 1, 3 and 4 are built** as suggested (one switch, a person signs it); [desktop.md](desktop.md#screens-nobody-sits-at) says how it works and what was tried. Still open: without a monitor (2), a trial on a Mac (4), and the settings (5).

**The aim:** open the screen of a machine in the basement from the fleet app: nobody there to press Allow, nobody signed in, perhaps no monitor.
**The rule:** nobody has to be there, but it is still a person's signed command, on a machine whose settings allow it, and it is written down.

## What happened before

| Situation | Before |
|---|---|
| Somebody is signed in, the question is on | They must press Allow |
| Somebody is signed in, the question is off | **Starts at once.** Settings, Remote desktop, **Ask the person there**: for one machine or many, from the fleet app. A test covers this, and that a lock in the machine's own file (`"locks": ["desktop.ask"]`) wins |
| Signed in, but the Updraft app is closed | The agent opens it. Tried in tests only |
| The screen is locked | Refused, and a running session ends |
| Nobody is signed in | Refused |
| Windows asks for an administrator (UAC) | The picture stands still and takes no input |
| No monitor | Never tried |

The question can only be turned off where the agent runs for the whole machine. An agent that runs as the user always asks.

## The new setting

**Without anybody there** (`desktop.unattended`), under Remote desktop, off by default. With it on, a session may:

- start and go on at the sign-in screen and a locked screen;
- on Windows, show UAC's prompt and take input there;
- start without the question.

Whoever can answer UAC's prompt can do anything on that machine. So this is a **protected** setting: a person signs it, the server's own account can't. The machine's owner can lock it.

What stays: the signed command and its right, the time limit, the history, the red banner while somebody is signed in, and End. New: when a session signed somebody in or unlocked the screen, the screen is locked when the session ends, also when the line drops.

No password is stored or sent by Updraft. You type it at the machine's sign-in screen, as if you stood there. It is encrypted from console to machine like every other key, and only the number of keys is written down.

## How it works on each system

The part that sees the screen moves out of the app of whoever is signed in, into a helper the agent starts for one session and stops after it.

| System | How | Doubts to settle first |
|---|---|---|
| Windows | The service starts the helper as the system in the console's session. It follows the desktop that takes input: the person's, the lock screen, UAC. A **Ctrl+Alt+Del** button, which only a service may press | Whether capture works on the sign-in screen with each display driver |
| Linux | As root: the picture from the kernel's display (KMS), input through `uinput`. Works before sign-in, on X11 and Wayland, and needs no dialog | NVIDIA's driver; kernels that lock this down |
| macOS | A helper at the login window | Somebody must allow Screen Recording once, at the machine or over another way in. With FileVault, nothing of ours runs after a restart until the disk is unlocked |
| Haiku | Has no sign-in screen; works as it is | |
| Old clients | Windows 95 to Me, Mac OS 9: only the question can be off, as today. NT's service has no screen | Stays so, and is said in `old-systems.md` |

## No monitor

- **Windows and Linux** may show nothing, or one small screen, without a monitor. First we find out what a real machine does.
- If that isn't enough: a plug that pretends to be a monitor (a few dollars, no software), or a virtual display. On Windows that is a driver, which Microsoft has to sign.
- A Linux server without a desktop has nothing to show. That is what **Terminal** is for.

## Everything else from the fleet app

Most of it can be set there already, for one machine or all: scripts, terminals, screen sharing, restarts, system updates, software, virtual machines, schedules, reports. Turning scripts on runs none: each still needs a person's signature.

What still needs a hand on the machine's own file, and what I suggest:

| Setting | Suggestion |
|---|---|
| Proxy | Open up, protected. On trial like every setting: a machine that no longer reaches its server goes back by itself |
| Token for GitHub or another source | Open up, protected, and encrypted for each machine, so the server never reads it |
| Address of GitHub's API (for a company's own) | Open up, protected |
| Proxmox: node, storage, pool, token | Open up, protected; the token encrypted as above |
| Where VirtualBox, QEMU, Tart and the like are | Open up, protected: it names programs that run with all rights |
| Starting computers over the network (`netboot`) | Open up, protected |
| The server's address | Not by hand: it comes with [finding each other](discovery-plan.md), where the server has to prove itself |
| Which fleet it trusts (`root_certificate`), its locks | **Stay local.** Whoever could change these remotely could take the machine over, or take the owner's No away |
| Its name for the server, folders, scope, the agent's own programs | **Stay local.** Nothing to administer; a wrong value only breaks the agent |

A machine that joins gets what is set for all machines and for its groups by itself, as far as the server may sign it: scripts, terminals, screen sharing and the question. Protected settings are signed for each machine, so for a new one they wait until a person has signed them in the console.

## Order

1. **Windows: locked screen, sign-in screen, UAC, Ctrl+Alt+Del.** Tried in the virtual machine, restart included.
2. **Without a monitor**, on one of your real machines.
3. **Linux.**
4. **macOS**, as far as the system lets us.
5. **The settings above.** They need none of the other steps, so they can come first.

Each step has its tests, its lines in `desktop.md` and `SECURITY-AUDIT.md` (which today promise that the sign-in screen is never shown), and works by itself.

## For you to decide

1. **One switch for all of it?** I suggest yes: locked screen, sign-in and UAC together. A session that stops at UAC is little use for administration.
2. **A person must sign it?** I suggest yes. You sign once in the console for all the servers you have, and again when a new one joins.
3. **What do the machines downstairs run, and do they have a graphics output?** That decides whether step 2 or 3 matters more.
