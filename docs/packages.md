# OS packages

An agent can install, remove and refresh the machine's own OS packages, through its package manager, in two ways:

- a signed `packages` command, run once;
- a **package product**, whose version the signed policy decides, like any other product.

Both are off until the machine's owner turns `os_packages` on and lists the packages it may touch.

## The owner's settings

```json
"os_packages": {
  "enabled": true,
  "manager": "auto",
  "allow": ["open-vm-tools", "htop"],
  "remove": false,
  "upgrade": false,
  "timeout_minutes": 30
},
"guest_tools": {"auto": true}
```

- `manager`: `auto` (the first found of apt, dnf, zypper, yum, brew, winget) or one of them.
- `allow`: package names, or `"*"` for any. A command never widens it.
- `remove`: removing needs its own yes.
- `upgrade`: so does installing every waiting update, which goes past `allow`: it touches whatever is installed.
- `guest_tools.auto`: an agent in a VM whose guest tools are not running installs the ones for its hypervisor
  (`open-vm-tools`, or `qemu-guest-agent` and `spice-vdagent`) at start. They must be on `allow`; there is no bypass.

apt, dnf, yum and zypper run as root, so they need the system agent (`needs-system` otherwise). Their tools are taken
only from `/usr/bin`, `/bin`, `/usr/sbin` and `/sbin`, which is also their whole `PATH`. Homebrew never runs as root
(`needs-user`) and comes from its own prefixes. Windows' winget was verified on Windows 11 arm64: the agent, as SYSTEM, installs machine-wide from the community source.

| Backend | Install | Remove | Refresh | Installed version |
|---|---|---|---|---|
| apt | `apt-get -y -q -o DPkg::Lock::Timeout=300 install name=version` | `... remove name` | `apt-get update` | `dpkg-query -W` |
| dnf / yum | `dnf -y install name-version` (`downgrade` to go back) | `dnf -y remove name` | `dnf -y makecache` | `rpm -q` |
| zypper | `zypper -n install name=version` (`--oldpackage`) | `zypper -n remove name` | `zypper -n refresh` | `rpm -q` |
| brew | `brew install name` (newest only) | `brew uninstall name` | `brew update` | `brew list --versions` |
| winget | `winget install --exact --silent --scope machine --source winget --id name [--version v]` | `winget uninstall ...` | `winget source update` | none |

Names are a letter or digit, then letters, digits and `+ . _ -`, and never end in `-` (apt reads a trailing `-` in an
install as "remove"). Versions add `:` and `~`. Every name and version is a separate argument, never run through a shell.

## The packages command

```
updraftctl fleet push ... --action packages --install open-vm-tools --install htop=3.3.0-4
updraftctl fleet push ... --action packages --remove htop
updraftctl fleet push ... --action packages --refresh
updraftctl fleet push ... --action packages --upgrade
```

**Every waiting update (`--upgrade`).** Refreshes the lists, then runs the package manager's own upgrade: `apt-get
--with-new-pkgs upgrade` (never removes a package, and keeps configuration files somebody changed), `dnf -y upgrade`, `zypper -n
update` or `brew upgrade --formula`. Afterwards the agent asks apt or dnf what is still waiting and says so; with the others
that is "not known". Updates may stay behind for good reasons (held back, or handed out in stages), so a number above 0 is not a
failure. An upgrade can restart services, and nothing restarts the machine (see [restarts.md](restarts.md)). Give it time: raise `timeout_minutes` where 30
minutes may be too short, because a package manager stopped part-way leaves work half done. winget refuses it (`unsupported`):
Windows' own updates do not come from there, nor macOS' from brew. To take a fleet along in steps, stage it:
`updraftctl fleet rollout create ... --upgrade --ring 5% --ring everyone`.

The command's output is the package manager's own, then one line per package with the version installed afterwards.
The result comes from that check, not from the tool's exit code alone. An install is `applied` when every package is at
the version asked for (or at any version, when none was named), and that includes "already there". It fails with
`missing` when the tool said yes but the package is not there. Other failures are `locked` (another install holds the
package database), `exit`, `timeout` and `start`. The result record carries `versions`.

Commands run one at a time; one that arrives while another runs is `queued`, up to 16. The queue survives a restart. A
command that was running when the agent stopped is reported as failed (`interrupted`): what it changed is not known.

## Package products

```json
"products": [{"name": "vm-tools", "package": {"name": "open-vm-tools"}, "health_check": ["/usr/bin/vmware-toolbox-cmd", "-v"]}]
```

The signed policy versions it in its own section, because distro versions are not semver:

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
  with downgrades allowed. `latest` and a target that keeps failing are tried at most once per check interval.
- Installs wait for the same gates as any automatic install: pause, the maintenance window, metered connections and the
  product's `install_schedule`. They share the command queue, so they never fight over the package lock.
- A failed health check goes back to the version that was there before. That target is not tried again until the policy
  names another. When the repositories no longer have the old version, the agent logs `rollback-unavailable`; it never
  reports a pass.
- The version shows as the `package.<name>.version` fact, which rules compare as dpkg or rpm does. Without a version
  `package.<name>.state` says why: `absent`, or `unknown` when the agent cannot tell. See [vulnerabilities.md](vulnerabilities.md). Package products do
  not appear in the release products' state reports, whose versions are semver.
