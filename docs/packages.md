# OS packages and software updates

An agent can install, update and remove the machine's own OS packages, through its package manager, in two ways:

- an approved `packages` command, run once;
- a **package product**, whose version the approved policy decides, like any other product.

Both touch only packages that a person let in with a [grant](software-portal.md#grants) (`updraftctl catalog grant NAME --system apt=NAME`), and the machine's owner can turn them off. The operating system's own
updates are a third thing, with a yes of their own (`os_updates`, [below](#the-operating-systems-own-updates)).

| To push | Linux | macOS | Windows | Haiku |
|---|---|---|---|---|
| `--update NAME`: named software | apt, dnf, yum, zypper | brew | winget | pkgman |
| `--upgrade`: all software | the same | brew | winget | pkgman |
| `--system-update`: the system itself | the same as `--upgrade` | `softwareupdate` | Windows Update | the same as `--upgrade`, not tried |
| `--force-update KB`: named updates, now | no | no | Windows Update | no |
| `--hold-updates`, `--hold-update KB`: not before a day | no | no | Windows Update | no |

## Who decides what

A computer's package manager expects to be the only one that changes its files. So there is one owner for each file and one decider for each version:

| | |
|---|---|
| A file of a system package | is the package's. An Updraft package can't overwrite, move or delete it: [below](#files-of-a-package) |
| A version the policy names | is held, so the system's own updates leave it there: [below](#a-version-the-policy-names-is-held) |
| Everything else | is the system's. Updraft changes it only when somebody asks |
| Other packages that a removal would take along | stay, and so does the package: [below](#removing) |
| The agent, when it came as a `.deb` | is updated by the next `.deb`, through `apt-get`: [self-update.md](self-update.md) |

macOS and Windows have no such owner, so none of this applies there.

## The owner's settings

```json
"os_packages": {
  "enabled": true,
  "manager": "auto",
  "remove": true,
  "upgrade": false,
  "timeout_minutes": 30
},
"os_updates": {"enabled": false, "timeout_minutes": 120, "hold": false, "max_hold_days": 35},
"guest_tools": {"auto": true}
```

- `manager`: `auto` (the first found of apt, dnf, zypper, yum, brew, winget, pkgman) or one of them.
- `enabled` and `remove` are on unless the settings say otherwise; nothing happens without a grant for the package.
- `upgrade`: installing every waiting update needs its own yes, because it goes past the grants: it touches whatever is installed. Updating
  named packages needs only their grants.
- `os_updates.enabled`: the operating system's own updates. Nothing in `os_packages` turns it on.
- `os_updates.hold`: on Windows, a command may hold updates back, for at most `max_hold_days` (1 to 365). It does not need `enabled`.
- `guest_tools.auto`: an agent in a VM whose guest tools are not running installs the ones for its hypervisor
  (`open-vm-tools`, or `qemu-guest-agent` and `spice-vdagent`) at start. This switch is the yes for them; they need no grant.

apt, dnf, yum and zypper run as root, so they need the system agent (`needs-system` otherwise). Their tools are taken
only from `/usr/bin`, `/bin`, `/usr/sbin` and `/sbin`, which is also their whole `PATH`. Homebrew never runs as root
(`needs-user`) and comes from its own prefixes. Windows' winget was verified on Windows 11 arm64: the agent, as SYSTEM, installs machine-wide from the community source.

| Backend | Install | Remove | Refresh | Installed version |
|---|---|---|---|---|
| apt | `apt-get -y -q -o DPkg::Lock::Timeout=300 install name=version` | `... remove name` | `apt-get update` | `dpkg-query -W` |
| dnf / yum | `dnf -y install name-version` (`downgrade` to go back) | `dnf -y remove name` | `dnf -y makecache` | `rpm -q` |
| zypper | `zypper -n install name=version` (`--oldpackage`) | `zypper -n remove name` | `zypper -n refresh` | `rpm -q` |
| brew | `brew install name` (newest only) | `brew uninstall name` | `brew update` | `brew list --versions` |
| pkgman (Haiku) | `pkgman install -y name` (newest only) | `pkgman uninstall -y name` | `pkgman refresh` | `pkgman search -i -D -s name` |
| winget | `winget install --exact --silent --scope machine --source winget --id name [--version v]` | `winget uninstall ...` | `winget source update` | none |

Names are a letter or digit, then letters, digits and `+ . _ -`, and never end in `-` (apt reads a trailing `-` in an
install as "remove"). Versions add `:` and `~`. Every name and version is a separate argument, never run through a shell.

## The packages command

```
updraftctl fleet push ... --action packages --install open-vm-tools --install htop=3.3.0-4
updraftctl fleet push ... --action packages --remove htop
updraftctl fleet push ... --action packages --refresh
updraftctl fleet push ... --action packages --update openssl --update curl
updraftctl fleet push ... --action packages --upgrade
updraftctl fleet push ... --action packages --system-update
```

**Named updates (`--update`).** The newest version of each package, only where it is installed: a machine without it is left
without it, and says so. In the command this is `upgrade` with names. An agent from before this refuses the whole command
(`upgrade takes no packages`), and does nothing.

**Every waiting update (`--upgrade`).** Refreshes the lists, then runs the package manager's own upgrade: `apt-get
--with-new-pkgs upgrade` (never removes a package, and keeps configuration files somebody changed), `dnf -y upgrade`, `zypper -n
update`, `brew upgrade --formula` or `winget upgrade --all`. Afterwards the agent asks apt or dnf what is still waiting and says so; with the others
that is "not known". Updates may stay behind for good reasons (held back, or handed out in stages), so a number above 0 is not a
failure. An upgrade can restart services, and nothing restarts the machine (see [restarts.md](restarts.md)). Give it time: raise `timeout_minutes` where 30
minutes may be too short, because a package manager stopped part-way leaves work half done. winget updates
what is installed machine-wide and what its community source knows. To take a fleet along in steps, stage it:
`updraftctl fleet rollout create ... --upgrade --ring 5% --ring everyone`.

The command's output is the package manager's own, then one line per package with the version installed afterwards.
The result comes from that check, not from the tool's exit code alone. An install is `applied` when every package is at
the version asked for (or at any version, when none was named), and that includes "already there". It fails with
`missing` when the tool said yes but the package is not there. Other failures are `locked` (another install holds the
package database), `exit`, `timeout` and `start`. The result record carries `versions`.

Commands run one at a time; one that arrives while another runs is `queued`, up to 16. The queue survives a restart. A
command that was running when the agent stopped is reported as failed (`interrupted`): what it changed is not known.

### Removing

Before a removal the agent asks what would go along: `apt-get -s remove`, `rpm -e --test` for dnf, yum and zypper, or `pkgman uninstall` on Haiku, which lists its changes and then asks; the agent answers no.

- **If a package that nobody named would go too, nothing is removed.** The result is `takes-along`, and its output has the names. To remove them all, name them all; each needs its grant.
- An answer the agent can't read removes nothing either (`output`).
- dnf doesn't clear unused dependencies on the side (`clean_requirements_on_remove=False`).

Installs keep configuration files that somebody changed, as upgrades do.

**When a machine refuses,** its answer names the reason:

| | |
|---|---|
| `packages-off`, `os-updates-off` | its owner's switch is off |
| `remove-off`, `upgrade-off` | the owner allows neither removing nor updating everything |
| `not-granted` | nobody [granted](software-portal.md) this package |
| `pinned` | the policy decides this package |
| `no-manager` | the package manager isn't there |
| `needs-system` | `apt`, `dnf` and `zypper` need an agent that runs as root |

## Files of a package

An `.upkg` runs as root, so it could write anywhere. Before it changes a file, the agent asks whose it is: `dpkg-query -S`, `rpm -qf`, and on Haiku the path says it.

- **Refused:** to overwrite, move, delete or `chmod` a file of a package, and to delete a folder with one in it. The message names the file and the package, and the install is undone like after every failed step.
- **Allowed:** to edit a configuration file (`conffiles`, rpm's `%config`), because package managers keep such changes. Moving or deleting it is refused.
- **Unknown is refused,** for example when `dpkg` doesn't answer.
- Uninstalling leaves a file that a package owns by now, and says so.
- The fleet's [kept files](system-settings.md) go by the same rule.
- A script has no switch for it. Put the program into a folder of its own, such as `/opt/NAME`.

Systems without `dpkg` and `rpm` (Arch, Alpine) aren't checked: there nobody is known to own anything.

**Tried** on Arm, in containers: Debian 13, Fedora 45, Rocky 9 and openSUSE Leap, each with a script that wanted to overwrite and delete `/usr/bin/cat`. On Haiku R1/beta6 the same with `/bin/cat`, and with the files in `/boot/system/packages`.

## The operating system's own updates

`--system-update` needs `os_updates` on the machine and the system agent (`os-updates-off` and `needs-system` otherwise). It
**never restarts** a machine: push a [restart](restarts.md) afterwards.

- **Linux:** the system is packages, so this is `--upgrade`. The owner's `os_updates` is the yes for it.
- **macOS:** `softwareupdate --list`, then `--install` with the labels that need no restart, then the list again: what is still
  there was not installed, whatever the tool said. **macOS itself is left**, and the result is `failed`, `restart-needed`, with
  its name: those updates restart the Mac, and on Apple silicon they want the password of somebody who owns it. The agent has
  none and asks for none. It never accepts a licence.
- **Windows:** Windows Update's own API, from a fixed PowerShell script. It takes what Windows Update offers, except new versions of
  Windows, updates that ask questions and updates whose licence nobody accepted; those are listed as left. The result says how
  many were installed, failed and left, and whether Windows finishes at its next restart. `locked` means another install is
  running, `restart-needed` that Windows has to restart first. Where updates come from (Microsoft or a WSUS server) stays the
  machine's own setting.

`os.updates_pending` ([reports.md](reports.md)) says how many are waiting, so a rule can find the machines and carry this as its fix.

Not verified: no update was really installed with it on macOS or Windows. The Mac's list was read for real, and Windows' own
count of waiting updates; installing is tested against stand-ins for the tools.

### Holding Windows updates back, and forcing them

```
updraftctl fleet push ... --action packages --hold-update KB5127648 --until 2027-01-15   # one update
updraftctl fleet push ... --action packages --hold-updates --until 2027-01-15             # every update
updraftctl fleet push ... --action packages --release-update KB5127648
updraftctl fleet push ... --action packages --release-updates
updraftctl fleet push ... --action packages --force-update KB5127648                       # install it now
```

In the console these are operations of **Packages and OS updates**, with a field for the day and a tick for each update a
chosen machine reported.

- **Every hold ends.** On its last day the agent lifts it, also when nobody is there to release it. It looks every 6 hours. When the owner
  turns `hold` off, it lifts what is held.
- **One update** is hidden from Windows Update, as a person can do with Microsoft's own tool. An update that Windows calls mandatory
  cannot be hidden.
- **Every update** uses Windows' own pause: the policy dates `PauseQualityUpdatesStartTime` and `PauseFeatureUpdatesStartTime` with their `Defer…` switches.
  Windows allows 35 days at most. While it lasts, `--system-update` is refused (`updates-held`).
- **Only its own settings are undone.** A pause that a group policy or a management product set stays, and the command says `managed`.
- **Forcing** installs the named updates from what Windows Update offers this machine, held or not, and ends their hold. It needs
  `os_updates.enabled`, and like every system update it never restarts the machine. An update that is not offered is `not-offered`.
- Microsoft does not document what automatic updates do with a hidden update; the agent's own `--system-update` leaves it alone.
- If a person hid an update themselves and a hold names it too, it is shown again when the hold ends. An agent that is removed while it
  holds single updates leaves them hidden: release first. A pause ends by itself.

| Code | Means |
|---|---|
| `windows-only` | the machine does not run Windows |
| `hold-off` | the owner has not turned `os_updates.hold` on |
| `hold-ended`, `hold-too-long` | the day is not after today; later than the owner (or Windows' 35 days) allows |
| `updates-held` | everything is held back; release it, or force an update by number |
| `managed` | somebody else's policy already decides |
| `not-offered` | Windows Update does not offer it to this machine |

`os.updates_waiting`, `os.updates_held` and `os.updates_on_hold` ([reports.md](reports.md)) show it to rules and to the console.

Not verified: nothing was really hidden, paused or force-installed on Windows. The scripts are read by PowerShell's own parser there, and the
pause is written and removed in a test key of the registry.

## Package products

```json
"products": [{"name": "vm-tools", "package": {"name": "open-vm-tools"}, "health_check": ["/usr/bin/vmware-toolbox-cmd", "-v"]}]
```

The approved policy versions it in its own section, because distro versions are not semver:

```json
"packages": {
  "vm-tools": {
    "channels": {"stable": "latest", "lts": "2:12.5.0-1~deb13u1"},
    "pins": {"host-group:lab": "2:12.4.0-1"},
    "platform_overrides": {"linux-arm64": {"stable": "2:12.5.0-1"}}
  }
}
```

- A channel names one version or `latest` (refresh, then install the newest). There is no staged rollout, recall or
  schedule here: the parser refuses those keys with a reason rather than ignore them.
- Each policy check compares the target with what is installed. A version the package manager says is older is installed
  with downgrades allowed, if [a person approved for it](central-control.md#going-back-to-an-older-version). `latest` and a target that keeps failing are tried at most once per check interval.
- Installs wait for the same gates as any automatic install: pause, the maintenance window, metered connections and the
  product's `install_schedule`. They share the command queue, so only one holds the package lock.
- A failed health check goes back to the version that was there before. That target is not tried again until the policy
  names another. When the repositories no longer have the old version, the agent logs `rollback-unavailable`; it never
  reports a pass.
- The version shows as the `package.<name>.version` fact, which rules compare as dpkg or rpm does. Without a version
  `package.<name>.state` says why: `absent`, or `unknown` when the agent cannot tell. See [vulnerabilities.md](vulnerabilities.md). Package products do
  not appear in the release products' state reports, whose versions are semver.

### A version the policy names is held

Otherwise the system's nightly updates would move past it, and the agent would go back, every day. So once a version the policy names is installed, the agent
holds it with the system's own means: `apt-mark hold`, `dnf versionlock add` or `zypper addlock`.

> **A held package gets no security updates from the system** until the policy names a newer version. Name `latest` where that matters more.

- The agent writes down which holds are its own before it sets them, and lifts only those: for its own install, when the policy says `latest` or no longer names the package, when `os_packages` is switched off, and when the agent's `.deb` is removed.
- **A hold that a person set stays.** The package is left as it is, and the agent says why (`held-here`).
- **dnf** needs its plugin for this. Without it nothing is held (`no-holds`): `dnf install python3-dnf-plugin-versionlock`. The agent doesn't install it by itself.
- **yum 3** (CentOS 7), brew, winget and pkgman hold nothing.
- A `packages` command for such a package is refused (`pinned`): change the policy instead.

**Tried** on Debian 13 with the agent as a service: a pinned version stayed through `apt-get upgrade`, `latest` let it go, a person's hold stayed, and removing the agent lifted its own. On Fedora, Rocky and openSUSE only the commands and their output were tried, not the agent.
