# Updraft on Haiku

The agent and its window run on Haiku R1/beta6 (x86_64). Platform name: `haiku-x64`. All trials were in a virtual machine (QEMU), none on a real computer.

## Install

There is no `.hpkg`: Haiku shows the files of a package read-only, so the agent could not update itself. It goes into a folder instead. Build it on Haiku:

```bash
pkgman install -y cmake ninja gcc curl_devel openssl3_devel sqlite_devel libsodium_devel zstd_devel zlib_devel libpng16_devel libpcre2_devel pugixml_devel boost1.90_devel libidn2_devel libutf8proc_devel libopus_devel speexdsp_devel
pkgman install -y qt6_base_devel qt6_declarative_devel qt6_tools_devel qt6_svg_devel qt6_shadertools_devel   # for the window; without it only the agent is built
cmake -S . -B build -G Ninja -DUPDRAFT_BUILD_TESTS=OFF -DUPDRAFT_BUILD_CONSOLE=OFF
cmake --build build
cmake --install build --prefix /boot/system/non-packaged/apps/Updraft
```

Join the fleet with the command the console shows, then:

```bash
/boot/system/non-packaged/apps/Updraft/bin/updraftd install-service
shutdown -r
```

Its window starts at login when it has a link there:

```bash
ln -s /boot/system/non-packaged/apps/Updraft/bin/updraft ~/config/settings/boot/launch/
```

`launch_daemon` reads its jobs only when Haiku starts, so the agent runs from the next start on. After that, `launch_roster stop|start|restart x-vnd.updraft-agent` work at once.

## Where things are

| What | Where |
|---|---|
| Settings | `/boot/system/settings/updraft/agent.json` |
| State, database | `/boot/system/var/updraft` |
| The service | `/boot/system/settings/launch/updraft` |
| Your own certificate authority, when the fleet server's certificate comes from one | `/boot/system/settings/updraft/ca.pem` (Haiku has no place to add one) |
| The computer's id | `/boot/system/settings/updraft/machine-id`, made at the first start, because Haiku has none. Copy a disk and both computers have the same one: delete it on the copy |

## What is different

- **One person.** Haiku has one user, who may do everything. Nothing on it keeps that person out of the agent's files: treat such a computer as its user's.
- **Packages** go through `pkgman`: the newest version only, and always with its dependencies. Installing a package can ask for a restart. Before a [removal](packages.md#removing) the agent asks `pkgman` what would go along, and removes nothing when that is more than was asked for: taking `zlib` away would take most of the system with it.
- **Files of a package** are left alone: `/boot/system` and `~/config`, except their `non-packaged`, `settings`, `var` and `cache`. That includes `packages`: a file put there installs software, and one deleted there removes it.
- **Updating the agent** works as elsewhere, see [self-update.md](self-update.md). A package carries no symbolic links and never writes over one, so it holds plain files: what `cmake --install` makes.
- **Services** that a package installs become jobs of `launch_daemon`. They start through `/bin/env`, because Haiku hands a job its own path again as the first argument.
- **Restarting** from the console works as in [restarts.md](restarts.md). A program with unsaved work holds it up until the person answers.
- **Its windows** are drawn without OpenGL, because Haiku's driver for it crashes now and then.
- **[Self-service](self-service.md):** the computer's health without that of its disks, programs, and asking for help. No services, and no administrator for a time, as its one user has all rights.
- **Not on Haiku:** environment variables set by a package's script (`EnvSet` and `EnvPath…` fail, and the install is undone), scheduled tasks, firewall rules, file types, disk encryption and Secure Boot (reported as *unsupported*, never as passed), virtual machines, the boot server, and a list of waiting system updates. What a command could ask for of these is [switched off in the console](fleet-console.md#what-a-machine-cant-do) for a machine with Haiku.

Screen sharing: see [docs/desktop.md](desktop.md).

## Tried

On R1/beta6 in emulation, for 0.38.0: scripts that wanted to overwrite, delete, move or add files of packages, each refused, and a program in its own folders, installed and deleted; a removal through `pkgman`, refused while another package would go along and done once both were named.
The agent itself was only built and started this time. Its test suites don't all pass there: those of scripts with `EnvSet` fail, and one that asks `ps` for something Haiku's doesn't know.
