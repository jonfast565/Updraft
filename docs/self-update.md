# Updating Updraft itself

Every part of Updraft is kept up to date like any other software, once a person has granted its package. There is no updater of its own.
A computer of a fleet gets what its fleet approved. **One without a fleet can get it from Updraft's own project** (next section).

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
On Windows, `updraft_windows_packages` makes the packages (`installer/*/*.upkg` in the build folder).

Then put the version in the policy, on the console's Software page or with `updraftctl policy promote`. Channels, staged rollouts, recalls and maintenance windows work as for other products.

**Order:** server, agents, window, console. A newer server understands older agents and consoles.

## A computer without a fleet

Updraft asks once: **Keep Updraft up to date?** Later it is in **Settings**. From then on new versions of Updraft, and of Updraft Fleet where it is installed, install by themselves.
On a computer that belongs to a fleet it doesn't ask.

| | |
|---|---|
| Whom it believes | the root certificate that this version has built in (`cmake/UpdraftHome.cmake`). A build without one offers nothing |
| Where the versions are | GitHub: the releases, and the branch `updates` with who may approve, what is approved and which packages may be installed |
| Token | none: the repository is public. Only a copy of the project in a private repository needs one, with "Contents: read". **It can read the source code, too**, because GitHub has no narrower right |
| Where the token is | in `agent.json`, which only its owner can read. Another one goes into **Settings** |
| What it sends | nothing about the computer. GitHub sees its address |

- All of it is checked before anything is written. When the updater doesn't start, it is as before.
- `updraftd keep-updated --look` says what is there. The window hands the token over in a private file that is removed as it is read: an administrator's prompt has no other way that others can't see.
- **A computer that was given a token before** the repository became public notices within a day, and at once when GitHub refuses the token. It then takes the token out of its settings.
- **Joining a fleet later** replaces all of this: from then on the fleet decides.
- Updraft Fleet can be added later in **Get software**, where the system is new enough for it.
- Approvals run out after 90 days, unless they are [renewed](releases.md#approving-it-for-computers-without-a-fleet). Without a new one, computers stay on the version they have.

The installer with [Updraft Fleet as a tick box](screenshots/setup-parts-light.png).

**Tried** with throwaway keys and a stand-in for GitHub: Debian 13 and Windows 11, both on Arm. Installing, a wrong token, updating every part, adding Updraft Fleet later, uninstalling; on Debian also the repository becoming public.
**Not tried:** the whole way on a Mac, Intel and AMD processors, other Linux distributions, and GitHub itself.

## On a machine

- A part that is there already is adopted, also when somebody put it there by hand. One that isn't there is installed only when it is chosen or assigned.
- `"self_update": {"enabled": false}` switches all of it off for one machine; the fleet can set it too, and `locks` keeps it as it is.
- The console lists the parts with the machine's software. People at the machine don't see the agent in **Get software** and can't remove it, nor the fleet server. An approved `uninstall` can remove the server.
- Everything goes to the folder the part is in, so settings, services and state stay as they are.

## Ways back

| | |
|---|---|
| The new agent isn't up within 3 minutes | the helper puts the one before back. [How](#a-self-product) |
| A packaged server doesn't stay up for 30 seconds | the agent puts the version before back |
| A server set up in the console doesn't answer within 3 minutes, or doesn't stay | the console puts the version before back, and says so |
| A package was changed, or isn't approved | nothing is replaced |

A version that failed isn't tried again until the policy changes or somebody asks. Every other way to an older version needs a person, as always.

## A self product

How the agent replaces itself. The part `updraft` works this way, and so does a product of your own with `"self": true` in `agent.json`.

1. The agent copies its helper `updraft-swap` into `<state_dir>/swap/`, writes a plan beside it, starts it and ends.
2. The helper installs the new version, with everything needed to undo it, and starts the agent: `self_restart_command`, or `launchctl kickstart -k`, `systemctl restart updraftd`, `sc start UpdraftAgent`.
3. The new agent runs for `self_confirm_ms` (30 seconds) and confirms. Then the old version is let go.
4. Without that within `self_swap_timeout_ms` (3 minutes) the helper stops the agent (`self_stop_command`), puts the old version back and starts it. The new one isn't tried again until somebody asks.

- Each step is on the disk before it is done. If the computer goes off in between, the next start of the agent goes on from there; by hand it is `updraft-swap --dir <state_dir>/swap`.
- The helper has to outlive the agent. The service files of `updraftd install-service` see to that (`KillMode=process`, `AbandonProcessGroup`); your own needs it, too.

## An agent from its .deb

`apt-get` installs the new `.deb`, with whatever it needs, and the helper waits for the new agent as always.

- The release needs the `.deb` beside the `.upkg`: `updraftctl release create … --linux-installer linux-x64=updraft-agent_1.3.0_amd64.deb`. `release.sh approve` does that by itself.
- **The way back** is the `.deb` of the version before. The agent keeps the one it installed last. If it has none, it first fetches the approved one of the version that runs.
  If there is none, it changes nothing and says so: install the newer `.deb` by hand.
- **From 0.37 or older** the first update still goes the old way, so `dpkg` names the old version until the update after it.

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
| It came as a `.deb` | a newer `.deb` updates it, so `dpkg` always names the version that runs: [below](#an-agent-from-its-deb) |
| Somebody holds that `.deb` (`apt-mark hold updraft-agent`) | nothing, until the hold is lifted |
| Other people are signed in to the machine | only the window at the screen comes back. The others' open at their next sign-in |
| The Mac app isn't signed with one stable certificate | macOS may forget its switches in Privacy & Security after an update, and unattended screens stop until they are set again |
| The packager and the IDE as apps of their own | not covered. The console has both |
| Old systems | the same rule: they replace client and window together, by an `.msi` where they came by one, and without a fleet go by Updraft's own releases: [old-systems.md](old-systems.md#the-client-itself) |

**Tried.** Macs are Apple silicon, under `launchd`:
- An agent of one person: agent, window and console from 0.2.0 to 0.3.0, with the console open at first. An agent that didn't start was put back; changed packages of window and console were refused and not tried again.
- An agent that runs as root, the usual one, on a fresh macOS 27.3 without Homebrew: agent, console in `/Applications` and window in `/opt/updraft`, twice in a row. That was a virtual machine with System Integrity Protection off.
  There macOS kept no program from changing an app, so it doesn't show whether it would elsewhere. The agent of one person ran with it on.
- **Linux** (Debian 13, arm64, `systemd`): the agent from its `.deb`, window, console and server from their packages, all from 0.27.0 to 0.28.0. The server's database was copied first.
- **An agent by its `.deb`** (Debian 13, arm64, `systemd` in a container): from 0.38.0 to two newer versions and, after 3 minutes, back from one that didn't start. `dpkg -l` and `dpkg -V` agreed each time.
- A server set up with the console's own code, but not from its window: updated with its database, and one that ended at once gave way.

- **Windows 11** (arm64, the agent as a service): agent with its window, console and server from their installers, all from 0.27.0 to 0.28.0. The window was open and came back by itself; the console waited until it was closed.

**Still missing:** the trial of an agent that runs as **root on a Mac with System Integrity Protection on**, as every ordinary Mac has it. macOS (App Management) may keep it from replacing its window or the console in `/Applications`.
Then nothing is replaced, the version before goes on working, and the agent reports the error. To try it: a Mac or a VM with the protection on, `csrutil status`, then an update of all three parts.
