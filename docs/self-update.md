# Updating Updraft itself

Every part of Updraft is kept up to date like any other software, once a person has granted its package. There is no updater of its own.

| Part | Package | Updated by | When |
|---|---|---|---|
| Agent | `updraft` | its helper `updraft-swap` | as its policy says; it restarts |
| Agent's window | Windows: in `updraft`. macOS, Linux: `updraft-window` | the agent | when it is hidden and nothing is going on in it. It comes back by itself |
| Fleet console | `updraft-fleet` | the agent | when it is closed, from the tray, too |
| Fleet server installed by a package (Windows, Linux) | `updraft-fleet-server` | the agent | in the maintenance window, then a check |
| Fleet server set up in the console | none: the console brings it | the console | when a newer console opens |

```
cmake -DUPDRAFT_BUILD_VERSION=1.3.0 build/release
cmake --build build/release --target updraft_release_packages          # every package this system can make
updraftctl release create updraft-1.3.0-linux-x64.upkg --to dir:/path/to/updates     # approve it like every release
updraftctl catalog --server URL grant updraft --name "Updraft"         # once for each package
updraftctl catalog --server URL grant updraft-window --name "Updraft window" --vendor-installer    # so for each .dmg
```

A `.dmg` is published as an installer: `updraftctl external add FILE.dmg --platform macos-arm64 -o window.json`, then `release create --product updraft-window --version 1.3.0 --external window.json`.
On Windows, `updraft_windows_installer`, `updraft_fleet_installer` and `updraft_fleet_server_installer` make the packages together with the installers (`installer/*/*.upkg` in the build folder).

Then put the version in the policy, on the console's Software page or with `updraftctl policy promote`. Channels, staged rollouts, recalls and maintenance windows work as for other products.

**Order:** server, agents, window, console. A newer server understands older agents and consoles.

## On a machine

- A part that is there already is adopted, also when somebody put it there by hand. One that isn't there is installed only when it is chosen or assigned.
- `"self_update": {"enabled": false}` switches all of it off for one machine; the fleet can set it too, and `locks` keeps it as it is.
- The console lists the parts with the machine's software. People at the machine don't see the agent in **Get software** and can't remove it, nor the fleet server. An approved `uninstall` can remove the server.
- Everything goes to the folder the part is in, so settings, services and state stay as they are.

## Ways back

| | |
|---|---|
| The new agent isn't up within 3 minutes | the helper puts the one before back. How this works: README, "Self-update" |
| A packaged server doesn't stay up for 30 seconds | the agent puts the version before back |
| A server set up in the console doesn't answer within 3 minutes, or doesn't stay | the console puts the version before back, and says so |
| A package was changed, or isn't approved | nothing is replaced |

A version that failed isn't tried again until the policy changes or somebody asks. Every other way to an older version needs a person, as always.

## The server's database

- **SQLite** is copied before a newer server first opens it: `fleet.sqlite.before-<version>`, beside it. The last two are kept.
- A copy is never put back by itself: what machines reported since would be lost. To use one, stop the server and put it in the database's place.
- An older server can work with a newer database, because tables only ever gain columns (a test checks).
- **PostgreSQL:** Updraft makes no copy. Make one before you update the server.

## A console without an agent

It says **Updraft Fleet 1.4.0 is available** on the overview when the approved policy names a newer one, and installs nothing.

## When it doesn't

| | |
|---|---|
| `external_installers.enabled` is off (it is on from the start) | a Mac doesn't update its window and console: a `.dmg` counts as a vendor's installer |
| It came with an `.msi` | a newer `.msi` updates it. Windows Installer would undo anything else |
| The agent isn't in a folder named `bin` | nothing: such an agent wasn't installed by a package |
| `agent.json` has a product with `"self": true`, or one called `updraft` | that one counts |
| The agent came as a `.deb` | it updates itself all the same; `dpkg` keeps naming the old version |
| Other people are signed in to the machine | only the window at the screen comes back. The others' open at their next sign-in |
| The Mac app isn't signed with one stable certificate | macOS may forget its switches in Privacy & Security after an update, and unattended screens stop until they are set again |
| The packager and the IDE as apps of their own | not covered. The console has both |
| Old systems | they replace client and window together, with a `self` product: [old-systems.md](old-systems.md) |

**Tried.** Macs are Apple silicon, under `launchd`:
- An agent of one person: agent, window and console from 0.2.0 to 0.3.0, with the console open at first. An agent that didn't start was put back; changed packages of window and console were refused and not tried again.
- An agent that runs as root, the usual one, on a fresh macOS 27.3 without Homebrew: agent, console in `/Applications` and window in `/opt/updraft`, twice in a row. That was a virtual machine with System Integrity Protection off.
  There macOS kept no program from changing an app, so it doesn't show whether it would elsewhere. The agent of one person ran with it on.
- **Linux** (Debian 13, arm64, `systemd`): the agent from its `.deb`, window, console and server from their packages, all from 0.27.0 to 0.28.0. The server's database was copied first.
- A server set up with the console's own code, but not from its window: updated with its database, and one that ended at once gave way.

- **Windows 11** (arm64, the agent as a service): agent with its window, console and server from their installers, all from 0.27.0 to 0.28.0. The window was open and came back by itself; the console waited until it was closed.

**Still missing:** the trial of an agent that runs as **root on a Mac with System Integrity Protection on**, as every ordinary Mac has it. macOS (App Management) may keep it from replacing its window or the console in `/Applications`.
Then nothing is replaced, the version before goes on working, and the agent reports the error. To try it: a Mac or a VM with the protection on, `csrutil status`, then an update of all three parts.
