# Updraft

Updraft keeps the software on your computers up to date, and lets you look after all of them from one window. An agent on each computer installs what you approved and goes back by itself when a new version doesn't start.
It runs on Windows, macOS and Linux, on [Haiku](docs/haiku.md), and on [old systems](docs/old-systems.md) back to Windows 3.1 and System 6. Updates come from GitHub Releases, any web server, a folder, or a fleet server of your own.

![The fleet console: its machines, and one of them](docs/screenshots/console-5-machine-light.png)

| Program | What it is |
|---|---|
| `updraftd`, `updraft` | the agent, and its window with a tray or menu bar icon |
| `updraft-fleet` | the fleet console: machines, rollouts, compliance, scripts, screens |
| `updraftfleetd` | the fleet server: collects reports and passes on what people approved. It can't forge a person's approval |
| `updraft-packager` | makes a package and an approved release out of any file. Also a page of the console |
| `updraft-ide` | writes installer scripts, with a preview and a build. Also a window of the console |
| `updraftctl` | all of it for the command line |

## Install

One installer for each system, on the [releases page](https://github.com/jonfast565/Updraft/releases). **Updraft Fleet is a tick box in it**, where the system is new enough.

| System | File |
|---|---|
| Windows 10 and 11 | `Updraft-<version>-windows-<x64 or arm64>.msi` |
| Mac | `Updraft-Setup-<version>-macos-arm64.dmg` |
| Linux | `Updraft-Setup-<version>-linux-<x64 or arm64>`: make it executable and start it; `/S` installs without a window. Needs the package `curl` |
| Windows 2000 to 8.1 | `Updraft-<version>-windows-2000-to-8.1.msi` |
| Windows 95 to Me, NT 3.1 to 4 | `Updraft-Setup-<version>-windows-95-to-nt4.exe` |
| Windows 3.1 | `Updraft-Setup-<version>-windows-3.1.exe` |
| RISC OS 5 | `Updraft-<version>-riscos-5.zip`: drag `!Updraft` out of it |
| System 6 to Mac OS 9, Mac OS X on Intel | [docs/old-systems.md](docs/old-systems.md#installing) |

Updraft then asks once whether to keep itself up to date ([docs/self-update.md](docs/self-update.md)).

## Set up a fleet

1. Install Updraft with **Updraft Fleet** on your own computer and open it.
2. **Set up a fleet…** makes the keys, the server and your account. On Windows the server has [an installer of its own](docs/windows.md).
3. Save the copy of the main key somewhere else.
4. **Add a machine…** gives you a code. Whoever installs Updraft there types it in.
5. Bring out software: the page **Software**, or [`updraftctl`](docs/updraftctl.md).

## Try it without installing anything

With a [build](#build-and-test), from this folder. Everything lands in `/tmp/sb`, and the last line takes it out again:

```
export PATH="$PWD/build/mac-debug/apps/updraftctl:$PATH"
updraftctl package   examples/hello-app/hello.uds --payload examples/hello-app/payload -o /tmp/hello.upkg
updraftctl run       /tmp/hello.upkg --sandbox /tmp/sb --instdir /tmp/sb/inst --save-log /tmp/hello.log
updraftctl uninstall /tmp/hello.upkg --log /tmp/hello.log --sandbox /tmp/sb
```

## Build and test

Qt 6.8 or newer, CMake, Ninja and a C++20 compiler. What else each system needs: [docs/building.md](docs/building.md).

```
cmake --preset mac-debug
cmake --build --preset mac-debug
ctest --preset mac-debug -E native
```

## Guides

**For whoever looks after machines**

- The console: [fleet console](docs/fleet-console.md), [software catalogue](docs/software-portal.md), [alerts](docs/alerts.md), [your key and two people](docs/approval-keys.md)
- On machines: [commands](docs/commands.md), [screens](docs/desktop.md), [terminal](docs/terminal.md), [services and logs](docs/manage.md), [files](docs/files.md), [accounts of the machines](docs/local-accounts.md), [collecting files](docs/collect.md), [restarts](docs/restarts.md), [waking](docs/wake.md)
- Systems: [what works on which system](docs/platforms.md), [packages and system updates](docs/packages.md), [system settings](docs/system-settings.md), [virtual machines](docs/vms.md), [machines nobody visits](docs/home-lab.md), [build pools](docs/build-pool.md), [network boot](docs/netboot.md), [Windows](docs/windows.md), [Haiku](docs/haiku.md), [old systems](docs/old-systems.md)
- Rules: [the rule language](docs/rule-language.md), [known vulnerabilities](docs/vulnerabilities.md), [days and times in words](docs/schedule-rules.md)
- The agent: [its settings](docs/agent-settings.md), [what leaves a machine](docs/reports.md), [self-service](docs/self-service.md), [updating Updraft itself](docs/self-update.md), [packages from a machine nearby](docs/nearby.md)

**For whoever publishes software**

- [Packager](docs/packager.md), [making installers](docs/installers.md), [script IDE](docs/ide.md), [the script language](docs/uds-grammar.md)
- [Vendors' installers](docs/external-installers.md), [updraftctl](docs/updraftctl.md)

**For whoever runs the server**

- [The fleet server](docs/fleet-server.md), [accounts and signing in](docs/accounts.md), [finding it](docs/finding-servers.md), [AI clients](docs/mcp.md), [connections](docs/live.md)
- [Security](docs/security.md), [certificates and the trust file](docs/central-control.md), [encrypted scripts](docs/encrypted-scripts.md), [when something is stolen](docs/stolen.md)

**For whoever works on Updraft**

- [How it is put together](docs/architecture.md), [building](docs/building.md), [conventions](docs/conventions.md), [versions](docs/versions.md), [releasing](docs/releases.md)
- [Security audit](docs/SECURITY-AUDIT.md), [for an outside reviewer](docs/outside-review.md)
- [Not tried yet](docs/not-tried.md), [ideas](docs/ideas.md)

## Security

- A machine believes one certificate, your fleet's root. It checks every approval itself, over the exact bytes.
- The server is not trusted: who steals it can't run scripts or open screens. [What they can do](docs/stolen.md).
- Machines report little unless you switch more on: [what leaves a machine](docs/reports.md).
- Nobody outside the project has reviewed it yet. [What to know before you rely on it](docs/security.md).

## Licence

[GNU AGPL, version 3](LICENSE), with [two exceptions](LICENSE-EXCEPTIONS.md): installers you make with Updraft are yours, for software under any terms, and the clients for old systems may be linked with their compilers' libraries.
Whoever passes on a changed Updraft, or lets others use one over a network, has to offer its source under the same licence.
What others wrote that is in Updraft keeps its own terms: [installer/licences](installer/licences/THIRD-PARTY.txt), and `libs/legacy/cross/zlib` in the source.
