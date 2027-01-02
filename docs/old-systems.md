# Updraft on old systems

Small clients for computers the agent cannot run on. They share the approved formats, the policy rules and most of their code
(`libs/legacy`) with the agent. Each has a window of its system's own controls; what it shows and allows is the same everywhere (`legacy::Contents`).
Their windows have a fixed layout with tabs, so there is no sidebar to fold and no edge to pull, and texts have the system's own sizes.

| System | Program | Platform | Runs | State |
|---|---|---|---|---|
| Windows 95, 98, Me | `updraft9x.exe`, window `Updraft.exe` (`apps/updraft9x`) | `windows9x-x86` | Updraft packages, `.exe` and `.msi` installers, `.bat` | tested on Windows 95 (4.00.950 B). **98 and Me not tried** |
| Windows 3.1, 3.11 | the same, run by small 16-bit programs: `updraft3.exe`, window `updrwin3.exe`. [How](#windows-31) | `windows9x-x86` | Updraft packages, 16-bit `.exe` installers, `.bat` | tested on 3.1 in an emulator, over a network, too. **3.11 and real computers not tried** |
| Windows NT 3.1 to 8.1 | `updraftnt.exe`, window `Updraft.exe` (`apps/updraft9x`, built in `nt/`) | `windowsnt-x86` | as Windows 95, and `.cmd` | **built, never run**: there is no such computer here |
| Mac OS 7.1.2 to 9 (PowerPC) | `Updraft` (`apps/updraft-macos9`) | `macos9-ppc` | Updraft packages, applications in StuffIt archives (`.sit`), installers as MacBinary (`.bin`), `.applescript` | tested on 9.2 in QEMU. **Older ones not tried** |
| System 6.0.4 to Mac OS 8.1 (68K) | the same source, built for 68K | `macos9-m68k` | the same; on System 6 no `.applescript` and no `.bin` | tested on Mac OS 9.2, which runs 68K programs, also as a member of a fleet. **Never run on a 68K Mac, System 6 or System 7** |
| Mac OS X 10.9 and later (Intel) | `updraft-client`, window `Updraft.app` (`apps/updraft-macosx`) | `macosx-x86` | Updraft packages, `.pkg`, applications in `.sit` and `.dmg`, `.sh`, `.applescript` | tested **only under Rosetta** on a new Mac |
| Mac OS X 10.4 to 10.8 (PowerPC, Intel) | the same | `macosx-ppc`, `macosx-x86` | the same | written, **not built yet**: needs Apple's old SDK |
| RISC OS 5 (32-bit ARM) | `!Updraft` (`apps/updraft-riscos`). [How](#risc-os) | `riscos-arm` | Updraft packages | tested on 5.30 in QEMU. **Never run on a real Raspberry Pi** |

RISC OS 5 isn't old, but it has no Qt, no users and no preemptive multitasking for programs with windows, so it belongs here and not with the agent.

Everything newer runs the agent: Windows 10 and later, Macs with Apple silicon, Linux. Windows 7, 8 and 8.1 are here because the Qt 6 of the agent's window needs
Windows 10. Windows RT (8 on ARM) is out: it starts no programs but Microsoft's.

Nothing older works: Windows 1 and 2 and System 1 to 5 have neither the memory nor the system calls. And **Windows 3.0**, judged from how the client is built, not from a trial:

- The programs that run the client on 3.1 use parts of Windows that came with 3.1: `TOOLHELP.DLL`, the common dialogs and DDEML.
- So: if it has a 386, update such a computer to 3.1. What the client needs is in the table below.

### What the oldest ones need

| System | Needs |
|---|---|
| Windows 3.1 | a 386 in enhanced mode, about 8 MB of memory, 25 MB free on the disk; for updates from a network TCP/IP with a `WINSOCK.DLL`. No Win32s |
| NT 3.1, 3.5 | nothing more, but the window needs the `COMCTL32.DLL` of NT 3.51. Without it there are the client's commands and its service |
| System 7 on 68K | any processor, 4 MB of memory for Updraft (2 MB at least). [A 68000 with 8 MHz is slow](#slow-computers), and too slow to show its screen |
| System 6 | 6.0.4 or later, any processor, the same memory, MacTCP for updates from a network |
| RISC OS 5 | a processor with VFPv3: Raspberry Pi 2 and later, BeagleBoard, PandaBoard, not the first Pi or the Zero; 24 MB of memory for Updraft; the modules SharedUnixLibrary and ARMEABISupport, which PackMan has |

These numbers come from how the programs are built, not from such computers.

## Installing

One file for each kind of system. Only Updraft itself is in it; Updraft Fleet needs a newer computer. The `.zip` files with the programs alone are still there, for putting them in place by hand ([Using them](#using-them)).

| System | Installer | Puts Updraft into | Checks |
|---|---|---|---|
| Windows 95, 98, Me, NT 3.1 to 4 | `Updraft-Setup-<version>-windows-95-to-nt4.exe` (`SETUP.EXE` below) | `C:\Program Files\Updraft`, before Windows 95 `C:\UPDRAFT` | at every start, and while its window or icon is there [every hour and when the fleet has something](#commands); on NT with its service, always |
| Windows 3.1 | `Updraft-Setup-<version>-windows-3.1.exe` (`SETUP.EXE` below, too) | `C:\UPDRAFT` | at every start |
| Windows 2000 to 8.1 | `Updraft-<version>-windows-2000-to-8.1.msi` | `%ProgramFiles%\Updraft` | with its service, every hour and when the fleet has something |
| System 6 to Mac OS 9 | `Updraft-Installer-<version>-….bin`, one for PowerPC and one for 68K | the folder Updraft in a disk's Applications folder, or on the disk itself | at every start, with an alias in Startup Items |
| Mac OS X 10.9 and later, Intel | `Updraft-<version>-macosx-intel.pkg` | `/Library/Application Support/Updraft`, the window in Applications | every hour and when the fleet has something |
| RISC OS 5 | none: open `Updraft-<version>-riscos-5.zip` and drag `!Updraft` to where your applications are | that place | when it opens, every hour and when the fleet has something, with *Start with the Desktop* in the menu of its icon |

[Windows 95](screenshots/setup-windows95.png), [Windows 3.1](screenshots/setup-windows31.png), [Mac OS 9](screenshots/setup-macos9.png), [Mac OS X](screenshots/setup-macosx.png).

Old disks take short names only: call the files `SETUP.EXE` and, on a Mac, anything up to 31 characters.

**`SETUP.EXE` and Updraft Installer** have the same pages (`legacy::Installation`): Welcome, Folder, Options, Ready, Installing, Finished.

- They first check what is in them against its SHA-256: a damaged package says so and installs nothing. That finds damage, not a forgery. On a 68K Mac the installer's own program isn't covered: it is in the resource fork.
- An Updraft that is there is updated where it is. Settings, history and the place in the fleet stay. An older version over a newer one is refused.
- **Join a fleet** takes the fleet's `config.jsn`. One beside the installer is offered, and its fingerprint is shown before anything happens. On a computer that has settings it isn't chosen by itself.
- A folder with other files in it is refused.
- All or nothing: when a step fails, everything is as before.
- Uninstalling leaves the settings and the history, unless you tick that they go, too. What Updraft installed stays.
- While it works there is a bar for the file and one for everything. NT 3.1 and 3.5 have no progress bar: there only the words change.
- **`install.log`**, in Updraft's folder, says what was done: folders, files, shortcuts, registry values, and how it ended. When it fails, or after uninstalling, it is in the folder for temporary files, on a classic Mac beside the installer. *Show Log* on the last page shows it.

**Windows, `SETUP.EXE`:**

- One program with both clients in it, and one for Windows 3.1, which starts only 16-bit programs. On Windows 2000 and later it names the `.msi`.
- Windows draws the frame, the title bar and all controls, so it looks as its system does. The programs are made for Windows 3.10, and Windows 95 gives such programs 3.1's thin black frame unless a window asks for a raised one: each dialog for it has `DS_MODALFRAME`. The picture beside the pages is ours: `side.py` draws it, `side31.bmp` with height 256 for Windows 3.1 and NT 3.x.
- Behind the pages is the blue background of its time. It leaves the task bar free, blocks no other program, and goes with the pages.
- There is an entry in the Start menu. Windows 3.1 and NT 3.x get a group in the Program Manager instead, told over DDE. If the Program Manager doesn't answer, Updraft is installed without icons, and the last page says which file to open.
- On NT the folder can only be changed by administrators afterwards.
- Uninstall with *Add/Remove Programs*, or before Windows 95 with the icon *Uninstall Updraft*. There a copy of the uninstaller stays in the folder for temporary files.

**Windows, the `.msi`:**

- It asks for nothing newer than Windows Installer 1.1, which came with Windows 2000 (`installer/check-old-msi.ps1` checks each build).
- `msiexec /i Updraft-….msi /qn CONFIG=C:\path\config.jsn` joins a fleet, if the computer has no settings yet. There is a page for it, too.
- It refuses Windows 10 and later, and a computer with an Updraft from `SETUP.EXE`: uninstall that first.

**Classic Mac OS:**

- You choose a disk, not a folder. Mac OS 7 and later also get an alias in the Apple menu.
- On a Mac that started from a locked disk, such as a CD, the Apple menu and Startup Items are left out.
- System 6 has no Startup Items and can't open Updraft at the end; the installer says so.
- To uninstall, open the installer again: *File, Uninstall Updraft…*
- The one for 68K refuses a PowerPC Mac and names the other.
- The `.bin` is MacBinary: StuffIt Expander or the browser of that time unpacks it.

**Mac OS X:**

- The package does what `setup.sh` does. It refuses Macs with Apple silicon, systems before 10.9 and an older version; the first page says why. What it did is in Apple's own log: *Window, Installer Log*.
- It takes no `config.jsn` from beside it, because anything can put one into a downloads folder and nobody would see it. Join in the window: *Preferences…*, *Join a Fleet…*
- It isn't signed: open it with Control-click.
- To uninstall: `sudo launchctl unload -w /Library/LaunchDaemons/com.updraft.client.plist`, then remove that file, `/Library/Application Support/Updraft` and `Updraft.app`.

**Tried:** `SETUP.EXE` on Windows 95 in an emulator: every page, both bars, the log, installing, updating over it, uninstalling, a damaged copy. The one for 3.1 on Windows 3.1 in an emulator: every page, both bars, the group, installing, updating over it, uninstalling.
Updraft Installer for PowerPC on Mac OS 9.2 in emulators, on a full system and started from the CD: every page, the log, installing, uninstalling. The one for 68K there, too, built to act as on System 6: installing.

The `.msi` on Windows 11: it refuses there. A build without that condition was installed, updated, taken back, refused an older version, was undone with a damaged `config.jsn`, and uninstalled.

**Not tried:** `SETUP.EXE` on 98, Me and any NT, or on a real old computer, so also not the service and the folder's permissions. The `.msi` on Windows 2000 to 8.1. Updraft Installer on System 6, System 7, and a real 68K Mac. Joining a fleet on the page Options of either one, which only the tests do. The `.pkg`:
its contents are checked and its scripts ran on a made-up folder, but it was never installed.

## What they do

| | |
|---|---|
| Updates from | an approved folder on a disk, a CD or a file server, or over HTTPS, HTTP and gopher; files named by address from vendors' servers that the product's grant names |
| When | at once, in a `maintenance_window`, on an `install_schedule`, or at a time a person picks; paused, skipped, put off |
| What | newer versions, and older ones when [a person](central-control.md#going-back-to-an-older-version) approved for it, rolling back, installing again, their own replacement |
| How sure | signature over the raw bytes before parsing; serial never goes back; expiry, pins, recalls and staged rollouts; size and SHA-256 on a private copy; the vendor's `signer`; a `health_check` afterwards |
| Shown | a bar for the package, and a second one for all of them when there are several |

- They go by the fleet's [trust file](central-control.md), checked with the agent's own code (`libs/model/Trust`): who may approve what, until when, for which machines, and who is revoked. They read no X.509 and use the plain keys and dates that the file repeats, under the root's approval. They follow a change of the root (`roots.json`) like the agent, and report and show when they refused a trust file.
- They [join the fleet](#joining-a-fleet) when they can reach the server over HTTP: they report what is installed, take settings from the console, and follow [approved commands](#commands).
- They remember what happened. An unknown end is never "installed", and an install the computer did not survive shows as interrupted.
- They never make a key by chance: these systems have no random source fit for one. Theirs is worked out from the code they join with. The build fails if other key-making code gets in.

## When nobody is there

An old computer can stand in a basement without a screen, and nobody has to go there to open a program again.

- **A keeper opens Updraft again** when it is gone: at once, then after 1, 5 and 15 minutes when it keeps ending. Ten quiet minutes, and it starts over. Whoever chooses Quit is respected until Updraft is opened again. While the client replaces itself the keeper waits, up to 15 minutes.
- **Why it ended** is under *This Computer*, *Opened again after*, and goes to the fleet as [`agent.fell`](reports.md#telemetry) where `report.telemetry` is on.
- **Nothing waits for a click that never comes:** what Updraft says unasked, its own failure included, goes away by itself.
- **[Restarts](restarts.md)** from the console, with the same switch and the same warning as on new computers.

| System | What opens Updraft again |
|---|---|
| Windows 3.1 to Me | `updkeep.exe` (3.1: `updkeep3.exe`) beside it, which Updraft starts |
| Windows NT 3.1 to 8.1 | the service; from 2000 on Windows starts it again when it ends unasked. Without the service nothing does |
| Mac OS 7 to 9 | `Updraft Keeper`, in Startup Items beside Updraft. On System 6, which has no Startup Items, nothing does |
| Mac OS X | launchd |
| RISC OS | a task without an icon, *Updraft Keeper*, which Updraft starts |

**A computer that stands still can't be helped this way.** On Windows 3.1, Mac OS 9 and RISC OS programs share the processor by giving it up, so one that hangs stops the keeper, too. That takes a power switch on the network.

**Tried** in emulators (2027-01-02), with nobody at the keyboard. Mac OS 9.2: a client that crashed (error of type 2) was open again 5 seconds later, in front of the system's box about it. Windows 95: a client ended by force was there again within 25 seconds.
Restarts from the console, from the warning to "restarted": Windows 3.1, Windows 95, Mac OS 9.2, RISC OS 5.30.
**Not tried:** the keeper on Windows 3.1 and RISC OS, either on 98, Me, NT, a 68K Mac and old Mac OS X, and any real old computer.

## Publishing

`updraftctl` as for any vendor installer ([external-installers.md](external-installers.md)); scripts, archives and disk images are recognised by their extension:

```
updraftctl external add fix.applescript --platform macos9-ppc -o fix.json
updraftctl external add Demo.sit --platform macos9-ppc -o demo.json
updraftctl external add Editor.dmg --platform macosx-x86 -o editor.json
updraftctl external add Setup.exe --platform windows9x-x86 --type custom --arg /S -o setup.json
updraftctl release create --product fix --version 1.0.0 --external fix.json --to dir:/path/to/updates
updraftctl policy promote fix 1.0.0 --file /path/to/updates/channels.json
```

Copy the folder to a CD or a file share, or serve it. The old computers only read it.

### Updraft packages

`updraftctl package install.uds -p windows9x-x86 …` makes a `.upkg` as for the agent, packed with gzip, which old computers unpack with little memory (`--compression` chooses; zstd is the default for new systems).
The client does all of an install or none of it. What it changed is put back when a step fails, when the health check fails, and at the next start when the power went. What a program did that the script ran (`Exec`) stays, as with the agent.

An install is refused before anything changes when its script needs what the client does not have:

- everywhere: `ExecCapture`, `EnvSet`, `EnvDelete`, `EnvPath…`, `RegisterFileAssoc`, `Service…`, `Firewall…`, `ScheduledTask…`, activation, a requirement for another package, and a page field that must be answered. Optional sections are left out, except in the installers above, which choose them. A command marked `/nofail` is skipped.
- the rule about answers in paths, because nobody is asked anything there. Whole values in commands, the system's own folders and (Mac OS X, as root)
  other people's links are treated as in the newer agents. On Mac OS X the client looks at a path and then uses it, so somebody who swaps a folder at
  just that moment is not noticed; the newer agents hold the folder open instead.
- on Windows: `Symlink`. On old Macs: `MacApplication`, `Symlink`, `Chmod`, the registry, environment variables, and arguments for scripts and programs.
- on RISC OS: the same as on old Macs and shortcuts, but environment variables work.
- a file name the system cannot have (31 characters on Mac OS 9).

`CreateShortcut` does nothing on Windows 3.1, NT 3.x and System 6, which have no shortcuts: the program is installed without one.

There is no uninstall entry of the client's own: `AddUninstallEntry` works on Windows, with the program the script names.

### The client itself

The client replaces itself, program and window together, so there is no package for the window alone ([self-update.md](self-update.md)). Nobody has to set that up:

- **In a fleet**: as soon as the catalogue grants the package `updraft` and a release of it has a file for this system. Where it has none, nothing is said.
- **Without a fleet**: a client that has no `config.jsn` goes by Updraft's own releases on GitHub, checked against the root certificate it was built with. It installs nothing else from there and reports to nobody. Joining a fleet, or any settings of its own, end that.
- It installs at the next check. `"install_mode": "ask"` makes it wait for a click, and `"self_update": {"enabled": false}` (*Updates itself* in Settings) switches it off. The fleet can set both.
- A product in the settings with `"self": true`, or one called `updraft`, counts instead, as it is set there.

To try one:

```
cmake -S apps/updraft9x -B build/win9x-next -DUPDRAFT_BUILD_VERSION=99.0.0 ...
tools/oldsystems/make-help.sh build/win9x-next
tools/oldsystems/make-self-package.sh windows9x-x86 build/win9x-next 99.0.0 updraft-99.0.0.upkg
```

The new program first has to answer with its version from its own folder; then it takes the place of the old one, with the window. An open window closes and comes back. The old
program stays until the new one ran. On NT the service starts again. On Mac OS 9 the new program cannot be tried first; Updraft starts it and quits. System 6 can't start it for us, and where there is no memory for both it fails: there the person is asked to quit Updraft and open it again.
On RISC OS a second copy says its version first, as on Windows; then the open Updraft starts the new one and quits.
Two files are renamed one after the other: if the power goes just between them, the program has to be copied back by hand.

**Tried** in emulators with a real fleet server: Windows 95, Mac OS 9.2 and RISC OS 5.30 joined a server that only their code vouched for, and replaced themselves without anybody there. Without a fleet, RISC OS read Updraft's policy and catalogue from GitHub.
**Not tried:** updating itself this way on Windows 3.1, NT to 8.1, a 68K Mac and old Mac OS X, and an update that really came from GitHub: there is none for these systems before 0.44.

**Where the client came by the `.msi`**, it updates itself with the newer `.msi` and never with a `.upkg`, which Windows Installer would undo. Put it into the same release, for the platform `windowsnt-x86-msi`:

```
updraftctl release create updraft-99.0.0-windowsnt-x86.upkg --windows-installer windowsnt-x86=Updraft-99.0.0-windows-2000-to-8.1.msi --product updraft --version 99.0.0 ...
```

A copy of the running client installs it and waits for the new one to answer. If that doesn't start, it installs the `.msi` from before again (`GOBACK=1`). Both are kept in the client's folder `msi`: before Windows 7, Windows Installer keeps a copy without the files.
**Tested with a made-up computer, not on Windows.**

### Over HTTP and gopher

Any web server can hand out the folder over plain HTTP. `updraftfleetd` does it over both, on ports of their own that have nothing else on them:

```
updraftfleetd --port 8444 ... --updates /srv/updates --updates-port 8080 --gopher-port 70 --updates-bind 192.0.2.10
```

The clients then use `http://192.0.2.10:8080/updates` or `gopher://192.0.2.10/1/updates`. New agents can take the same folder from the server's own port, over HTTPS: `https://fleet.example.com:8444/updates`.

- **Neither is encrypted.** Nobody can change an update on the way, because the client checks signature, size and SHA-256 as always. Whoever sees the traffic knows what is fetched, and can hold it back.
- **Anyone who can reach these ports can read the updates**, without a token. Do not publish secrets in scripts, and keep the ports inside your network.
- The server hands out policies (`*.json`, `*.json.sig`) and what lies in `releases/<product>/<tag>/`: no list of what there is, no key files, no hidden files, nothing outside the folder. It never writes there: publish with `updraftctl`, on that machine or by copying.
- The clients ask with HTTP/1.0 and send nothing about the computer. They give up on a server that does not answer for 30 seconds, follow a few redirects, never from HTTPS to HTTP nor to a server the settings do not allow, and refuse packed answers.
- The server's ports were tried on a Mac only, not on Windows or Linux.

### Over HTTPS

The clients bring their own TLS 1.2 (Mbed TLS), because what these systems have is too old for today's servers. NT uses Windows' own WinHTTP first where it can.

- The authorities it trusts are in `roots.pem` beside the client. Copy a newer one there when it gets old, or let the client replace itself.
- **A server that speaks only TLS 1.3 cannot be reached.** The clock has to be about right, or every certificate looks expired.
- The random numbers for a connection come from what the computer does: clocks and counters, memory, disk, and the mouse's position; on Mac OS 9 also the moments of keys and mouse. They are mixed with `seed.bin`, which every run
  replaces. This is meant for connections only. If somebody guessed them, they could read what is fetched, but not change an update: that is signed.
- It was tried on Mac OS X. **On Windows 95 and Mac OS 9 it is built, not tried.**

### Applications in `.sit` and `.dmg`

The client checks the file as any other, unpacks or opens it in its own folder, and puts what it holds into the Applications folder without asking anything.

- It has to hold **one** application, or one folder with an application right in it, or (Mac OS X) one package, which the system's installer installs. A read-me or a link beside it does not matter;
  two applications are refused.
- What is there under the same name is replaced only if it is the same application (bundle identifier, or creator code on Mac OS 9). The version before goes into the Trash on Mac OS 9 and into
  `work/replaced` on Mac OS X, where it stays until the next one. **A folder is replaced as a whole**, with files somebody put into it.
- `.sit`: StuffIt 1.5 to 5, packed with methods 0, 1, 2, 3, 13 and 15; DropStuff 6 makes such archives. Refused with a reason: passwords, the other methods, `.sitx`, self-extracting archives, and damaged ones as a whole.
  The [packager](packager.md#installers-without-the-agent) and `updraftctl installer FOLDER -o OUT.sit` make one from a folder or file.
  An archive does not say which files may be started; on Mac OS X the client goes by their first bytes.
- `.dmg`: Mac OS X only, opened by the system without showing it. An image that asks to agree to a licence is refused, because nobody is there to agree.

## Joining a fleet

```
updraftfleetd ... --updates /srv/updates --root root.pem --approve-as server-berlin --approval-keys /var/lib/updraft/signer --old-clients-port 8081 --updates-bind 192.0.2.10
updraftctl fleet enroll-code --old                                                                        # one code for each computer
updraftctl fleet init --old --server http://192.0.2.10:8081 --code CODE --product fix -o config.jsn      # or the console: Machines, Joining, New code…, Old system
```

In the window: **Settings… › Join a Fleet…** and choose that file; it asks first, and names the server and the root certificate. Joining another fleet keeps the products, the history and what this computer installed.

Or put `config.jsn` beside the program. At its next check the client joins, and takes the code out of the file. The port also hands out the updates.

**In the server's own network the code is enough:** `updraft9x join-code CODE` (each client has it), or a `config.jsn` with nothing but `{"enroll_code": "CODE"}`. The client finds the server and the root certificate by the code, and later finds a server that has moved: [finding-servers.md](finding-servers.md). The window takes the whole file only.

- **The client has to know the server.** Either the trust file lists the server's account, or the code vouches for the server: that is done by itself where the trust file doesn't list it. Such a server is believed about being the server and nothing else; what it approves counts only with [its certificate](central-control.md#the-servers-approver).
  When the trust file lists the server and its certificate ends, clients stop talking to it: an [alert](alerts.md) says so three weeks before. Clients before 0.44 need the trust file in any case.
- **When it doesn't work**, *Updates* says why, and so does `updraftctl fleet doctor MACHINE`.
- **It is not TLS, but nobody can read or change it:** each request is encrypted for the server and signed by the machine ([how](central-control.md#machines)). An onlooker sees that this computer talks to the server, and when.
- It reports at each check: what is installed, what is ready, how installs ended, and with `"telemetry": true` a few facts (system version, which client). With `"identify": true` it sends its name too.
- Settings that the console sends count from the next check. Settings these clients don't know show there as **Not possible there**; `"locks": ["external_installers"]` keeps some as this file says. If the server can't be reached with new ones, the old ones come back.
- A client that reads its updates from a folder, a CD or over gopher can report too, if `report.url` names a server it can reach.
- It acts only while it runs: at its start and at each check.
- These clients can't read a virtual computer's hardware UUID, so a copied VM doesn't become a new machine by itself, as it does [with the other agents](vms.md#a-clone-is-a-new-machine):
  in the copy, delete `state.jsn` and `state.bak` beside the program, give the computer another name and put a new code in `config.jsn`. A copy of the disk is noticed once both have reported, a computer set back from a backup goes on by itself.
- Tried on Windows 95 and Mac OS 9.2 in emulators: joining, reporting, settings from the server and from a person, and installing what they name.

## Commands

A member with `"commands": true` under `report` takes signed commands, as every agent does: the client checks the signature, the account and its right, the date, the number and the target itself.
It gets them **within seconds while it runs**: it [asks the fleet server every 2 seconds](live.md#old-systems) whether something waits. A slow computer, such as a Mac with a 68K processor, asks less often, at least every 5 minutes. It also checks every hour. Where it is off or closed, a command waits for it, so give it long enough to be valid (`--valid-for`).

**Tried** (2027-01-01) with the real fleet server, from sending `check-now` to its result, five times each: Mac OS 9.2 in 0.8 to 2.2 seconds, RISC OS 5.30 in 1.7 to 2.9, Windows 95 in 3.1 to 4.2, Windows 3.1 in 2.1 to 3.8 and up to 17 on a busy computer, all in emulators; the client for old Mac OS X on a new Mac in 0.2 to 1.7.
**Not tried:** the service on Windows NT, launchd's new job on an old Mac, and a Mac with a 68K processor.

| Command | |
|---|---|
| `check-now`, `pause`, `resume` | as the agent. Paused, it installs nothing by itself and refuses an install (`held`) |
| `install`, `rollback` | for the products in its settings, and `install` for any release in the [catalogue](#software-from-the-catalogue); an install outside the maintenance window needs `--override-window` |
| `uninstall` | what was chosen from the catalogue, or sent |
| `run-script` | `.bat` and `.cmd` on Windows, AppleScript on Macs, `sh`, `bash` and `zsh` on Mac OS X, none on RISC OS, which the console says beforehand. `scripts.enabled` and `scripts.interpreters` have to allow it |
| `collect` | the files that `collect.entries` names |
| `files`, `file-job` | the disks, from the console: [below](#files) |
| `desktop` | the screen, seen and controlled from the console, on Windows and Mac OS 9: [below](#seeing-and-controlling-the-screen) |
| `run-script` with a schedule | runs at the first check after its time, while `--catch-up` lasts, so it can be an hour late. `job` stops, pauses and resumes it. [Days in words](schedule-rules.md) work here too. The window lists each with its next run, under *This computer* |
| `message` | shown over everything at the next check, for a minute. When nobody closes it, it comes again at the next check until the command expires. `messages.enabled` switches it off |
| `restart` | restarts the computer, with [`restart.enabled`](restarts.md) |
| everything else | refused with `old-system`: macros, terminals, services and logs, and changes to accounts are not written for them (nor do they report accounts), and there is nothing here to run VMs, network boot (nor its boot helper) or OS packages with |

- The client tells the server what it can't do (`lacks`), so [the console switches it off](fleet-console.md#what-a-machine-cant-do) for this computer.
- Commands that [no person approved](central-control.md#automation) need `automation.enabled`, as with the agent, and for files a folder in `automation.build_folder`. Both are off. With them the computer can be [a step of a build](build-pool.md#an-old-machine-as-a-step): tried on Mac OS 9.2 in an emulator.
- Scripts, their output and collected files are [encrypted](encrypted-scripts.md) as everywhere, so the machine has to be vouched for.
- **The output comes when the script has ended**, in one go. Mac OS 9 gives the text of a script's result, as its Script Editor shows it, or of its error; Windows 95 to Me leaves out what programs write as errors.
- Checks of the kind `program` are refused with `old-system`, arguments that cannot be passed there safely with `arguments` (on Mac OS 9: any).
- **Going back**, by a person or by `rollback`: as with the agent, only to the version before, within `undo_window_hours` of the update, and not past a release published with `--no-undo`.
  A release published with `--allow-downgrade`, the policy, and the way back after a failed health check are not held to that. When the client doesn't know when an update was installed, or the clock went back since, it refuses. The button stays and gives the reason.
  An Updraft package from the catalogue needs no grant to go back to, a vendor's installer does, unless the settings [do without](external-installers.md#without-a-grant). When the policy goes back, both do.
- A refused command is reported once. After 32 different ones, a new one is reported only when the oldest is more than an hour old.
- After a computer changed its key, scripts encrypted for the one before can be opened for 31 days.
- One command after the other. A computer that went off in the middle reports `interrupted`.
- A script holds the client up while it runs: on Mac OS 9 and Windows 3.1 nobody can see the screen or send anything else until it ends.
- Collected files are not compressed, so less of a long log fits than with the agent.
- An install of the client itself is reported by the client that comes after it.
- **What the computer is**: name and system everywhere. Also the processor on Windows from 98 and NT on; who is signed in on Windows 95 to Me and Mac OS X, the owner's name on Mac OS 9; maker, model and processor on Mac OS X. No serial number, no addresses: the server's *Last seen from* is all there is.
- Messages, schedules and these details are built for all of them but not tried on any old system.
- The rest was **tried** on Windows 95 and Mac OS 9.2 in emulators and on this Mac with the Mac OS X client. Not tried on Windows 3.1, on NT or on a 68K Mac.

## Files

`files` in the settings is the agent's ([files.md](files.md)), off until it is turned on. The console shows the disks in the same window, and the client's own window has the page **Files**, where whoever sits there can stop an operation.

- **One operation after another**, whatever `at_once` says.
- A live session is the whole work of the client while it lasts, as with the screen. A computer that needs 10 seconds and more to prove which one it is refuses it, and takes commands only.
- Of the [places](files.md#many-machines) there are `{programs}`, `{settings}` and `{temp}`.
- No file over 2 GiB.

| System | |
|---|---|
| Windows | Names in the letters of its own code page: a file with others is listed and can't be opened. On 3.1, names of 8 and 3. On NT only an administrator can stop an operation that a command began |
| Classic Mac OS | A file with a resource fork travels as MacBinary (`.bin`) and becomes the same file again. Aliases are shown as links |
| Old Mac OS X | Resource forks stay behind |
| RISC OS | A file's type is lost when it is got. Shown are the disc of the home folder, the one Updraft is on, and hard discs 4 to 7: no USB sticks |

**Tried** with a real fleet server, every operation by command and a live session, files compared byte by byte: Windows 95, Mac OS 9.2 and RISC OS 5.30 in emulators, and the client for old Mac OS X on a new Mac.

## Seeing and controlling the screen

The console's [Desktop](desktop.md) window works with these clients as with the agent: `"desktop": {"enabled": true, "control": true}` in the settings, off by default, with `ask`, `max_minutes`, `max_fps` and `locks` as there.
The machine must have [joined](#joining-a-fleet), and the server needs the relay (`--desk`). The session goes through the port for old clients, like reports.

| | |
|---|---|
| Mac OS 9 and earlier | see and control. In System 6 without MultiFinder there is only Updraft itself to see |
| Windows 95 to 8.1 | see and control |
| Windows 3.1 | see, and control with `updinput.exe` beside the client; without it only see |
| All of them | the computer's own mouse and keyboard [can't be locked](desktop.md#their-mouse-and-keyboard-wait) meanwhile: the client does everything in one thread, so it would keep them waiting, and the systems' own means hide the key that ends the session |
| RISC OS | refused with `view-unsupported`: not written |
| Mac OS X | see and control, [with a helper](#the-screen-of-an-old-mac-os-x) in the session of whoever is signed in |

- **It starts within seconds** while the client runs. Nothing else is checked or installed while a session runs.
- **The person is asked** as everywhere, with Allow, Only see and Deny, and control is then taken and given back at any time: Deny is the default, for Return and Escape too, and 30 seconds without an answer is Deny. Then a small window says who sees or controls the screen at the moment, the six digits, how long, and has **End**.
  It stays in front of other windows. On a Mac, where only the front program has windows there, the client draws it over them again and again; what moves underneath can leave traces for a moment.
- With `"ask": false` the client believes its settings file. On Windows 95 to Me and Mac OS 9 anybody at the computer can change that file.
- **`"unattended"`** counts nowhere here. These clients can leave out the question and nothing more: a locked or sign-in screen stays out of reach, and so does one on NT with nobody signed in.
- **What it can't tell.** Mac OS 9 and earlier have no lock that a program can see. Windows 95 to Me have none either: a screen saver with a password is a program like others, and is shown. NT 4 and later end the session when the computer is locked or asks for an administrator; NT 3.1 can't be asked.
  On Windows nothing is shown before somebody signed in (`no-user`). While a DOS program has the whole screen nobody could see the window with End, so there is no session then (`view-unsupported`), and one that runs ends (`capture`).
- **NT's service** has no screen: `service-install` and this do not go together, because the service takes the command and refuses it (`view-unsupported`). Use the window there.
- Only the main screen. No macros, no sound: `desktop.sound` and `desktop.microphone` do not exist here.
  The operator's voice was tried on Windows 95 in QEMU (2027-01-01: `waveOut`, 8 kHz, one byte a sample, 0.8 seconds queued ahead) and taken out again. The queue never ran dry, but the sound repeated itself every two or three seconds, and the system's clock went on by 9 seconds in 22.
  It was the same with the pictures left out. Whether a real computer does better isn't known, and Mac OS 9 was not tried.
- The relay's address in the command isn't used: the client goes to the server in its own settings and nowhere else.

**The keys.** No random number of these systems is good enough for a session's key, so the machine's half is worked out (`legacy::Desk::keysFor`): HMAC-SHA-256 with a label of its own, over the session, the account, the command's number, the console's key from the approved command and the number of the machine's last request, with the machine's secret.
A command's number is written down before anything else happens and only a higher one is taken, so no key is used for two sessions. The console's half is random, as always.
**The cost: no forward secrecy on this side.** Whoever steals a machine's secret later can open the sessions they recorded. On Windows 95 to Me and Mac OS 9 the secret lies in a file that anybody at the computer can read. For the agent this is not so.

**The picture** is `run-tiles`: the 64x64 blocks that changed, without loss, each packed by the simplest of a few run-length ways, with a palette of its own where that is shorter (`desk::RunTiles`). It needs little memory. A console from before it is told `unsupported`. [Lighter sessions](desktop.md#lighter-sessions) change nothing here: the pointer stays in the picture, and movements come one by one.

**On a Mac, input works like this**, because one program at a time has the processor:

- A press waits until its release has come, and then both happen at once; a drag too. So an open menu can't be seen from the console: drag from its title to the entry, or use the keyboard. A menu that stays open all the same is closed after 2.5 seconds.
- While another program holds the processor, shows a box that lets nobody else have a turn (the Finder's "could not be opened" is one), or somebody holds the mouse in a menu, the picture stands still, and nobody can close that box from afar. After 12 seconds of that the session ends.
- There is no wheel and no middle button; the right one is a click with Control. The keys for a restart and for force-quitting can't be pressed.
- The pointer is shown in black and white. In Updraft itself only Quit, the Apple menu and the session's window work meanwhile.
- **Don't force Updraft to quit during a session**: its timer stays behind, and the Mac may freeze.

On Windows 95 the pointer always shows as an arrow, and it has no wheel. Characters that the keyboard layout lacks are typed by their number, and what Windows-1252 lacks becomes "?". Ctrl+Alt+Del can't be pressed.

**On Windows 3.1** a 32-bit program can't move the mouse or type. `updinput.exe`, a 16-bit program of under 2 KB, does it: it calls the two entries of `USER.EXE` that the mouse's and the keyboard's drivers call.
The client starts it with a session that may control and closes it at the end. It obeys only while the client's window is there, refuses what is out of range, and lets go of everything it holds when it ends, also when the client crashed. Control is offered only when it answered. It gives other programs nothing new: any 16-bit program there may call those two entries itself.
It knows the left and the right button, no wheel and no middle one. A DOS box on the whole screen can't be shown.

**On System 6** no program can bring itself to the front. With MultiFinder the Mac beeps and marks Updraft in the Apple menu while it asks; who doesn't look in 30 seconds has said Deny.

### The screen of an old Mac OS X

launchd's job runs outside everybody's session and sees no screen. So the client starts **Updraft Screen.app**, which lies beside it in the folder only root can change, when somebody wants the screen, and ends it with the session.

- **It has the person's rights, not root's.** The client starts it inside their session (10.4 directly, 10.5 to 10.9 with `launchctl bsexec`, later with `launchctl asuser`), and the first thing it does is to give root's rights back for good.
  The two talk over a pair of sockets nobody else can open, and the client checks what the helper says: sizes, lengths, and words it knows.
- **The picture** comes from the screen's own memory on 10.4 and 10.5 (thousands or millions of colours, not 256), and from the system's picture of the screen since 10.6. Two pixels a point are made one. Up to 10.5 the pointer always shows as an arrow.
- **Permissions.** Since 10.14 the system asks for Accessibility before anything may click or type, and since 10.15 for Screen Recording. The person ticks "Updraft Screen" there; until then the command is refused with `view-unsupported`, or the session only shows.
- With nobody signed in it is `no-user`. When the helper ends in the middle, the session does, too, and no other one is started without the question.
- A [file session](#files) shows its banner with the same helper.

**Tried**: the helper, its picture and its colours, and a whole session that only looks, with the client built for this Mac on macOS 27 (20 pictures a second of 2560x1440). **Not tried**: control, the question, root's job with it, and any Mac OS X from 10.4 to 10.15.

### Slow computers

The session runs over [one connection that stays open](live.md#the-line-of-an-old-client), and falls back to single requests where that can't be. Each of those is signed and encrypted, and the viewer takes 12 seconds without a word for the end. So a slow computer sends less at a time, and one whose last signature took 8 seconds or more refuses before it asks anybody (`view-unsupported`, "this computer is too slow").
Reports, updates and commands have no such limit; they only take their time.

Counted for a 68000 with 7.83 MHz, as in a Macintosh Plus, SE or Classic, by running the client's code on an emulated 68000 and adding up what its instructions take. That is an estimate, not a measurement; memory shared with the screen makes a real one slower:

| | seconds |
|---|---|
| a signature, with the check of it | 12 |
| the first request to a server | 28 |
| each one after it, empty | 12 |
| the same with 4 KB in it | 17 |

So **a 68000 with 8 MHz can be updated and managed, but not seen**. One with 16 MHz should just do. A 68020 or later should be several times faster, which nobody has tried.
Before `libs/legacy/cross/m68k`, a multiplication made for this processor, a request took 65 seconds.

**Tried** with the real server, relay and the console's own code for the viewer:

- Mac OS 9.2 in QEMU with the PowerPC and the 68K client, in 256, thousands and millions of colours.
- There, too, a 68K client that does what it would do on System 6: the question, a black and white picture made without Color QuickDraw, the banner over other programs, menus, windows and typing. The screen itself had colours: the emulator has no black and white one.
- Windows 95 in QEMU with 16, 256 and 65,536 colours.
- There, too, a client that does what it would do on Windows 3.1, with `updinput.exe`: clicks, a window dragged, typing with accents, and the refusal without it. That everything is let go when a client dies was tried with a test program in its place.
- Windows 3.1 itself in QEMU over its own network: looking, and the pointer moved from the console, 18 pictures a second, 10 while the pointer moves all the time.
- Windows 95 in QEMU over the open line, 640x480: looking, pointer and typing, 30 pictures a second, a picture 10 ms after a movement. At its sign-in box nobody is there (`no-user`), so a computer without a screen has to sign in by itself.

**Not tried**: a real old computer, System 6 and 7, MultiFinder, a 68000 with the client's window, Windows 98, Me and any NT.

## Software from the catalogue

The clients read the fleet's [catalogue](software-portal.md) and offer what it has for their system. It shows in the window's tab **Get Software**, on the command line (Windows, Mac OS X), and obeys approved commands.

- **Icons or a list**, whichever was used last. A click on a column sorts; the arrows, Home, End and the first letters of a name choose.
- **How a package stands** is a mark on its icon: a tick is installed, a lock needs approval, and nothing on it can be installed. Everything else (an update, waiting, failed) is said in words below the name. The list says it in the column State, which is empty for what can be installed.
- **Updates and the history have a search, too** (Ctrl+F or Command-F, in the tab that is open; on Mac OS 9 Find… in the menu File): every word has to be in the row. What it hides can't be installed by mistake, but "Update Now" still means all updates, and its number counts all.
- **Search and filters go together:** every word has to be in the name, publisher, description or tags, and category, state and publisher narrow it down further. On Mac OS 9 the filters are in the menu Software and Find… is a button.
- **Pictures** are small plain ones made when the package was published. A package without one, or with a damaged one, gets a drawn icon for its category. Windows shows 16 colours on a screen with 256 or fewer, a black-and-white Mac shows dots.
  On Mac OS 9 the update folder has to come over HTTP or gopher for them: their file names are too long for its disks.
- The window shows the short description only, and no collections.
- `software` lists it, `get PACKAGE` installs and keeps up to date, `remove PACKAGE` takes it away, `ask PACKAGE [NOTE]` asks the fleet for one that needs approval.
- **Removing an Updraft package** runs the script's `un.onInit`, `un.onUninstall` and `un.onUninstSuccess` and takes away what the install left: files, shortcuts, registry values, and folders that are empty then. All of it or nothing, also when the computer stops in between.
  What a started program wrote is not known: the script has to name it.
- **Removing a vendor's program** needs an `uninstall` in its manifest, and a system that can tell how it ended. An application from a `.sit` or `.dmg` is removed by hand.
- System packages are refused (`system-package`).
- What the fleet [assigns](software-portal.md#assigning) is installed at the next check, and an answer to a request comes with it. An installer that asks questions waits for somebody.
- The first check of a new catalogue takes a slow Mac some seconds, for the signature of each grant; after that only new ones are checked.
- **Tried** on Windows 95 in an emulator and on this Mac with the Mac OS X client: installing from the catalogue, removing. The tab was tried on Windows 95 and on Mac OS 9.2 (PowerPC and 68K client, 256 colours, and as System 6 would draw it), both emulated, and with the Mac OS X client on this Mac. On Windows 3.1, too: installing from it. Not tried on real old hardware, on NT or an old Mac OS X.

## Self-service

What [people can do at their own computer](self-service.md), with the same settings (`self_service`):

- **This Computer** says first what needs attention: little space, or a rule the computer fails with the fleet's advice. **Ask for Help...** is a button there and in a menu.
- **Programs** is a tab of its own, read by the window every three seconds, with the rights of whoever sits there. **End...** asks a program to close. When it is still there, the button is **Force...**, where the system can do that.

| System | Programs | Forcing |
|---|---|---|
| Windows 95 to Me, 2000 to 8.1 | all but Windows' own; from 2000 on only the person's | yes, but not 16-bit programs on 95 to Me |
| NT 3.1 to 4 | the person's with a window | yes |
| Windows 3.1 | those with a window | no |
| Mac OS X | what has a place in the Dock | yes |
| Mac OS 7 to 9 | the open applications. One that takes no requests from others has to be quit by hand | no: they share their memory, so it could take the Mac down |
| RISC OS | the open applications with a name of their own | no |
| System 6 | no such tab: a program can't ask there what else runs | |

- **Services** (`self_service.services`): NT to 8.1 only. The window restarts them with the person's rights, so an ordinary user is usually refused.
- **Help**: a note has up to 200 characters, and there is no tick to send Updraft's problems along. The client's records keep the subject, not the note.
- **Who may ask:** on NT to 8.1 a person who may not change the client's folder can't, and the window says so. Mac OS X asks for an administrator's name and password, as for everything the client does. Everywhere else anyone at the computer can, and sees what was asked before.
- **No administrator for a time**: 3.1 to Me and Mac OS 9 have no separate users, and the clients for NT and Mac OS X change no accounts. `self_service.admin` in the client's file is an error.

## Settings

`config.jsn` beside the program (Mac OS X: `/Library/Application Support/Updraft`), with the agent's key names. An unknown or unsupported key is an error.

**In the window:** *File, Settings…* (Mac OS X: *Preferences…*) lists every setting with its value and where it comes from: *Default*, *This computer*, *Fleet* or *Kept here*. The chosen one has a check box, a list or a line below it; products, times and the like open as a list of their own.
**Keep Own Value** locks a setting that the fleet made, **Give Back to Fleet** undoes that; the first list, at the top, also shows only those. Each value is checked while it is typed, and nothing changes before **Save**.

- Everyone may look. A password only shows as *Set*.
- To change something takes an administrator on NT to 8.1 and Mac OS X, which asks for the password at Save. Windows 3.1 to Me and Mac OS 9 [can't tell people apart](#limits): there anybody can.
- The window reads `settings.jsn`, which the client writes beside `status.ini` after each run, without passwords. A client that never ran shows no values yet.
- The program that is saved to is the client itself: `settings FILE SHA256` and `join FILE SHA256` take what the window wrote, check it as strictly as `config.jsn`, and either take all of it or nothing (exit code 6). They are for the window, not for typing.

```json
{
  "root_certificate": "<the fleet's root certificate: base64, in one line>",
  "source": {"url": "file:///D:/updates"},
  "products": [{"name": "fix", "install_mode": "auto"}, {"name": "setup"}]
}
```

- `root_certificate`: `updraftctl fleet init --root root.pem` writes it in this form. These clients read only the key in it.
- `source.url`: `file:///D:/updates` or `file://server/share/updates` on Windows, `file:///Macintosh%20HD/Updates` on Mac OS 9 (the disk's name first), `file:///Volumes/Updates` on Mac OS X.
  On all of them also `https://server/updates`, `http://server:8080/updates` and `gopher://server/1/updates` (the 1 is gopher's sign for a folder), with a name or an IPv4 address.
- `report`: `url` (`http://server:8081`), `state` (on), `telemetry` (off), `disks` (off: each fixed volume with its space; Mac OS 9 leaves out volumes over 2 GB, whose size it does not tell), `identify` (off), `details` (as `identify`: README, "What the computer is") and `commands` (off; the console's settings file for old clients turns it on). `find` (on: looks for a server that doesn't answer). `enroll_code`: used once. `locks`: settings that the fleet can't change here.
- [`self_service`](#self-service): `health` and `programs` (on), `help` (off), `services` (NT only).
- `scripts`, `collect` and [`desktop`](#seeing-and-controlling-the-screen): as the agent's ([agent-settings.md](agent-settings.md)), off until they are turned on. `desktop.macros` does not exist here.
- [`system`](#the-operating-systems-settings): what is to be kept of the system itself.
- `install_mode`: `ask` (the default) waits for a person, `auto` installs at the next check, once per version. For all products, or in one.
- [`restart`](restarts.md): as the agent's, off until it is turned on.
- `undo_window_hours`: 72 if not given, 0 = [going back](#commands) is off.
- `install_schedule`, for all or in a product, and `maintenance_window`: as the agent's ([agent-settings.md](agent-settings.md)). They hold back what installs by itself.
- `health_check`, in a product: a program and its arguments, or a script, that has to end with 0; `health_check_timeout_ms` (60 seconds if not given). When it fails, a package is put back; a vendor's installer cannot be, so it only counts as failed.
- `self_update.enabled` (on) and `self`, in a product: [this client itself](#the-client-itself).
- `policy_repo` (`owner/repository`) and `policy_ref` (its branch), in place of `source`: a project on GitHub, as the agent's. Policy, trust file and catalogue are read from the branch without a token, packages from its releases.
- `external_installers.enabled` and `portal.enabled`: on. Vendors' installers, the servers they may come from (HTTPS only) and their licences are allowed by [grants](software-portal.md#grants), not here. `external_installers.without_grant` (off): the products in `products` need [no grant](external-installers.md#without-a-grant).
- `products` may be left out: then the client only offers what the catalogue has. `report.software`, `report.requests`: as the agent's.
- `proxy`: `http://[user:password@]server:port`, or `none`. Without it the system's own setting counts: Internet Options on Windows, the Internet control panel on Mac OS 9, Network on Mac OS X. A proxy sees plain HTTP and can hold it back, but not change an update.
  Take `none` when the proxy is one that rewrites pages for old browsers.
- `applications` (Macs only): a full path to use instead of the system's Applications folder. It must be on the client's disk.
- Also: `policy_path`, `min_policy_serial`, `machine_id`, `host_groups`, and per product `channel` and `tag_prefix`.

### The operating system's settings
As the agent does ([system-settings.md](system-settings.md)), with the same code: the value from before is written down first, what somebody changed is put back, new settings are on trial. The client looks once in each run, before it talks to the fleet server.

| | Files | Registry | Services | Firewall, screen lock, updates |
|---|---|---|---|---|
| Windows 95 to Me | yes; nobody can be kept from reading one | yes | there are none | not possible |
| Windows NT 3.1 to 8.1 | yes | yes | yes | not possible |
| Mac OS X 10.4 on | yes, but it can't restart a service afterwards | | not possible | not possible |
| Windows 3.1, System 6 to Mac OS 9, RISC OS | not possible | | | |

- The console shows what a computer can't do as *Not possible there*, and the rest still counts. In `config.jsn` itself it is an error.
- On NT and Mac OS X it takes an administrator: the service, or launchd's job.
- On a 64-bit Windows the client uses the system's own registry and `System32`, not the copies for 32-bit programs. On XP for x64 it finds only the copy of `System32`.
- On Windows 95 to Me a file is replaced in two steps. A computer that stops in between has the file again after the next run.

### Who signed an installer

A manifest's `signer` is checked before a vendor's installer runs. What cannot be checked is refused.

| System | How |
|---|---|
| Vista to 8.1; `.msi` from 2000 on | Windows' own check |
| `.exe` on 3.1 to Me, NT 3.1 to 4, 2000, XP, 2003 | the client's own: SHA-256 or better, time stamps, authorities from `roots.pem` and the owner's `signers.pem`, revocation asked online. Signatures with SHA-1 only are refused, also where old Windows takes them |
| Mac OS X | by Team ID: `.pkg` from 10.7, applications in `.dmg` and `.sit` from 10.9.5 |
| Mac OS 9 | refused: programs of its time had no signatures |

Few authorities for programs are in `roots.pem`, which is made for servers. Put the certificate of the vendor's authority into `signers.pem` beside the client.

### Package managers

What the agent does to get along with a system's package manager ([packages.md](packages.md#who-decides-what)) isn't in these clients: their systems have none. RISC OS has one, PackMan, and [Updraft leaves its files alone](#packman).

## Using them

An [installer](#installing) does what is said here for each system.

The window has the agent's pages as tabs: Updates, Get Software, History, This Computer, Programs and Files. "Update Now" installs everything that asks no questions, "Install Now" the selected
product. The Product menu has the rest: in the next window, later, skip, channel, install again, roll back. Each looks and works like other programs of its time:

| System | Made of | Keys |
|---|---|---|
| Windows | a dialog with menu bar, list view and tabs; built to keep the Windows 95 look on XP to 8.1 (not tried there) | F5 checks, Ctrl+I installs, Ctrl+U updates, Ctrl+Tab changes the tab, Tab and Alt+letter as in any dialog |
| Mac OS 8, 9 | Platinum controls of the Appearance Manager; the list's rows are drawn, since it has no control for them. Where there is no Appearance Manager, in System 6 and 7 and in the 68K build, the same controls drawn by Updraft, in black and white if the Mac has no Color QuickDraw | Command-K, -I, -U; arrows choose, left and right change the tab, Return updates |
| RISC OS | the Wimp's own icons and windows, in the 3D look and the font of the desktop; the list's rows are drawn, since it has no control for them | F5 checks, F4 searches, Ctrl+C copies the chosen line, Tab changes the page, arrows choose |
| Mac OS X | a header with logo, name and last check above Aqua controls, drawn by whichever version it runs on (seen only on a new Mac so far) | Command-K, -I, -U, and Full Keyboard Access |

**The bars** lie where the last check is said, so that the window keeps its size. The first one is the package: downloading or copying, checking, installing. It shows how far it is, except while a vendor's installer or script runs or a disk image is copied: those never say, so it only
shows that work goes on. The second one is there when several packages are installed one after the other, with "2 of 5" in words.

Windows' and Mac OS X's controls name themselves to screen readers; this is not tried with one.

**Help** opens at the open page. The articles are in `help/old`, shorter than the agent's and in plain ASCII, and each system shows them its own way:

| System | Shown by | Opens with |
|---|---|---|
| Windows 3.1 to XP, NT 3.1 to 4 | WinHelp, from `Updraft.hlp` beside the program | F1, or the Help menu |
| Windows Vista to 8.1 | HTML Help, from `Updraft.chm` beside the program: WinHelp is gone there | F1, or the Help menu |
| Mac OS 7 to 9 | a window of Updraft's, from texts in the program | the system's Help menu, Command-?, or the Help key |
| System 6 | the same window | the Apple menu, Command-?, or the Help key |
| RISC OS | the same window | the menu, F1 |
| Mac OS X | the same as a panel that stays open | the Help menu, Command-? |

- **Verbs**, on Windows and Mac OS X: `check`, `status`, `install PRODUCT`, `install-all`, `pause`, `resume`, `skip PRODUCT`, `unskip PRODUCT`, `later PRODUCT window|2026-12-20T02:00`, `channel PRODUCT NAME`, `rollback PRODUCT`, `reinstall PRODUCT`, `software`, `get PACKAGE`, `remove PACKAGE`, `ask PACKAGE [NOTE]`, `ask-help SUBJECT [NOTE]` (`slow`, `program`, `device`, `network`, `account`, `other`).
- **Windows**: put the program, its window, the help (`Updraft.hlp`, `Updraft.chm`) and `roots.pem` in one folder, on NT and later one that only administrators can change, such as `C:\Program Files\Updraft`. The window stays beside the clock as an icon when it is closed, and says there when an update is ready.
- **Windows 95 to Me**: `updkeep.exe` goes beside them. For Updraft at every start, put a shortcut to `Updraft.exe /tray` in StartUp.
- **Windows 3.1**: put `updraft9x.exe`, `Updraft.exe`, `updraft3.exe`, `updrwin3.exe`, `updinput.exe`, `updkeep.exe`, `updkeep3.exe`, `Updraft.hlp` and `roots.pem` in a folder with a short name, and `updrwin3.exe` in the StartUp group. The commands have no screen to write to there: use the window.
- **Windows NT 3.1 to 8.1**: `updraftnt.exe service-install` checks every hour and when the fleet has something, whoever is signed in; `service-remove` ends that. From Vista on take the service, not a shortcut: a program that needs an administrator is not started from StartUp.
- **Mac OS 9**: put Updraft in a folder of its own; it checks when it opens, every hour while it is open and when the fleet has something. Aliases of Updraft and Updraft Keeper in Startup Items open both with the Mac.
- **RISC OS**: [`!Updraft`](#risc-os) goes anywhere on the disk; `config.jsn` lies in it.
- **Mac OS X**: `sudo ./setup.sh config.jsn` picks the programs for that Mac, installs the client so that only root can change it, and a launchd job that checks every hour and when the fleet has something. A client installed before 0.45 keeps its hourly job until its installer runs again. The window asks for an administrator's password before it changes anything.

## Limits

**These systems cannot do it:**

- Tell who changed something, on Windows 95 to Me and Mac OS 9: they have no file permissions. Anyone at the computer can change the settings and records, and copy the key this machine reports with; signatures protect against bad updates, not against that person.
- Say how an application ended, on Mac OS 9. It has to be published with `--attended` and is never recorded as installed.
- End what an installer started itself, on Windows before 2000 and on Mac OS 9: a time limit stops only the program that was started.
- Give exit codes for a batch file's own commands (`copy`, `del`) on Windows 95 to Me; `exit` counts as failed; a 16-bit installer is never recorded as installed.
- Take names over 31 characters, on Mac OS 9; an archive with a longer one is refused.
- Pass arguments to a script on Mac OS 9; there the exit code is the script's error number. On Mac OS X it is 1 for any error, and arguments arrive in `on run argv`.
- Read updates from a folder on Windows 3.1: `channels.json` is too long a name for its disks. Take HTTP or gopher.
- Do two things at once, on Windows 3.1 and System 6: the window answers slowly while the client works.
- On System 6: run AppleScript, start an installer and wait for it, or move something into the Trash. What an application replaced goes into a folder "Replaced Applications" on its disk.
- Install a bundle-less `.pkg` on 10.4: use a script. From 10.5 on a flat package (one file) works.

**They could, but the clients do not:**

- Go on with a broken download: it starts from the beginning at the next try.
- Download now and install later (`download-only`), delta updates, updates from machines nearby.
- Use a proxy's script (PAC) on Windows 95 to Me and Mac OS 9, SOCKS, or gopher through a proxy. NT reads PAC through WinHTTP.
- Check who signed a `.msi` on Windows 95 to Me and NT 4: it is refused.
- Put a program they install into a group of the Program Manager, on Windows 3.1 and NT 3.x. Updraft's own installer makes one for Updraft.
- Use the proxy of Internet Config on a 68K Mac: name it in `proxy`.
- Write to the event log on NT, or sit in the menu bar on Mac OS X.
- TLS 1.3.

**Also:**

- **The computer's clock decides** whether a policy or a certificate has ended. An old computer with an empty clock battery refuses everything until it is set, and says so. A wrong time zone does no harm: certificates start a day early.
- On Windows 2000 to 8.1 an administrator gets "Others can change ..." and nothing runs if anyone but administrators may change the folder, the settings or the program, or owns them.
  On XP a new file belongs to the person who made it: give the folder to the Administrators group if several administrators, or a scheduled task, use it. On NT 3.x and 4 this is not checked.
- Windows 3.1 has the platform name of Windows 95. Publish what runs on only one of them in a channel of its own. A 32-bit installer is refused on 3.1 ("It needs Windows 95 or newer").
- Windows 95 needs TCP/IP installed; Mac OS 9 a network set up in the TCP/IP control panel.
- One file per vendor's installer. Whatever needs files beside it goes into an Updraft package.
- Windows: running a `.msi` is written but not tried on any version.
- Mac OS X: launchd's job runs scripts as root outside anyone's session, so scripts that drive applications belong in `ask` mode. One platform name covers 32-bit and 64-bit Intel Macs.
- macOS 10.15 and later refuse downloaded programs nobody signed: sign the client with your own Developer ID. Whether these systems let launchd's job read a file server is not tried.
- Windows' own window font has no curly quotes, dashes or bullets, so release notes show plain ones there.

## Windows 3.1

3.1 starts only 16-bit programs, and Updraft's code has 32 bits. So a small 16-bit program (`apps/updraft9x/win16`) takes memory from Windows, puts the same client into it that Windows 95 runs, and answers what it asks of Windows with 3.1's own calls. No check is written twice, and Win32s isn't needed.

- **Controls** are 3.1's own: a list is its list box with a heading above it, a bar two of its plain frames.
- **Network:** any `WINSOCK.DLL` in Windows' folder or on the path, such as the one of Microsoft's TCP/IP. Without one there are no updates from a network, and the client says so.
- **Vendors' installers** have to be 16-bit programs. How one ended comes from `TOOLHELP.DLL`; one whose end nobody saw counts as failed.
- **Scripts** run in a DOS box in the background, through a `RUN.PIF` that the client writes.
- **Updraft packages** that write into the registry fail and are put back: 3.1 has only a part of one.
- **The time zone** comes from `TZ` in `AUTOEXEC.BAT`. Without it the clock counts as world time, which does no harm (see above).
- There is no place beside the clock: Close ends the window.

**Tried** on Windows 3.1 in an emulator (enhanced mode, 640 by 480, Microsoft's TCP/IP): all pages, checking over HTTP, the catalogue with its pictures, installers that succeed, fail and are refused, a script, an Updraft package that is put back, the settings, and the client replacing itself.
**Not tried:** a real computer, Windows for Workgroups 3.11, other TCP/IP programs, more than 256 colours, seeing and controlling the screen, a 386 without a coprocessor.

## RISC OS

![Updraft on RISC OS](screenshots/riscos.png)

- **`!Updraft`** holds everything: the program, its settings (`config/jsn`), what it remembers, what it needs to go back. RISC OS has no users, so there is nowhere better: move the application, and all of it comes along.
- **Paths** are RISC OS's own, `SDFS::RISCOSpi.$.Apps`, as is `source.url`: `file:///SDFS::RISCOSpi.$/Updates`. In an Updraft package names have `/` between folders and a dot before the extension, and the client turns them round. A **file type** is in the name: `!Run,feb` becomes an Obey file `!Run`.
- **Files are dragged:** drop the fleet's `config.jsn` on the settings window to join, and a folder on it to choose it. That takes the place of a file dialog, which RISC OS doesn't have.
- **It works in turns.** Programs share the processor there by giving it up, so the client does so while it downloads, unpacks and checks. Other programs go on, with small stops.
- **Start with the Desktop** puts a file into `Choices:Boot.Tasks`, and takes it away again. Updraft then starts as an icon on the icon bar.
- Opened twice, the second one shows the window of the first and ends.
- **The clock** starts in the past on a Raspberry Pi without a network, and then every approval looks too new. The client says so.
- **This Computer** and **History** show the chosen line in full below the list.

### PackMan

What a package of PackMan (RiscPkg) owns stays as it is: an install that would write, change or remove such a file is refused with the package's name, before anything changes. The client reads PackMan's records in `!Packages` for that. A record that it can't read stops every install, because nobody then knows whose the files are.

### What it doesn't do

- Vendors' installers: a RISC OS application doesn't say how it ended. Pack it as an Updraft package.
- Scripts, shortcuts, showing the screen, keeping [the system's settings](#the-operating-systems-settings).
- An installer for itself. The `.zip` is one folder, and dragging it is how RISC OS installs.

**Tried** on RISC OS 5.30 for the Raspberry Pi in QEMU: every page, checking over HTTP, installing, updating, removing, going back, a client that replaces itself and one that goes back because the new one is broken, starting with the desktop, a file of PackMan's that is left alone, and with a real fleet server joining, reporting, a message and asking for help. HTTPS reached a public server.
**Not tried:** a real Raspberry Pi or any other board, gopher, an update folder on a disk, HTTPS through a proxy, collecting files, a processor older than the Cortex-A7.

## Building

What the clients decide as the agent does is written once: `CatalogKeeper` (catalogue and grants), `InstallPermit` (whether a release may be installed), `UndoRule`, `PolicyTarget`, `AcceptedSerials` and `SettingsKeeper` in `libs/model`, `CommandDoor` in `libs/fleet`.
A new source file there that the clients need also goes into `cmake/LegacyCore.cmake`.

Each is a CMake project of its own; the main build has only `libs/legacy` and its tests.

**Windows**: `tools/win9x/build-toolchain.sh` (into `build/windows-toolchain`; it makes programs for a 386 that need only `CRTDLL.DLL`), then the commands at the top of `apps/updraft9x/CMakeLists.txt`. One build makes both clients. It checks that Windows 95 has every function they import and that none came after NT 3.1; what
only newer ones have is looked up while the program runs. Each thing only NT has can be left out:

| `-D…=OFF` | Leaves out | From |
|---|---|---|
| `UPDRAFT_WINDOWS31` | all that is done differently on Windows 3.1 | |
| `UPDRAFT_NT_SCRIPTS` | `.cmd`, and a script's exit code | NT 3.1 |
| `UPDRAFT_NT_SERVICE` | the service | NT 3.1 |
| `UPDRAFT_NT_JOBS` | a time limit that ends all an installer started | 2000 |
| `UPDRAFT_NT_PERMISSIONS` | refusing a folder others can change | 2000 |
| `UPDRAFT_NT_SIGNERS` | Windows' own check of signatures | 2000 |
| `UPDRAFT_NT_BALLOONS` | messages of the icon beside the clock | 2000 |
| `UPDRAFT_NT_WEB` | WinHTTP: Windows' own HTTPS and proxy scripts | 2000 SP3, XP SP1 |

`updinput.exe` for Windows 3.1 is a program of its own: the assembler makes its code and `tools/win9x/make_ne.py` the program around it. The build checks the result.

**Windows 3.1** also needs Open Watcom 2: `tools/win9x/get-watcom.sh`, once per computer (into `build/watcom` of the main checkout). `cmake/Windows16.cmake` builds what is in `apps/updraft9x/win16`: `near/` with Open Watcom, `flat/` with the compiler above, and `tools/win9x/pack16.py` puts them together. `-DUPDRAFT_WINDOWS31=OFF` leaves it out. `UPDRAFT_TRACE31=6000` writes the calls into `C:\TRACE00.TXT` and so on, one for each program.

**Mac OS 9**: `tools/macos9/build-toolchain.sh` once per computer: it builds [Retro68](https://github.com/autc04/Retro68), the submodule `third_party/Retro68`, for 68K and PowerPC **with `tools/macos9/patches/retro68-weak-variables.patch`**,
into `build/macos9-toolchain` of the main checkout, where every worktree finds it. Then `cmake -S apps/updraft-macos9 -B build/macos9 -DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/toolchains/macos9.cmake`. Without the patch the linker puts some variables on top of others: the first build quit on its own because the C library wrote to its "quit" flag. The build refuses a program with that fault.

**68K Macs**: the same compiler build, with the other toolchain file:

```
cmake -S apps/updraft-macos9 -B build/macos68k -DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/toolchains/macos68k.cmake
```

`-DUPDRAFT_APPEARANCE=OFF` gives the PowerPC build the drawn controls, too.

**Mac OS X**: `apps/updraft-macosx/build.sh`. The 64-bit Intel part needs only Xcode; Xcode 27's own SDK warns that such old systems are no longer supported, so name an older one with
`SDK=`. The part for PowerPC and 32-bit Intel needs a GCC for them and Apple's 10.4 or 10.5 SDK, which comes with Xcode 2.5 to 3.2 (`cmake/toolchains/macosx-old.cmake`).
Neither is on the build Mac. The SDK is in `xcode_3.2.6_and_ios_sdk_4.3.dmg`, for which Apple wants a developer's sign-in. The compiler has to be built: GCC 14 with the assembler and linker of `iains/darwin-xtools`. Its authors
speak of 10.5 and later only, so 10.4 may need patches.

**RISC OS**: `tools/riscos/get-toolchain.sh` once per computer: it fetches GCC 16 with UnixLib from [riscos-crossdev](https://github.com/adyoull/riscos-crossdev) into `build/riscos-toolchain` of the main checkout and checks its SHA-256. That is one person's build, not RISC OS Open's: their own compiler doesn't know today's C++.
Then `tools/riscos/build.sh` makes `build/riscos/!Updraft`, on a Mac in a Docker container without a network. `tools/riscos/make_zip.py` packs it with its file types, which other zip programs lose.

**The help for Windows:** `tools/oldsystems/make-help.sh build/win9x` puts `Updraft.hlp` and `Updraft.chm` beside the programs, and into `nt`. The scripts that make packages and installers want them there. It needs
`updraft-helpbook` from the main build (which is made where md4c is: `brew install md4c`), Free Pascal's `chmcmd` (`brew install fpc`), Docker, and Open Watcom's help compiler, which `tools/win9x/get-watcom.sh` fetches; run that again if `build/watcom/binl64/whc` is missing.

**The installers:** `tools/oldsystems/make-installer.sh` for `SETUP.EXE` and Updraft Installer, `apps/updraft-macosx/setup/make-package.sh` for the `.pkg`. The client's package (`setup.uds`) follows the program in the same file, with a list of check sums at the end (`box.py`; on a Mac `mac_box.py`, in the data fork).
The `.msi` is built in the Windows VM, from the client that the Mac built before: target `updraft_old_msi` with `-DUPDRAFT_OLD_WINDOWS_CLIENT=FOLDER`, or all of it with `tools/release/windows.sh`.

## Tests

- `tst_legacy_installer`: every page of the installers, failures and what is put back, updating, damaged contents, uninstalling. `tst_legacy_msi`: the client that came by `.msi`, and whether `installer/updraft-old.wxs` fits it.
- `apps/updraft9x/test/setup.sh IMAGE`: `SETUP.EXE` on a copy of a Windows 95 disk image, with a picture of each page. `BUILD=win31-test NEXT=win31-next RUN=setup31` as on Windows 3.1.
- `apps/updraft9x/test/on31.sh start IMAGE PROGRAM`: a program on a copy of a Windows 3.1 disk image in QEMU, with keys and pictures; `apps/updraft9x/test/setup16.c` is a stand-in for a vendor's 16-bit installer. `tst_pif_file`: how scripts are started there.
- `apps/updraft-macosx/test/package.sh FOLDER`: what is in the `.pkg`, which Macs it refuses, and its scripts on a made-up folder.
- `tst_help_pages` (where md4c is): the books for Windows' viewers. `tests/help_lint.py`: what `help/old` calls a button or a menu is called that in the windows. `tst_legacy_self_service`: the texts as the Macs show them, and which page opens which.
- `tst_stuffit`: the unpacker, with an archive DropStuff made. `tools/oldsystems/mksit.py` packs archives for the other tests.
- `tst_legacy`, `tst_legacy_choices`, `tst_legacy_packages`, `tst_fuzz_legacy`: the engine with a made-up computer, and damaged settings, records and archives. `tst_legacy` also has what the windows show and when their buttons rest.
- `tst_legacy_random`: the pool of random numbers.
- `tst_legacy_desk`: a desktop session without a network; `tst_old_desktop`: one through the real server and relay. With `UPDRAFT_OLD_DESKTOP=<folder>` its case `aRealOldSystem` is the server and the viewer for a trial: it writes `config.jsn` for the client and the port for `SERVE=` (the emulated computer finds it at 10.0.2.100),
  and then does what is added to `steps` there, line by line: `ask control`, `wait 3000`, `click 90 10`, `drag 122 10 130 60`, `type text`, `key e3 12`, `shot name`, `end`, `result`, `stop`. `UPDRAFT_ASK=1` has the person asked.
- `make_ne`: the 16-bit program for Windows 3.1, its header, entry and imports. `testinput.exe` tries the real one on Windows 95: what it must refuse, the corners of the screen, and that a client that dies leaves nothing pressed. `run.sh` runs it.
- `tests/legacy/m68k`: the 68K client's own multiplications against plain ones and the examples of RFC 8032 and 7748, on an emulated 68000. The 68K build runs it where `qemu-system-m68k` is installed, and says so where not.
- `tst_legacy_network`: HTTP and gopher against a made-up server that lies, stops or never ends. `tst_update_folder`: the fleet server's side, and the client installing from it.
- `apps/updraft9x/test/run.sh IMAGE`: the real programs on copies of a Windows 95 disk image in DOSBox-X, with pictures of the window. `QEMU=1` uses QEMU for a disk that was set up there, and also tests HTTP, gopher and signers against real servers. With `build/win9x-next` it replaces the client, too. `BUILD=win31-test RUN=run31` tries a client built with `-DUPDRAFT_TEST_WIN31=ON`, which does on Windows 95 what it would do on 3.1. `ONLY=shelf` runs just the tab Get Software, `ONLY=self-service` ends programs and asks for help, `ONLY=settings` changes, saves and discards settings.
- `apps/updraft-macos9/test/shelf.sh CD DISK` and `apps/updraft-macosx/test/shelf.sh`: the tab Get Software, with pictures of each step. `VIA=pmu` gives the emulated Mac a mouse that `mac9.py` can move; `shelf.sh` has the steps that end a program and ask for help.
- `apps/updraft-macosx/test/self-service.sh`: the same on Mac OS X.
- `apps/updraft-macos9/test/settings.sh CD DISK` and `apps/updraft-macosx/test/settings.sh`: the settings in their window, changed and saved. `tst_legacy_settings`: what those windows show, the shown file, saving and joining.
- `tst_legacy_self_service`: health, advice, help and programs with a made-up computer.
- `apps/updraft-macos9/test/make-disk.sh DISK`: a disk with the client and test updates; `tools/oldsystems/mac9.py` operates an emulated Mac. `URL=` makes the client get them from a server; QEMU's `sungem` network card works with 9.2. `BUILD=macos68k` takes the 68K client; one built with `-DUPDRAFT_TEST_SYSTEM6=ON` does on a newer Mac what it would do on System 6. `BIG=` puts a large file into a package, to watch the bars. The Mac starts from an install CD, read-only:
  `qemu-system-ppc -M mac99,via=pmu-adb -m 512 -display none -drive file=CD.toast,format=raw,media=cdrom,readonly=on -drive file=DISK,format=raw,media=disk -boot d -monitor unix:MON,server,nowait`.
  After about 50 seconds the keyboard opens the client: `mac9.py MON key:meta_l-w type:Updraft key:meta_l-o wait:2 type:Client key:meta_l-o wait:2 type:Updraft key:meta_l-o wait:20 shot:FILE.png`.
- `legacy_core_lint`: `cmake/LegacyCore.cmake` lists every file that the clients need. It asks the objects of the ordinary build, so it finds a missing one without an old compiler.
- `tst_old_watch`: how soon a client hears of a request. With `UPDRAFT_WATCH=FOLDER UPDRAFT_WATCH_FROM="http://10.0.2.2"` its case `realProgramsWatch` puts settings for real programs there and says how long each took.
- `tst_old_members`: joining, reports and settings against the real fleet server. With `UPDRAFT_WINDOWS95=IMAGE`, or `UPDRAFT_MACOS9_CD=CD.toast UPDRAFT_MACOS9_DISK=DISK HFS=<Retro68's toolchain/bin>`, its cases `aRealWindows95` and
  `aRealMacOs9` run the real programs in QEMU, each in about 3 minutes (`tools/win9x/run-on-windows95.sh`, `tools/oldsystems/run-on-macos9.sh`). Without them those two do nothing.
- `tst_old_finds`: finding the server with only a code, and again once it has moved. With `UPDRAFT_HERE=<this Mac's address>` and the variables above, its cases with the same names do it with the real programs. One at a time: both need UDP port 8445.
- `tst_old_members` with `UPDRAFT_RISCOS=PROGRAM`: its case `aRealRiscOs` starts the real server and calls `PROGRAM STEP CONFIG.JSN` for the steps `join`, `check` and `ask`. The program does each on a RISC OS that reaches this computer as 10.0.2.2, as in QEMU, and ends when it is done.
- `apps/updraft-macosx/test/run.sh`: the client on this Mac, native or the Intel build under Rosetta, without administrator rights, from a folder and from the fleet server. `signer.py` checks signatures with authorities of its own; `SIGNED=` and `TEAM=` name a signed application. `setup.sh` and installing a package are not tested.
  `snap` (built with it) draws the window into a picture after steps like `tab:1 press`; the controls look as on this Mac, not as on the old system, and the open tab's name is missing.
