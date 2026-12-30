# Versions

All of Updraft has one version: agent, window, console, server, packager, IDE, setup, command line and the clients for old systems.
It is in `cmake/UpdraftVersion.cmake` and nowhere else; `tests/version_lint.cmake` checks that.

| Part | Goes up when |
|---|---|
| Major | It stays 0 until Updraft is used in production. 1.0.0 is the owner's decision |
| Minor | A line of features lands on `main` |
| Patch | Only fixes land |

After that, `tools/release/release.sh` builds and releases it: [releases.md](releases.md).

`UPDRAFT_BUILD_VERSION` builds the same sources under another version, to try an update: [self-update.md](self-update.md).

## Where it shows

- Every program: `--version`. `updraftctl version`, too.
- Windows: at the bottom of the sidebar in the agent, the console, the IDE and the help, in the title of the packager, in a corner of setup. The agent has it at **This computer**, too.
- The systems: a Mac's **Get Info**, the **Details** of a program on Windows, the package's own version on Linux.
- Old systems: the title of the window, **About Updraft**, and `status`.
- In the fleet: the agent's reports, the server's metrics.

Setup shows Updraft's version, not the version of what it installs.

## How 0.27.0 came about

Until 2026-12-26 everything said 0.1.0. The number was then worked out from the commit history: 0.1.0 is the first commit, and each line of
features since then counts as one minor version. Bringing the code from Qt to standard C++, and fixes, don't count.

| | On `main` | | On `main` |
|---|---|---|---|
| 0.2 | Terminals and the live channel | 0.15 | Messages, scheduled scripts, self-update |
| 0.3 | Encrypted scripts | 0.16 | Screens nobody sits at, founding a fleet in the console |
| 0.4 | VM hosts, policies that end | 0.17 | Console for 1,000 machines |
| 0.5 | Updates pushed and held, VM pictures | 0.18 | Disks, alerts, accounts, services, logs |
| 0.6 | Looking after a fleet | 0.19 | VMs from copies and images |
| 0.7 | Clients for old systems, the packager | 0.20 | Self-service, administrator for a time |
| 0.8 | Old clients fetch over HTTP and gopher | 0.21 | MCP and sign-in for AI clients |
| 0.9 | Tart and VirtualBox | 0.22 | A stricter trust model |
| 0.10 | Saved keys, new keys for old ones | 0.23 | Schedules in words |
| 0.11 | Script IDE | 0.24 | Boot helper |
| 0.12 | Proxmox VE | 0.25 | Settings in every agent's window |
| 0.13 | Certificates and the software portal | 0.26 | Settings of the operating system |
| 0.14 | All windows in Qt Quick | 0.27 | Updates for every part of Updraft |
