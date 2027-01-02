# How Updraft is put together

For whoever works on it. [CLAUDE.md](../CLAUDE.md) has the rules for each part, [conventions.md](conventions.md) how code is written, [building.md](building.md) how it is built.

## The programs

| Program | |
|---|---|
| `updraftd` | the agent: looks for updates, installs, takes commands. `install-service` makes it a service |
| `updraft` | its window and tray icon |
| `updraft-swap` | replaces the agent while it isn't running, and puts the old one back if the new one doesn't start |
| `updraft-desk` | the agent's helper for a [screen nobody sits at](desktop.md#screens-nobody-sits-at) |
| `updraft-boot-helper` | root's part of a [boot server](netboot.md#an-agent-that-is-not-root-the-boot-helper) whose agent runs as a user |
| `updraftfleetd` (`apps/updraft-fleet-server`) | the [fleet server](fleet-server.md) |
| `updraft-fleet` | the [console](fleet-console.md) |
| `updraftctl` | the [command line](updraftctl.md) |
| `updraft-packager`, `updraft-ide` | the [packager](packager.md) and the [script IDE](ide.md), also parts of the console |
| `updraft-setup`, `updraft-setup-static` | the setup wizard, and the small silent one for single-file installers |
| `updraft-activation-server` | checks licences for installers that [ask for one](uds-grammar.md#license-activation) |
| `updraft9x`, `updraft-macos9`, `updraft-macosx`, `updraft-riscos` | the clients for [old systems](old-systems.md) |
| `updraft-icongen`, `updraft-helpbook` | used while building: icons, and the help for each system's viewer |

## Layers

```
base                                        text, versions, JSON, files, processes, threads
  model, state, io, db, package             formats and checks · the agent's database · network · packages
    uds_lang ← uds_runtime ← setup          installer scripts: language, running them, a whole installation
    fleet, certs, settings                  commands and rights · certificates · settings of a machine
      agent (eight libraries)               the agent
      server_stores ← fleet_server          the server
      publish, ctl                          publishing · updraftctl
        quick_style, ui_style               the look (from here on Qt)
          ui, console (six libraries), setup_ui, packager_ui, ide_ui, help_ui
```

- **Everything below the windows is standard C++20 without Qt.** Tests check that, and that no library links one it shouldn't.
- Each library is made by `updraft_add_library()` in `cmake/UpdraftLibrary.cmake`. What others may use is in `include/` and marked `UPDRAFT_<NAME>_EXPORT`; the rest is in `src/`.
- What systems do differently is an interface with a class for each system, never an `#if` in the code that uses it.

## Libraries

**Base**

| | |
|---|---|
| `base` | text, versions, JSON, paths, files, processes, threads |
| `io`, `io_curl`, `io_qt` | HTTP, event loop, proxy and metered lines; on libcurl, and on Qt for the windows |
| `discover`, `discover_net`, `fleet_find` | [finding the fleet server](finding-servers.md): question, answer and proof; UDP; for the console and `updraftctl` |
| `tls_openssl`, `ws_client` | TLS for servers; a WebSocket client |
| `httpserver`, `httpserver_qt`, `gopher_server` | the HTTP server (Boost.Beast), the same on Qt, and gopher for old systems |
| `db`, `db_postgres` | one interface for SQLite and PostgreSQL |
| `ipc` | how the agent and its window talk |
| `mail`, `pictures` | mail for alerts; PNG and icons |
| `live`, `live_server` | the [live channel](live.md) |

**Updates and installers**

| | |
|---|---|
| `model` | manifest, policy, catalogue, trust file, settings: reading them, checking them, deciding |
| `state` | the agent's database |
| `github`, `transfer`, `publish` | releases from GitHub; downloads that go on where they stopped; publishing |
| `package` | `.upkg` and deltas |
| `uds_lang`, `uds_runtime`, `uds_persist` | installer scripts: compiler; running and undoing; keeping the journal in the agent's database |
| `setup`, `swap` | one whole installation; Updraft's own update |
| `packager`, `installers`, `plain_setup`, `mac_apps`, `stuffit` | what a file is and a package from it; installers that need no Updraft; Mac apps and disk images; StuffIt |

**Fleet**

| | |
|---|---|
| `fleet` | commands, rights, presence |
| `certs`, `keys`, `secret_store` | certificates; the approval key on a person's computer; the systems' secret stores |
| `sealed`, `sealed_script`, `bundle` | encryption from end to end; for [scripts](encrypted-scripts.md); for [collected files](collect.md) |
| `rule_lang`, `day_rules`, `script_text`, `osv` | [compliance rules](rule-language.md); [schedules in words](schedule-rules.md); the text of scripts; [known vulnerabilities](vulnerabilities.md) |
| `rollout`, `results` | staged rollouts; what a command came to on all machines |
| `settings` | a machine's settings as people see and change them |
| `accounts`, `mcp` | who may use the server; [AI clients](mcp.md) |
| `server_stores`, `fleet_server`, `desk_relay` | the server's tables; the server; its relay for screens and terminals |
| `fleet_client`, `fleet_setup` | the server's client; founding a fleet |
| `ctl` | `updraftctl` |

**The agent**

| | |
|---|---|
| `agent_config`, `machine_facts`, `machine_care` | its settings; what a machine reports; what the agent changes and puts back |
| `agent_run`, `agent_install`, `agent_work`, `agent_sessions` | scripts and vendors' installers; installing; network boot, VMs and system packages; screens, terminals, services |
| `agent` | puts them together, and answers windows and the server |
| `os_packages`, `vm_hosts` | package managers and hypervisors, a class for each |
| `build_pool` | VMs that exist for one build: what is to be done next with each, their record, GitHub's runners. `agent_work`'s `PoolKeeper` carries it out |
| `boot_net`, `boot_helper` | the boot server's network, and root's part of it |
| `files`, `file_session`, `file_post` | operations with files and what may be touched; the live session; encrypted files by way of the server |
| `session`, `terminal`, `manage`, `desk`, `desk_net`, `desk_helper` | live sessions: what they share, and one library for each kind |
| `sound` | devices, packing and echo, for the [sound of a screen session](desktop.md#sound) |
| `client` | what the agent's window knows of it |
| `legacy` | the clients for old systems |

**Windows** (Qt Quick)

| | |
|---|---|
| `quick_style`, `ui_style`, `qt_convert` | controls; icons, colours, tray, notices; between Qt's types and ours |
| `notify` | which notices may speak, and how often |
| `ui`, `settings_ui`, `software_ui` | the agent's window; a machine's settings and software, shared with the console |
| `fleet_forms`, `console_core`, `session_ui`, `catalog_ui`, `people_ui`, `fleet_ui` | the console, from its forms up to its windows |
| `setup_ui`, `packager_ui`, `ide_ui`, `code_edit`, `terminal_screen` | the wizard, the packager, the IDE, the editor, a terminal's screen |
| `help`, `help_ui`, `help_book` | the articles in [help](../help), our own help window, and the help for the systems' viewers |

## Rules of the update formats

- Signatures are Ed25519 over the raw bytes of a file, beside it as `.sig`. They are checked before the file is read.
- A policy's `serial` only grows.
- Who is in a staged rollout: the first four bytes of SHA-256(`machine:product:version`), modulo 100. The same on every run and every system.
- Which version a machine gets: its own pin, then its group's, then what the policy says for its platform, then the channel with its rollout. Never a recalled one.
- Installer scripts that need something new say a higher format, and an older setup refuses them: 2 for `Requires` and `Activation`, 4 for `Requires memory`.
  Languages, custom pages and the wizard's look don't raise it: an older setup shows the script without them.

## Elsewhere

| | |
|---|---|
| `tests/` | one suite for each area, `gui` with Qt, `fuzz` for every parser, `native` against the real system: [tests/README.md](../tests/README.md) |
| `examples/` | installer scripts, a policy, compliance rules, Prometheus |
| `installer/` | Updraft's own installers |
| `tools/` | releases, the Windows VM, toolchains for old systems, the VS Code extension |
