# Updraft

Cross-platform (Windows / macOS / Linux, and the agent on [Haiku](docs/haiku.md)) software updater built on Qt 6 / C++20.
GitHub Releases, or any static HTTPS host or folder, is the distribution source; an approved `channels.json`
is the control plane for pushing, staging and recalling versions.

## Apps

| App | What it is |
|---|---|
| `updraftd` / `updraft` | the update agent (daemon) and its tray / menu-bar app |
| `updraft-fleet` | the fleet console: machines, telemetry, compliance, and approved software pushes ([docs/fleet-console.md](docs/fleet-console.md)) |
| `updraft-packager` | makes packages and approved releases out of any file: installer, `.dmg`, app, archive, script or folder ([docs/packager.md](docs/packager.md)); also a part of the fleet console |
| `updraft-ide` | writes installer scripts and designs their pages, with a preview and a build ([docs/ide.md](docs/ide.md)); also a window of the fleet console |
| `updraftfleetd` | collects agent reports, relays commands that people approve (it cannot forge one) and, with an account of its own, approves versions and rollouts for signed-in admins |
| `updraftctl` | the publisher's CLI: build packages, approve and edit policy, `fleet machines|compliance|push` |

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

## Build and test

Qt 6.8+ and CMake with Ninja; presets live in `CMakePresets.json` (`mac-debug` expects Qt under `~/Qt/6.11.0/macos`).

```
cmake --preset mac-debug
cmake --build --preset mac-debug
ctest --preset mac-debug -E native
```

GUI tests run offscreen; `UPDRAFT_SCREENSHOTS=<dir>` saves the windows they drive as PNGs.

Releases for every platform: `tools/release/release.sh` ([docs/releases.md](docs/releases.md)).

## Status

M0–M7 plus agent self-update, custom wizard pages, locked-file handling, delta updates, firewall/scheduled-task ops, wizard languages, a static CLI installer stub, code-signing hooks, license activation, prerequisites, Change/Repair, macOS `.app`/`.dmg`/`.pkg`, ask-before-install, static-host update sources and fleet reports are implemented, and all 31 automatic test suites pass **on macOS only** (`ctest -E native`; the 32nd, `tst_native_mac`, is opt-in, see below). The CI workflow (Windows/Linux/macOS) is written but had
never run before the repository was pushed, so cross-OS exit criteria are open. Everything that needs a real Windows machine is behind
`-DUPDRAFT_WINDOWS_SUPPORT=ON`. The agent, `updraftctl` and the tray app now build and run on Windows 11 arm64 (MSVC,
in a VM Updraft provisions: see [docs/windows.md](docs/windows.md)); the installer and the other Windows backends are
still untested (see "Not verified" below).

| | |
|---|---|
| M0 foundation | semver, platform ids, paths, crypto, SQLite state, manifest/policy models |
| M1 GitHub + downloads | REST client (ETag, rate limits, redirects without leaking the token), resumable verifying downloader |
| M2 UDS core | language, compiler, interpreter, journal + undo, `.upkg`, `updraftctl compile/lint/package/run` |
| M3 platform ops + wizard | registry, shortcuts, services, file associations, Add/Remove Programs, Windows env via the registry; `updraft-setup` (wizard, `/S` silent mode, SFX, uninstaller, elevation) |
| M4 agent | `updraftd` (poll, verify, resolve, download, install, health check + auto-rollback, crash recovery, package cache), JSON-lines IPC, launchd/systemd unit generation, `--daemonize` |
| M5 GUI | `updraft` tray/menu-bar app (`QSystemTrayIcon`, window fallback when there is no tray), products / live progress / history, embedded-agent mode |
| M6 publisher | `updraftctl cert`, `release create`, `policy promote/rollout/recall/pin/override`, `verify` (policy edits are approved and can be pushed through the contents API) |
| M7 hardening | maintenance windows, metered-network deferral, bandwidth cap, proxy, durable (fsync) journal backups, mutation-fuzz tests for every parser |
| Windows installers | one `.msi` for the agent with its window and, if ticked, the fleet console, one for the fleet server, behind `-DUPDRAFT_WINDOWS_INSTALLER=ON` (see below) |

## Layout
| Path | What |
|---|---|
| `libs/qt_convert` | the GUI's Qt adapters: `QtJson`, `QtText`, `QtTime` (std ↔ QJson / QString / QDateTime) and `QtVersion` |
| `libs/model` | `manifest.json` and `channels.json` parsing/validation, policy resolution, detached signatures |
| `libs/base` | std-only foundation shared by every layer: text helpers, semver `Version`, a strict `Json` value/parser |
| `libs/db` | std-only database layer: one `Database` interface, SQLite and PostgreSQL (libpq, optional) drivers, `Migrator`, `Transaction` |
| `libs/state` | state DB on `libs/db` with transactional migrations, WAL; download resume records |
| `libs/github` | async GitHub REST client: releases (paginated, ETag-cached), small assets, repo files, rate limits |
| `libs/transfer` | `DownloadManager`: resumable (Range), retrying, SHA-256-verifying, throttled, persisted downloads |
| `libs/uds_lang` | UDS front-end: lexer, preprocessor, compiler, IR, op metadata (needs only `base`) |
| `libs/uds_runtime` | UDS back-end: interpreter, journal + undo, op registry, env backends, `SystemContext` sandbox (no database dependency) |
| `libs/uds_persist` | adapter that stores the journal in `StateDb` and recovers crashed jobs (`runtime` + `state`) |
| `libs/package` | `.upkg` = zstd-compressed ustar; deterministic writer, hardened streaming reader |
| `libs/setup` / `libs/setup_ui` | install/uninstall session (std C++) / the setup wizard in Qt Quick (QML module `Updraft.Setup`, on the controls of `libs/quick_style`): its pages, checks and texts are C++ models |
| `libs/ipc` | the JSON-lines RPC protocol (1 MiB line cap), the server the agent runs on `io::Reactor` (broadcast events, peer credentials) the blocking client `updraftctl agent` uses and `AsyncClient`, the non-blocking client the agent window uses (std C++) |
| `libs/agent` | agent engine (policy poll → resolve → install, commands, reports), `AgentService` (engine + IPC) and its endpoints |
| `libs/agent_config`, `libs/machine_facts`, `libs/machine_care` | the agent's config and the machine's identity / what a machine reports: protection, disks, telemetry, waiting updates / what the agent changes and puts back: accounts, services, firewall, system settings |
| `libs/agent_run`, `libs/agent_install`, `libs/agent_work`, `libs/agent_sessions` | running scripts and vendors' installers / `InstallDesk` and its parts, the agent's own updates / network boot, VMs and system packages / desktop, terminal, and services and logs |
| `libs/settings`, `libs/settings_ui` | the settings of a machine as people see them (names, forms, checks, where a value comes from) and the one writer of its own file (std C++; agent and old clients share it) / the form for them in Qt Quick (QML module `Updraft.Settings`), shared by the agent's window and the console |
| `libs/client` / `libs/ui` | the reconnecting agent client and the tray's texts (std C++, on `io::Reactor`) / the Qt Quick window (QML module `Updraft.Agent`, on the controls of `libs/quick_style`), tray controller and `QtAgentClient`, the client's signals and QJson for them |
| `libs/software_ui` | software to browse, as icons or as a list, with search and filters (QML module `Updraft.Software`): the agent's "Get software", and the console's catalogue |
| `libs/ui_style` | shared GUI look: line icons and brand mark drawn with QPainter (no Qt Svg), tone colours, notifications and the tray |
| `libs/httpserver` | small HTTP/1.1 server in std C++ on Boost.Asio and Beast: requests (size limits, stricter rules on top of Beast's parser, constant-time bearer check), event streams and WebSockets on one port. One thread serves the connections, another runs the handlers; shared by the activation and fleet servers; `libs/httpserver_qt` adapts Qt's `QTcpServer`/`QSslServer` as an alternative transport |
| `libs/gopher_server` | hands out files over gopher for computers too old for HTTPS, on Boost.Asio; `updraftfleetd` serves the update folder with it |
| `libs/mail` | mail over SMTP on libcurl, for the fleet server's alerts |
| `libs/io_curl` | the `io::HttpClient` backend on libcurl, driven by `io::EventLoop`, for the Qt-free executables (`libs/io_qt` is the Qt one) |
| `libs/tls_openssl` | the server's TLS context on OpenSSL 3 (certificate and key files, their checks) |
| `libs/mcp` | the Model Context Protocol for the fleet server: messages, versions and argument checks; it knows nothing of fleets (std C++; [docs/mcp.md](docs/mcp.md)) |
| `libs/live`, `libs/live_server` | the [live channel](docs/live.md): the client's line to the server and the server's hub, over a WebSocket, server-sent events or long polling. The agent and the console use the same one |
| `libs/ws_client` | a WebSocket client on Boost.Beast (TLS against the system's trusted certificates), used by `libs/live` and `libs/desk_net` |
| `libs/sealed` | the end-to-end encrypted channel between a console and a machine, shared by screen sharing and terminals |
| `libs/session`, `libs/manage` | what live sessions share (handshake, time limits), and the one for services, processes and the log ([docs/manage.md](docs/manage.md)) |
| `libs/terminal`, `libs/terminal_screen` | a shell on a machine (std C++; [docs/terminal.md](docs/terminal.md)): pseudo-terminals on POSIX and Windows (ConPTY) and the two ends of a session, linked by the agent / what the console makes of its output, on libvterm behind a strict filter |
| `apps/updraft-desk`, `libs/desk_helper` | the agent's helper for a screen nobody sits at (`desktop.unattended`): one session, then it ends (std C++; on a Mac the app `updraft` does it) |
| `libs/desk`, `libs/desk_net`, `libs/desk_relay` | screen sharing, control and macros (std C++; [docs/desktop.md](docs/desktop.md)): the `Desktop` interface with its macOS, Windows, X11 and Wayland backends, codecs, sessions and macro player / both ends' connection to the relay (WebSocket, server-sent events or long polling) / the fleet server's relay |
| `libs/publish` | manifest builder, policy editor (promote / rollout / recall / pin), GitHub write client, uploads to a fleet server |
| `libs/pictures` | pictures without Qt (libpng): reads PNG, `.icns` and `.ico`, makes the two files of a catalogue icon |
| `libs/installers` | installers of the systems' own kinds that need no agent and no `.upkg`: `.exe`, `.msi`, `.deb`, `.rpm`, `.pkg`, `.dmg` with files (std C++). `libs/plain_setup` is the core of the setup program in an `.exe`, `apps/updraft9x/plain` its Windows side; the writer for `.sit` is in `libs/legacy` |
| `libs/packager` | what a file of any kind is, and the package made of it (std C++): recogniser, recipe, `.upkg` / `.dmg` / approved release |
| `libs/packager_ui`, `apps/updraft-packager` | the packager: its Qt Quick window, also a pane of the fleet console, and the app around it |
| `libs/ide_ui`, `apps/updraft-ide` | the script IDE (its Qt Quick window, also opened by the fleet console) and the app around it |
| `libs/code_edit` | the text editor for scripts (QML module `Updraft.Code`): highlighting, completion, problems, find and replace; the script editor, the rules and the IDE share it |
| `help`, `libs/help`, `libs/help_ui` | the help: articles in Markdown with their contents (`help/old`: shorter ones for old systems) / reading, checking and searching them, and which page has which article (std C++) / Updraft's own help window (QML module `Updraft.Help`) and what opens the system's viewer instead |
| `libs/help_book`, `apps/updraft-helpbook` | build tool: makes the articles into a Help Book for macOS, a `.chm` and a `.hlp` for Windows (`cmake/UpdraftHelpBook.cmake`, `tools/oldsystems/make-help.sh`) |
| `libs/mac_apps` | Mac applications, disk images and code signatures, through the system's own tools (std C++; agent and packager share it) |
| `apps/updraftctl`, `libs/ctl` | CLI: `compile`, `lint`, `package`, `inspect`, `run`, `uninstall`, `sfx`, `cert …`, `release create`, `policy …`, `verify`, `agent …` |
| `apps/updraftd` | the daemon, on `io::EventLoop` and libcurl (links no Qt); `install-service` / `uninstall-service` write a launchd plist, a systemd unit or a `launch_daemon` job (Haiku), or on Windows register the `UpdraftAgent` service (and the tray app, when it sits beside the agent) |
| `apps/updraft-boot-helper`, `libs/boot_helper` | root's part of a [boot server](docs/netboot.md) whose agent runs as a user: dnsmasq on one network, and its setup (std C++, macOS and Linux) |
| `libs/boot_net` | what agent and boot helper share: the network, dnsmasq's config, dnsmasq itself and which one root may run |
| `libs/os_packages` | the package managers behind one interface (`PackageManager`): apt, dnf, yum, zypper, brew, winget and pkgman, a class each |
| `libs/vm_hosts` | what runs virtual machines behind one interface (`VmHost`): Fusion, UTM, libvirt, Hyper-V, Tart, VirtualBox, Proxmox and QEMU, a class each |
| `apps/updraft-swap`, `libs/swap` | self-update helper: installs the agent's own package after it exits, confirms or rolls back, resumable |
| `apps/updraft` | tray / menu-bar app + main window |
| `libs/rule_lang` | compliance rules as JSON or as the typed [rule language](docs/rule-language.md): schema, strict parser, completion |
| `libs/script_text`, `libs/day_rules` | the text of scripts (languages, colours, templates, lint); [schedules in words](docs/schedule-rules.md) |
| `libs/stuffit` | StuffIt archives of old Macs |
| `libs/notify` | desktop notifications decided in one place (`notify::Gate`, standard C++): categories, mute, de-duplication, a rate cap, grouping; the Qt `Notifier` (in `ui_style`) wraps it; delivered by `ui_style::TraySink` (system tray: native on macOS and Windows, D-Bus on Linux) |
| `libs/legacy`, `apps/updraft9x`, `apps/updraft-macos9`, `apps/updraft-macosx`, `apps/updraft-riscos` | small clients for [old systems](docs/old-systems.md): Windows 3.1 to Me, NT 3.1 to 8.1, System 6 to Mac OS 9 (68K and PowerPC), Mac OS X on PowerPC and Intel, RISC OS 5. They read an approved update folder (also over HTTPS, HTTP and gopher), install Updraft packages and run installers and scripts, on Macs also install applications from `.sit` and `.dmg`, each with a window of its system's own controls; no Qt |
| `apps/updraft-icongen` | build-time helper: renders the brand mark into `Updraft.icns` (macOS bundle icon); `--preview <png>` draws every glyph |
| `apps/updraft-setup` | installer runtime (wizard or `/S` silent), also the SFX stub and the uninstaller |
| `apps/updraft-activation-server` | license activation server for installers that use `Activation` (approved answers, seats, expiry, revocation; admin and fault-injection API for tests; links no Qt) |
| `libs/fleet` | fleet model: presence (online/stale/offline), approved agent commands (Ed25519), who may approve them, second approvals and their review |
| `libs/rollout` | staged rollouts: the plan file, who is in each ring, and the state machine that says whether the next ring may be approved (std C++, no I/O); `libs/publish` approves a ring and stores the plans |
| `libs/results` | what a push came to on every machine together: outcomes, groups of equal output, a table of values, text/CSV/JSON (std C++; the console and `updraftctl` share it) |
| `apps/updraft-fleet-server`, `libs/fleet_server` | collects agents' job reports, snapshots and telemetry (SQLite); answers `updraftctl fleet status` and the fleet console API |
| `libs/server_stores` | the fleet server's tables and what reads them; answers nobody itself |
| `libs/fleet_client` | async client for the fleet server's admin API on `io::HttpClient` (https, or http on localhost only; polls, caches, reports connection problems; std C++) |
| `libs/accounts` | who may use the fleet server's admin API: accounts, roles and the endpoint table, sessions, limits, sign-in by password (Argon2id, TOTP) or through an OpenID Connect provider (std C++). See [docs/accounts.md](docs/accounts.md) |
| `libs/certs` | X.509 certificates with Ed25519 keys: makes the root, issues and checks the others, edits the trust file (std C++, OpenSSL) |
| `libs/fleet_setup` | a new fleet on this computer: its keys, trust file, first admin and server, started as a service (std C++) |
| `libs/keys` | the approval key saved on a person's computer and the fleet it works for (root certificate, trust file); the one place that finds a key: a file, `UPDRAFT_APPROVAL_KEY` or the saved one (std C++) |
| `libs/secret_store` | keeps the console's and `updraftctl`'s session and approval keys in the macOS Keychain (one entry that opens encrypted files), the Windows Credential Manager or the Linux Secret Service (std C++; only macOS has been compiled) |
| `libs/fleet_forms`, `libs/console_core`, `libs/session_ui`, `libs/catalog_ui`, `libs/people_ui` | what the console is made of, without its windows: forms, lists and results; who is signed in, approving and sending; sessions with a machine; the software catalogue; accounts, keys and joining |
| `libs/fleet_ui` | the fleet console's Qt Quick windows (QML module `Updraft.Fleet`): what they show and allow are C++ models; `QtFleetClient` gives them the client's signals and QJson |
| `apps/updraft-fleet` | the fleet console (`--server URL`, then sign in): machines, software, rollouts, scripts, compliance; commands are approved locally with that person's key |
| `tools/vscode-uds` | VS Code extension for `.uds`: generated highlighting, `lint --json` diagnostics |
| `installer/` | the installers: `<product>.uds.in` scripts for the packages (`.upkg`) and `<product>.wxs` WiX sources for the `.msi` files |
| `docs/uds-grammar.md` | language reference and runtime semantics |
| `examples/hello-app` | sample app + `hello.uds`; exercised end to end by the `smoke_updraftctl` test |
| `examples/integrated-app` | a "Desktop integration" page (menu entry, desktop shortcut, default app, settings) whose answers drive the install on all three OSes |
| `tests/native` | opt-in tests against the real OS: shortcuts and associations on Windows, `xdg-mime` on Linux, LaunchServices on macOS (`UPDRAFT_NATIVE_TESTS=1`) |
| `tests/support` | std helpers: `FakeGitHub`, a plain-HTTP server on `TestHttpServer` (`io::EventLoop`) with fault injection (5xx, dropped/stalled bodies, throttling, rate limit); `StaticHost`: a folder served like a CDN (ETag/304, Range, 503, redirects) |
| `tests/` | doctest suites, one per area (`ctest`), linking no Qt; `tests/gui` (windows, Qt adapters; `updraft_add_qt_test`) runs under a Qt application; long tables of answers are text files beside their suite (`UPDRAFT_ANSWERS_PACK=1` writes them anew after a change on purpose) |
| `examples/policy` | sample `channels.json` |

## Architecture rules

Every component is a **shared library** (`updraft_<name>`, alias `Updraft::<name>`) created by `updraft_add_library()` in
`cmake/UpdraftLibrary.cmake`: hidden symbol visibility, a generated `updraft/<name>/Export.h`, versioned SONAME, install rules.
Public API is marked `UPDRAFT_<NAME>_EXPORT`; internal headers live in `src/`.

```
core ← model, state, github, transfer, package, uds_lang
uds_lang ← uds_runtime          (runtime never links state)
uds_runtime + state ← uds_persist
setup ← runtime/lang/package/core;  setup_ui ← setup + quick_style;  ipc ← Network
agent ← github, transfer, model, state, setup, uds_persist, ipc;  client ← ipc;  ui ← client + quick_style (Qt Quick) + Widgets (the tray)
publish ← model, package, github
```

| Principle | Where |
|---|---|
| **S**ingle responsibility | lexer / preprocessor / compiler / `Machine` (executes) / `Session` (shared setup + wrap-up) / `Uninstall` are separate units |
| **O**pen/closed | `OpRegistry` (inject via `RunOptions::ops`), `undo::registerKind`, `registerEnvBackend`, `registerLogReplayer`: M3 adds ops by registering a module plus an `OpSpec` row in `uds_lang`'s op table (the compiler needs the metadata); the engine loop is untouched. Global registries (undo kinds, env backends, log replayers) must be populated at startup, before runs begin: they are not locked. |
| **L**iskov | every `JournalSink` honours the same contract (`MemoryJournalSink`, `StateJournalSink`), checked by the same crash-sweep tests |
| **I**nterface segregation | `Host` (UI callbacks), `JournalSink` (storage), `EnvBackend` (OS env) are small and independent |
| **D**ependency inversion | runtime depends on `JournalSink` and on its own record types (`uds/InstallLog.h`, `uds/Journal.h`), not on SQLite; `uds_persist` is the adapter |
| GoF | Registry/Strategy (ops, env backends, log replayers), Command + Memento (undo actions, backups), Template Method (`runSession`), Observer (`Host`), Facade (`Interpreter`), Factory (`SystemContext::host/sandbox`, `makeEnvBackend`), Adapter (`StateJournalSink`) |
| DRY | one run skeleton for install/uninstall, shared record types (`uds/InstallLog.h`, `uds/Journal.h`), shared test helpers (`tests/support/TestUtil.h`) |

## Build (macOS, local)
Requires Qt 6.8+ (with Qt Quick) for the desktop apps (preset expects `~/Qt/6.11.0/macos`), CMake ≥ 3.21, Ninja, and `brew install libsodium zstd openssl@3 pugixml utf8proc pcre2 libidn2 libpng boost doctest libvterm` (libvterm only for the fleet console; `libvterm-dev` on Debian) (libcurl comes with the macOS SDK). `brew install md4c fpc` as well for the help in the systems' own viewers (`cmake/UpdraftHelpBook.cmake`); without them the programs show it in a window of their own.
```bash
cmake --preset mac-debug && cmake --build --preset mac-debug && ctest --preset mac-debug
```

With [ccache](https://ccache.dev) installed, the build uses it, and a new worktree takes what another one compiled. `-DUPDRAFT_COMPILER_CACHE=OFF` does without.
Without Qt (or with `-DCMAKE_DISABLE_FIND_PACKAGE_Qt6=ON`) the configure builds the backend only: the daemon, `updraftctl`,
the servers, the swap helper, the static setup stub and the std test suites. The GUI, the Qt adapters (`io_qt`,
`qt_convert`, `httpserver_qt`) and the suites in `tests/gui` are left out.
CI (`.github/workflows/ci.yml`) uses `install-qt-action` for Qt and vcpkg for libsodium, zstd, sqlite3, OpenSSL 3, curl, pugixml (XML and property lists, linked statically), utf8proc (Unicode case mapping), PCRE2 (script field patterns), libidn2 (international host names; not on Windows, which does that itself), libpng (icons of the software catalogue), libvterm (the console's terminal, from the overlay port in `cmake/ports`) and Boost.Beast (HTTP request parsing, header-only) (`ci` preset).

## Key rules
- Signatures are detached Ed25519 over the **raw bytes** of `manifest.json` / `channels.json`; verify before parsing.
- A machine is set up with the fleet's root certificate only. `trust.json`, approved by the root, says whose key may approve what: [docs/central-control.md](docs/central-control.md).
- Policy `serial` is monotonic; the state DB refuses older serials and same-serial content changes.
- Rollout bucket = first 4 bytes of SHA-256(`machine:product:version`) mod 100 — stable across runs and OSes.
- Redirects are followed manually; the `Authorization` header never leaves the API origin (GitHub asset downloads redirect to object storage).
- Downloads land in `<dest>.part` and are renamed only after size and SHA-256 match. Auth headers are never persisted; on resume a request factory re-adds them.
- Resolution precedence: machine pin > host-group pin > platform override > channel (+ staged rollout); recalled versions are never targeted.
- An older version than the machine has needs a person's approval: on the policy, or on a [step-back](docs/central-control.md#going-back-to-an-older-version) inside it when the fleet server approves.

## UDS in 30 seconds
```bash
updraftctl lint    examples/hello-app/hello.uds
updraftctl package examples/hello-app/hello.uds --payload examples/hello-app/payload -o /tmp/hello.upkg
updraftctl run     /tmp/hello.upkg --sandbox /tmp/sb --instdir /tmp/sb/inst --save-log /tmp/hello.log
updraftctl uninstall /tmp/hello.upkg --log /tmp/hello.log --sandbox /tmp/sb
```
Scripts compile per target platform; every op is journaled before it runs, so a failure at *any* op restores the
sandbox exactly (the test suite fails each op in turn and compares full directory snapshots).

## Running it
```bash
# once: the fleet's root (its key belongs offline), and a certificate for each person who approves (docs/approval-keys.md)
updraftctl cert root "Acme"
updraftctl cert request alex            # on Alex's computer; the key goes into its key store, so every --key below can be left out
updraftctl cert issue alex.csr --fingerprint 1a2b3c4d --may policy,release,commands --label "Alex" --root root.pem --root-key root.key --trust trust.json
# publish trust.json and trust.json.sig beside channels.json; then say which fleet this computer works for
updraftctl fleet trust root.pem
# per release: approve a manifest and upload packages (+ manifest + .sig) to GitHub (token from $GITHUB_TOKEN, or saved once: updraftctl key github)
updraftctl release create --repo acme/app dist/app-1.4.2-*.upkg
# control plane: staged rollout, then recall (edits channels.json, bumps the serial, approves, pushes)
updraftctl policy promote acme-app 1.4.2 --rollout 10 --repo acme/policy --push
updraftctl policy rollout acme-app 100       --repo acme/policy --push
updraftctl policy recall  acme-app 1.4.2     --repo acme/policy --push
updraftctl policy expire  30                 --repo acme/policy --push   # days (a new policy: 90), or never; each approving renews it
# scheduling and pre-download (policy format 2): download now, install at a time, announce the next version, rings by host group
updraftctl policy promote acme-app 2.0.0 --rollout 10 --install-at 2026-12-20T02:00 --predownload on … 
updraftctl policy next acme-app 2.1.0 …          # fetched and held everywhere, not yet anyone's target ("-" removes it)
updraftctl policy schedule acme-app --group lab --days sat --at 03:00 --duration 90 …   # clear-schedule removes it

# client: agent + tray
updraftd install-service --config /etc/updraft/agent.json --system   # writes the launchd/systemd unit; prints how to enable it
updraft                                                                # tray app; or `updraft --embedded-agent --config agent.json`
updraftctl agent status | products | check | history | jobs | install P V [--wait] | rollback P [V] [--wait]
updraftctl agent approve P [V] [--tonight | --at "2026-12-20 02:00"] | skip P [V]   # releases held by install_mode "ask"
updraftctl agent work | stop | pause-work | resume-work JOB-OR-COMMAND-ID   # what is under way, and stopping or pausing it

# without GitHub: publish into a folder, copy it to any static host (or use it as a file:// mirror)
updraftctl release create --to dir:/srv/updates dist/app-1.4.2-*.upkg      # or --to server:https://fleet.example.com
updraftctl policy promote acme-app 1.4.2 --file /srv/updates/channels.json

# a new machine's config, with everything optional off; its owner turns on what they want. Never written over one that is there
updraftctl fleet init --policy-repo acme/policy --root root.pem --product acme-app=acme/acme-app --server https://fleet.example.com -o agent.json

# fleet: what the agents report, and a warning before widening a rollout that is failing
updraftfleetd --port 8444 --data fleet.sqlite [--tls cert.pem --tls-key key.pem]
updraftfleetd user add alice --role admin --data fleet.sqlite     # the first person who can sign in (docs/accounts.md)
# --tls: a PEM certificate chain and a PEM key (RSA or EC), served with OpenSSL 3 (TLS 1.2 and 1.3)
# the fleet server links no Qt; SIGINT / SIGTERM stop it cleanly
# hand out an approved update folder to agents at /updates/, for old systems also over plain HTTP and gopher (docs/old-systems.md):
#   --updates /srv/updates [--updates-port 8080 --gopher-port 70 --updates-bind 192.0.2.10]
# take approved releases and pictures for that folder over the network (docs/software-portal.md#sending-releases-to-the-fleet-server):
#   --updates /srv/updates --root root.pem --updates-upload [--updates-limit 100]
#   (packages from GitHub releases are fetched into it: docs/software-portal.md#releases-from-github; [--github-api URL], or "github_api" in its file)
# let it approve versions and rollouts for signed-in admins (docs/central-control.md): it makes its key and asks for a certificate
#   --updates /srv/updates --root root.pem --approve-as server-berlin --approval-keys /var/lib/updraft/approver
# let AI clients with the right access key run commands without a person, on the machines the root names (docs/mcp.md#commands-without-a-person):
#   --mcp --updates /srv/updates --root root.pem --automate-as bot-berlin --automate-keys /var/lib/updraft/automation
# machines join with a code and prove themselves with a key of their own; most settings then come from the console (docs/central-control.md#machines)
updraftctl fleet enroll-code --server https://fleet.example.com --uses 20 --label "Office laptops"   # shown once
updraftd enroll --code CODE [--server URL --root ROOT.pem]          # on the machine
updraftctl fleet enrolled | vouch | vouch ID --name NAME | shut-out ID | join-again ID --server https://fleet.example.com
updraftctl fleet settings set --group kiosks terminal.enabled=false install_mode=auto --server https://fleet.example.com
#   --old-clients-port 8081 on the server lets Windows 3.1 to 8.1, System 6 to Mac OS 9, old Mac OS X and RISC OS join too (docs/old-systems.md)
updraftctl cert status --server https://fleet.example.com                                    # who may approve, until when, what waits
updraftctl cert renew  --server https://fleet.example.com --root root.pem --root-key root.key   # every waiting renewal, about four times a year
# each person signs in with an account of their own (docs/accounts.md); the first one is made on the server's machine:
updraftfleetd user add alice --role admin --data fleet.sqlite
updraftctl fleet login --server https://fleet.example.com --user alice      # the fleet commands use this sign-in; --sso for a company login
# let AI clients use it with access keys that people make (docs/mcp.md): --mcp
#   and let them sign people in on a page of the server instead: --mcp-sign-in https://fleet.example.com
# or a database url instead of --data: --db-url sqlite:///var/lib/updraft/fleet.db | --db-url postgres://user:pw@host/fleet
# ageing data out (off until set; see "What the fleet server keeps") and sending the server's record on
#   --keep-output-days 30 --max-output-mib 2048 --keep-reports-days 180 --keep-commands-days 90 --keep-audit-days 365
#   --webhook https://hooks.example.com/updraft --webhook-secret-file /etc/updraft/webhook.secret --syslog
updraftctl fleet audit --server https://fleet.example.com [--after N] [--limit M] [--json]   # the server's own record
updraftctl fleet status --server https://fleet.example.com [--product P] [--channel C] [--stale-days 7] [--json]
updraftctl policy rollout acme-app 50 … --fleet-server https://fleet.example.com [--max-failure-rate 0.05]

# macOS: a signable setup app, a disk image and an Installer package for MDM (needs -DUPDRAFT_MAC_PACKAGING, on by default on macOS)
updraftctl macapp dist/app.upkg -o Acme.app --sign-cmd "codesign --force --deep --options runtime -s 'Developer ID Application: …' {file}"
updraftctl dmg Acme.app -o Acme.dmg
updraftctl pkg Acme.app -o Acme.pkg --set EDITION=pro --sign "Developer ID Installer: …"
```
Agent config keys: `scope`, `policy_repo` (+`policy_path`, `policy_ref`), `root_certificate` (required), `min_policy_serial` (older policies are refused, also on a fresh machine), `products[]`
(`name`, `repo`, `channel`, `install_dir`, `tag_prefix`, `health_check[]`), `check_interval_minutes`, `keep_packages`, `undo_window_hours`,
`maintenance_window` (`start`, `end`, `days`), `defer_on_metered`, `max_bytes_per_sec`, `proxy`, `github_api`, `github_token`,
`install_mode` (and per product), `install_schedule` (and per product), `source`, `enroll_code`, `locks`, `report` (`url`, `state`, `telemetry`, `posture`, `disks`, `accounts`, `identify`, `details`, `label`, `commands`, `live`, `install_logs`, `wake`, `software`, `requests`), `portal` (`enabled`; see [docs/software-portal.md](docs/software-portal.md)), `external_installers` (`enabled`, `without_grant`), `self_update` (`enabled`; see [docs/self-update.md](docs/self-update.md)), `messages` (`enabled`), `self_service` (`health`, `programs`, `help`, `services`, `admin`; see [docs/self-service.md](docs/self-service.md)), `wake` (`send`; see [docs/wake.md](docs/wake.md)),
`scripts` (`enabled`, `interpreters`, `max_output_kib`), `downloads` (`enabled`, `dir`, `hosts`, `max_gib`), `netboot` (see [docs/netboot.md](docs/netboot.md)), `nearby` (`serve`, `from`; see [docs/nearby.md](docs/nearby.md)),
`os_packages` (`enabled`, `manager`, `remove`, `upgrade`, `timeout_minutes`), `os_updates` (`enabled`, `timeout_minutes`, `hold`, `max_hold_days`) and `guest_tools` (`auto`) (see [docs/packages.md](docs/packages.md)),
`vms` (`enabled`, `hypervisors`, `dir`, `templates`, `networks`, `max_vms`, `max_memory_mib`, `max_disk_gib`, `max_cpus`, `max_snapshots`, `max_snapshot_gib`, `pictures`, `vmcli`, `vmrun`, `virsh`, `qemu_img`, `powershell`, `tart`, `vboxmanage`, `qemu`, `proxmox`; see
[docs/vms.md](docs/vms.md)), `desktop` (`enabled`, `control`, `macros`, `ask`, `hold_input`, `unattended`, `max_minutes`, `max_fps`; see
[docs/desktop.md](docs/desktop.md)), `terminal` (`enabled`, `max_minutes`, `shell`; see [docs/terminal.md](docs/terminal.md)), `manage` (`enabled`, `control`, `max_minutes`: services, processes and the log; see [docs/manage.md](docs/manage.md)), `log` (`level`: `error`, `warning` or `info`; what the agent writes down besides what was done to the machine), `accounts` (`enabled`; see [docs/local-accounts.md](docs/local-accounts.md)). A product with `"package": {"name": "open-vm-tools"}` in place of `repo` is a package product.
All of these can be changed in the agent's window, too: **Settings**, with a control for each and a list of what is [kept from the fleet](docs/central-control.md#at-the-computer).
A machine that has joined a fleet gets most of these from the console. `locks` names those that stay as this file says, singly or by group (`"locks": ["scripts", "terminal.shell"]`, `"*"` for all).
Automatic installs honour the maintenance window / metered / pause state; manual installs and rollbacks never wait.

**Metered connections.** With `defer_on_metered` (default on) automatic downloads and installs wait while the
connection costs per byte, as the operating system reports it (`io::Metered`): on macOS a path Network.framework marks
expensive (cellular, a phone's hotspot) or constrained (Low Data Mode); on Windows (untested) a Fixed or Variable cost
from the Network List Manager; on Linux (untested) NetworkManager's Metered property, read over D-Bus when the build
found libsystemd. When the system cannot tell, the connection counts as not metered.

**Proxy.** `proxy` (`http://[user:password@]host:port` or `socks5://…`) sends every request through that proxy, and
`none` sends them straight there. Without it the agent follows the operating system, asking for each request (`io::SystemProxy`): on macOS the network
preferences (the exceptions list and "Exclude simple hostnames", a PAC script if one is set, else the HTTP / HTTPS /
SOCKS proxies); on Windows (untested) the user's Internet settings, or for a service the machine's WinHTTP default, with
WPAD and PAC; on Linux the `http_proxy`, `https_proxy`, `all_proxy` and `no_proxy` variables. localhost and loopback
addresses never go through a proxy, and a PAC script that cannot be fetched or run within 10 seconds means a direct
connection.

**TLS.** `updraftd` and `updraftctl` make their requests with libcurl. On macOS it uses Secure Transport, so server
certificates are checked against the system trust store, including roots added to the keychain or by MDM, as the Qt
client did; Secure Transport offers TLS 1.2 at most. Elsewhere libcurl's own CA bundle applies.

**Ask before installing.** `"install_mode": "auto" | "ask" | "download-only"` (globally or per product; default `auto`).
With `ask` the agent downloads and verifies a new release, then holds it: the tray shows "Update ready" and the main
window a **What's new** card with the release notes (Markdown; only http/https/mailto links open, images are shown as
their alt text) and **Install now**, **Install tonight** (when there is a maintenance window) and **Skip this version**.
`download-only` holds it the same way without a notification. Outside the maintenance window a new release is still
downloaded and held, so it is ready when someone approves it. A policy can force it: a channel's `force_after_hours`
(0–8760) installs a held release that long after it was first held, approved or not. A skipped version is never
offered again; a newer one is. The IPC methods `approve` and `skip` change what gets installed, so they need the same
rights as `install` (root/Administrators or the agent's user), unlike `status`.

**Pre-download and scheduled installs.** Every release is downloaded and verified as soon as it is offered, whatever the
install mode, and then *held* until it may install. Downloading follows the pause and metered-connection rules and the
bandwidth cap, never the maintenance window. What holds it, and the order the rules apply in:

1. **The publisher's date** (policy): a channel's `"install_at"` and a host group's `"schedules": {"host-group:lab": {...}}`
   are a *floor*. Nothing installs before them, whatever else was chosen. `"install_at": "2026-12-20T02:00:00Z"` is one
   moment everywhere; without an offset (`"2026-12-20T02:00"`) each machine uses its own local time. A schedule is
   `{"install_at": …}` and/or a weekly slot `{"days": ["sat"], "at": "03:00", "duration_minutes": 120}`; with both, both must hold.
2. **Approval**, in `ask`/`download-only` mode, unless the channel's `force_after_hours` has run out. That clock starts when the
   release is this machine's target *and* the publisher's date has passed, so pre-downloading ahead of a rollout cannot
   force an install the moment the rollout widens.
3. **The user's time**: `updraftctl agent approve P --at "2026-12-20 02:00"` or **Install at…** on the What's new card
   (`approve` with an ISO time over IPC). It cannot go earlier than the publisher's date. **Install now** is a manual
   install: it may cross the publisher's date and logs that it did.
4. **The admin's slot**: `"install_schedule": {"days": [...], "at": "03:00", "duration_minutes": 120}` (agent-wide or per
   product) replaces the maintenance window; otherwise the maintenance window, otherwise at once.

A held release shows as **ready** with `reason` (`approval`, `window`, `scheduled`) and `installAt` in `agent products`, as
"Installs Sat 02:00" in the products table and as a tray notice. A single timer wakes the agent at the earliest due time
(it is recomputed from the clock each time, so sleeping and clock changes cannot drift it); a machine that was asleep at the
time installs when it wakes. Before installing, the agent applies the stored policy again: a recall or a new target while
the package waited wins, and the package is verified again as for any install. Pre-download for machines that are not
yet *meant* to install: a channel's `"predownload": true` makes machines outside `rollout_pct` fetch the target and hold it
(it installs the moment the rollout reaches them, with no new download), and `"next": "2.1.0"` fetches a version nobody
targets yet. Neither shows up as an update to the user. Self-updates and rollbacks are never held.
A policy that uses these keys is written with `"format": 2`; an agent that knows only format 1 refuses it ("needs a newer
version of Updraft") instead of ignoring `install_at` and installing at once (agents from before this check cannot do that: see "Not
verified"). The `format` key is only written when a new key is used.

**Other update sources.** `"source": {"kind": "https", "url": "https://cdn.example.com/updates", "authorization": "Bearer …"}`
(default `{"kind": "github"}`, which uses `policy_repo` and each product's `repo`). The URL must be `https`, `http` to
localhost, or `file:` (a mirror folder, for air-gapped machines and tests). Layout:
`<url>/<policy_path>` (+`.sig`), `<url>/releases/<product>/<tag>/index.json`, the release's assets beside it.
`index.json` lists the assets (static hosts cannot list folders); everything that matters is still checked against the
approved manifest, so a tampered `index.json`, package or manifest is refused. Asset names are validated and their URLs
are always built from `url`; `authorization` is sent as the `Authorization` header only to that origin, never to a
redirect elsewhere. Only that one header is supported: no S3 SigV4 or pre-signed URLs per asset (serve a public or
token-gated HTTPS front instead). `updraftctl release create --to dir:PATH` writes the layout (packages and deltas first,
the manifest last) and prints the next steps.

**Fleet reports.** Off by default. With `"report": {"url": "https://fleet.example.com/v1/report"}` and a code (`updraftd enroll`, or `enroll_code` in the config, which is used once) the machine
joins that server: it makes a key of its own, and proves with it who sent each report. At each check it then asks the server whether there is something for it, and says with which settings it runs:
their numbers, which ones could not be used and why, and its `locks` (`settings_seen`), and the numbers of the policy and catalogue it has when that server hands them out (`updates_seen`). While `system.apply` isn't `off`, it also says how [the operating system's settings](docs/system-settings.md) stand: names, states and reasons, no values. And it says what its system can't do (`lacks`: the names of actions such as `terminal` or `desktop`, each with one of five reasons), so that the console offers nothing that would fail there. The agent also `POST`s a small report after every job that ends (succeeded, failed, rolled back, cancelled, held for approval):
a machine id hashed with the root certificate's key (not the machine id itself, and not comparable across fleets),
platform, agent version, product, from/to version, channel, kind, automatic or not, outcome, rollback flag, time and an
error *code* (`resolve`, `download`, `verify`, `preflight`, `install`, `health`, `cancelled`). No paths, user or host names,
IP addresses or error messages. Unless `"report": {"state": false}`, the agent also sends a **snapshot** of the machine
when it changes (and at least daily): per product what is installed, what is downloaded and waiting (`ready`, `ready_reason`,
`install_at`), the install mode, whether a product was installed by a vendor's own installer (`delivery: "vendor"`, a flag the console shows on the Software page), and the admin's host-group labels. With it goes which trust file the machine has (`trust`: the root's fingerprint, the serial, and `refused` or `damaged` when something was wrong), so that you know whom it believes. The server keeps the latest snapshot per machine and
`fleet status` shows "downloaded: 2.0.0 ×412 (scheduled)" and "installs at: … ×412" per product. Reports wait in the state database while the server is unreachable (at most 100, oldest
dropped first) and go out oldest first, 20 per request, at the next check; `status` shows `reportsQueued`. A `400`/`413`
answer drops the batch (it would never succeed); any other failure keeps it. `updraftfleetd` stores them in
SQLite; `GET /admin/fleet` (every `/admin/` address needs a [signed-in person](docs/accounts.md) with the right role) returns per product the machines, machines per current version, failures by
version and error code, rollbacks, machines not seen for `stale_days`, and the newest version's attempts and failure
rate. `policy promote`/`rollout` with `--fleet-server` print a warning when that rate is above `--max-failure-rate`
(default 0.05); they still write the policy.
**Software from the catalogue.** Both off by default. `"report": {"software": true}` sends the catalogue's number, which of its packages were chosen on this machine and whether by a person or by the fleet, and what is assigned
to it but `missing`, with a word why (`failed`, `removed`, `held`, ...). `"report": {"requests": true}` lets people ask for software: machine, package and the note they typed go to the server, never a user name ([details](docs/software-portal.md#what-is-reported)).

**Telemetry and compliance (fleet console).** Also off by default: `"report": {"telemetry": true}` makes the agent send, at most
once per check interval (and at most hourly), one `telemetry` entry of scalar facts: agent version and uptime, check interval,
queued reports, free disk space of the state directory (GB), processor load (`cpu.percent`: busy share since the previous report, 0 to 100),
memory (`memory.used_gb`, `memory.total_gb`) and the used and total space of the volume that holds the state directory
(`disk.used_gb`, `disk.total_gb`), the OS name and kernel version, the hypervisor the machine runs
under (`machine.hypervisor`: vmware, qemu, apple, hyperv, virtualbox, none or unknown) and whether its guest tools run
(`machine.guest_tools`: running, absent or unknown). With `os_packages` on it adds `os.package_manager` and
`package.<name>.version` for each system package the fleet's catalogue allows, or `package.<name>.state` (`absent` or `unknown`) when there is no
version. Rules can check these against [known vulnerabilities](docs/vulnerabilities.md). With `vms` on it adds `vms.count` and, for up to 16
VMs that approved commands made there, `vm.<name>`: what the agent last did to it (`created`, `started`, `stopped`,
`suspended`, `resumed`, `reverted`, or `unknown`), never the hypervisor's id or the VM's path. `vms.on.<hypervisor>` names the VMs on it, `vms.networks` and
`vms.templates` the names the owner gave those (not what is behind them), `vms.images` those of disk images, and with `vms.copy_any` on `vms.others.<hypervisor>` the names of up to 32 VMs that the host has besides. For the same VMs `vmsnaps.<name>`
is how many snapshots the VM had when the agent last did snapshot work (or `unknown`, `off`, `unsupported`), and
`vmsnap.<name>.<snapshot>` (up to 12, the newest the agent took) its time, size when taken and whether the memory is in it (`?` when
not known). Snapshots made by hand are only counted. `"identify": true` (with
`"label": "Front desk"`) additionally sends the label and the host name, so people can find the machine; without it the console
shows the hashed id and host groups only. A machine that joins with a code has it on from the start (`updraftctl fleet init` and the
console's settings file write it too), and the name then goes with the state report as well; set it to `false` to keep it to yourself. `updraftfleetd` keeps the latest facts per machine plus a short numeric
history (500 points per metric) and serves the console: `GET /admin/machines` (`?facts=1`: with what each machine reported about itself), `GET /admin/machines/<id>[?history=<metric>]`,
`GET|PUT /admin/rules` and `GET /admin/compliance`; the console draws CPU and memory sparklines from the history
and a disk pie from the latest facts. `GET /admin/jobs[?machine=<id>]` lists what approved commands ran (state, exit code,
checks, interpreter) and `GET /admin/commands/<id>/script` returns a run-script's text as the server stored it; the
server cannot verify it (it holds no key), so the console says whether the text is one it approved itself or only the server's copy.
Compliance rules (`libs/rule_lang`) are admin-edited
`{id, title, fact, op, value, host_group?}` with `eq ne lt le gt ge version_ge version_lt present absent`; agents report
facts, never verdicts, and a fact the machine did not report is **Unknown**, never a pass. Machines are Online, Stale (3 check
intervals without a report) or Offline (10).
**What the computer is.** `"report": {"details": true}` sends the computer's name, maker, model, serial number, processor, OS version, IPv4 addresses, MAC addresses and the
account of who is signed in, with the state report. Without a word of its own it follows `identify`, so it is on for a machine that joins with a code; `false` switches it off and the
server forgets what it had. For such a machine the server also keeps the address its last report came from. The console shows all of it on the machine's **Summary**, the search finds it,
and rules can ask for `computer.model` and the like. The agent's own window shows the same under **This computer** whether it is sent or not, to everyone who can sign in there.
What a system doesn't say is left out: Linux tells the serial number only to root, Haiku tells no maker, model or serial number.
**Disks.** `"report": {"disks": true}` (off by default: volumes have names people gave them) sends, at most hourly, every local volume with its size and used space, and every disk with its
model, size and health: *good*, *failing* or *unknown* with a reason. Network and made-up file systems are left out, volumes that share their space (APFS, btrfs, ZFS) count once, at most 32 of each.
Health comes from `diskutil` on macOS, from Windows' own judgement (`MSFT_PhysicalDisk`) and on Linux from `smartctl` if it is installed. Virtual disks are always unknown, and a sleeping disk is not woken. Rules can ask for `volume.system.free`,
`volume.<name>.used_percent`, and for every machine at once `disks.fullest_percent` and `disks.failing`. Switched off, the server forgets it.

**Local accounts.** `"report": {"accounts": true}` (off by default: these are people's names) sends the accounts people can sign in with: name, whether it is locked, whether it is an administrator, last sign-in. Rules can ask for
`accounts.admins` and `accounts.enabled`. `"accounts": {"enabled": true}` (off by default, protected) lets an approved `local-account` command lock and unlock one or give and take administrator rights; never root's, the agent's own
or the last administrator's, and never with a password. See [docs/local-accounts.md](docs/local-accounts.md).
**Automation.** `"automation": {"enabled": true}` (off by default, protected) lets commands run here that no person approved, from an account the root made for that and for this machine: [docs/central-control.md](docs/central-control.md#automation).
What they may do still has its own switches, such as `scripts.enabled`.
**Self-service.** What whoever sits at a machine can do: [docs/self-service.md](docs/self-service.md). `"self_service": {"help": true}` (off by default) lets them ask for help, and only when they do, the subject, their note, the problems they ticked and,
for administrator rights, their account's name and reason go to the server. A machine that gives administrator rights for a time (`"accounts": {"enabled": true}`, off by default) sends each time with the account, how long, who allowed it and the reason: whoever answers for the fleet has to see it.

**Security posture.** `"report": {"posture": true}` (off by default, and not switched on by `telemetry`: these facts show an
attacker where to aim) adds the machine's protection settings to the same entry, or sends them alone when `telemetry` is off.
The agent reads them when it starts and then at most every 6 hours, on a worker thread, with read-only calls: tools run by
absolute path with fixed arguments, a 20 s limit (60 s for Windows Update) and an output limit; it never elevates, asks for a password or changes a setting.

| Fact | Values | macOS | Linux | Windows (written, not verified) |
|---|---|---|---|---|
| `security.disk_encryption` | on, off, unknown | `fdesetup status` | LUKS under everything `/` is stored on (`/sys/block`) | BitLocker protection of the system drive (WMI; needs the system agent) |
| `security.firewall` | on, off, unknown | `socketfilterfw --getglobalstate` | firewalld or ufw active, else `nft list ruleset` (needs root) | all three firewall profiles on, group policy included |
| `security.secure_boot` | on, off, unknown | unknown | the `SecureBoot` EFI variable | `UEFISecureBootEnabled` in the registry |
| `security.sip`, `security.gatekeeper` | on, off, unknown | `csrutil status`, `spctl --status` | not sent | not sent |
| `os.reboot_pending` | yes, no, unknown | unknown | `reboot-required`, or `needs-restarting -r` | the servicing, Windows Update and file-rename marks in the registry |
| `os.updates_pending` | a count, or unknown | what macOS found at its last check, if that is less than 7 days old | `apt-get -s dist-upgrade` or `dnf -C check-update`, on package lists less than 7 days old | what Windows Update found at its last check (7 days), without going online |
| `os.updates_waiting` | up to 10 KB numbers, none, or unknown | not sent | not sent | the updates Windows Update last found, so a console can offer them |
| `os.updates_held` | all, up to 10 KB numbers, or none | not sent | not sent | what this agent holds back |
| `os.updates_on_hold` | yes, no, unknown | not sent | not sent | whether updates are paused, by anybody, or this agent holds any |
| `os.last_boot` | seconds before the report, or unknown | `kern.boottime` | `btime` in `/proc/stat` | the system's tick count |

*On* means fully on: a disk still being encrypted is `off`. What the agent cannot tell is `unknown`, with `<fact>.reason` saying why:
`permission`, `timeout`, `no-tool`, `failed`, `output` (an answer it does not know), `unsupported`, `in-progress`, `custom` (SIP),
`rules` (firewall rules it does not judge), `stale` (old package lists, or an old check for updates) or `stopped`. No rule passes on an unknown fact.
Ready-made rules are in [examples/rules/security.rules](examples/rules/security.rules).

**What the fleet server keeps.** Everything, until its owner sets a limit; without one it prints a note at start naming the
options. `0` means keep forever, and says so without the note. Ages count from the last thing that happened (the last line
of a log, the last result of a command).

| Option | Removes | Suggested |
|---|---|---|
| `--keep-output-days N` | script output and install log text | 30 |
| `--max-output-mib N` | the oldest output and logs, when all of it together is larger than this | 2048 |
| `--keep-reports-days N` | install reports, and the entries of install logs | 180 |
| `--keep-commands-days N` | finished commands with their script text and results | 90 |
| `--keep-audit-days N` | the server's record of admin actions | 365 |
| `--keep-changes-days N` | what changed on machines ([History](docs/fleet-console.md#history)); the only one with a limit of its own | 400, also when it is not given |

**Staged rollouts** are judged from the reports, commands and results stored here, and the server cannot tell which rollouts are running. So
`--keep-reports-days` and `--keep-commands-days` refuse anything from 1 to 29. A rollout that takes longer than 30 days needs longer
ages than it takes: without that data finished machines look as if they were still waiting, and a command could be sent to them again.
`--max-output-mib` removes text only, never a command, its results or a report.

A sweep runs at start and every 15 minutes, in batches of at most 200 chunks of output or 500 rows, with requests let in
between. It never removes: rules; the latest snapshot and facts of a machine; its newest report and newest success per
product; a command that has not expired; the command with the highest serial. A command also stays as long as output of it is stored.
**Work that never ended.** A machine can die in the middle of a job, or never answer. With `--keep-commands-days N` a command goes N days
after it expired and nothing more was heard of it, whether machines finished or not; `removed` then says how many did not
(`unfinished`, and `"answered": false` when none ever answered). With `--keep-output-days N` the text of an unfinished job or install goes after N days
of silence, but only once its command has expired; a paused job gets a day more, the longest a pause lasts. The size limit never
takes output of unfinished work, so it can be exceeded, and the record says by how much. Late reports about a removed command are accepted, so the agent stops
sending them, and dropped.
The server stores at most 500 commands of people, and 500 of automation, and then refuses new ones. Expired commands, also those no machine answered, count
towards the 500 until `--keep-commands-days` is set.
Answers say what is gone: `"removed": {"at", "reason": "age", "days"}` (or `"reason": "cap", "cap_bytes"`) with an empty
text, `output_removed` on a job, machine or install in a list, and `kept_days` (`reports_kept_days` on `/admin/fleet`) where a list only goes back that far.
A removed command is remembered for a year (its id, when and why), so `GET /admin/commands/<id>/...` answers 200 with `removed` and empty lists; one
the server never had, or removed longer ago, is a 404.
SQLite files made by this version shrink while the server runs. The first start with a limit makes indexes before the server listens, which takes a while on a large database. An older file keeps its size and reuses the space; to
shrink it once, stop the server and run `sqlite3 fleet.sqlite "PRAGMA auto_vacuum=INCREMENTAL; VACUUM;"` (it needs as much free disk
space as the file). On PostgreSQL autovacuum does this. Backups keep what was in them.
**The server's record.** `updraftfleetd` writes down what admins ask of it: commands taken (id, action, product, targets, serial, and the
account and the SHA-256 of the key; checked when the server has the root certificate, `--root root.pem`) or refused, rule changes, script texts, output and
install logs read (once per 10 minutes for the same one), requests refused (10 a minute of each kind: a machine that could not prove itself, no valid sign-in, refused
admin requests; then a count) and
what each sweep removed. No tokens, script text, output or addresses go in. Each entry names the account that acted (`by`); sign-ins, failed ones (10 a minute, then a count) and account changes are in it too. Read it with
`GET /admin/audit?after=N&limit=M` (operator; at most 500 entries, oldest first; without `after` the newest ones; `next`, `more`,
`first`), `updraftctl fleet audit` or the console's Activity page. It is the server's word: whoever runs it can change it.
**Sending the record on.** Off by default. `--webhook URL` posts each entry as JSON to an https address (http only to this machine), with
`X-Updraft-Signature: sha256=<hex>`, the HMAC-SHA256 of the exact body. The secret (16 bytes or more) comes from
`--webhook-secret-file FILE` or `UPDRAFT_WEBHOOK_SECRET`, never the command line. No answer, 408, 429 and 5xx are tried 12 times with growing
pauses (up to 5 minutes); redirects are not followed; other answers drop the entry. At most 1000 entries wait, in memory; a drop is noted
in the record. Entries have consecutive numbers (`id`), so a receiver that sees a gap can fetch it with `after`. `--syslog` writes the same JSON
to syslog (facility daemon, level notice; not on Windows).
**What changed on machines.** The server compares what a machine reports with what it knew and keeps the difference: system version, names, maker, model and serial number, processor, memory, disks, addresses, agent
version, security settings, products and packages of the catalogue. It is made of what machines report anyway and goes with it: when the owner of a machine switches a report off, its history goes too. `GET /admin/changes`
(`updraftctl fleet changes [--machine ID] [--limit N] [--csv | --json]`).
**Alerts.** Off by default. The server can tell people by mail or webhook when a machine isn't heard of any more or fails a compliance rule; an admin sets that up in the console
([docs/alerts.md](docs/alerts.md)). The messages name machines as the console does.
**Metrics for Prometheus.** Off by default. `--metrics-token-file FILE` (`metrics_token_file` in the settings file) answers `GET /metrics` to whoever sends the
token in that file: machines by presence, verdicts per rule, machines per product version, command results by outcome, live lines, the
database's size and the server's version. Totals only: no machine ids, names, groups, tags or notes; rule ids, product names and versions
are in it. The token opens nothing else and no other token opens `/metrics`. An answer is kept for 15 seconds. A scrape config and three alerts are in
[examples/prometheus](examples/prometheus).
**Approved commands (fast push).** `"report": {"commands": true}` lets the fleet server's reply to each report carry commands
(`check-now`, `pause`, `resume`, `install <product>@<version>`, `rollback`). A person approves them locally
(`libs/fleet` `CommandSigner`; the server cannot forge one) and posts the envelope to `POST /admin/commands`; agents poll at each
check, so delivery takes up to one `check_interval_minutes`. An agent verifies the signature, that its account may sign this, then expiry,
a strictly increasing serial and the target (all machines, machine ids or host groups), runs it through the normal engine
(so health check, rollback and the recall list still apply) and reports `applied`, `refused` or `failed` with a short code.
`install` is refused while paused or outside the window unless the command sets `override_window`. A fast push does not
outlive the policy: the next check returns the machine to the policy's target, so make it durable with `policy promote/rollout`.
`GET /admin/commands` lists commands with applied/refused/failed counts.

**Staged rollouts.** `updraftctl fleet rollout` and the console's Rollouts page take a new version, a script or an OS packages
job through rings, for example 5%, then 25% after 4 healthy hours, then everyone. A ring advances only when someone approves it;
the server keeps no plan and never advances one. `GET /admin/rollout?product=&version=&after=` (or `?commands=a,b`)
gives each machine's latest reported outcome, nothing the agents did not already send. Version rollouts need the agents'
`report.url` with `state` on (the default); script and package rollouts need `report.commands` as well.
See [docs/fleet-console.md](docs/fleet-console.md#staged-rollouts).
**Who may approve, and two people.** Each account in the trust file has its own rights, such as `command:run-script`, and may be limited to
some machines. `require_cosign` in that file names the actions that need two people. Both approvals cover the same bytes (target, expiry, serial and
the need for two included). The first person pushes with `--two-people`, a second one approves it (`updraftctl fleet pending`, `fleet approve ID`,
`fleet deny ID`, or the console's Rollouts page). Refusals are `no-trust-file`, `unknown-key`, `certificate-ended`, `clock-wrong`, `bad-signature`,
`not-allowed`, `cosign-missing`, `serial-ahead` and `automation-off`. Results carry the fingerprints of the keys that approved, never the names.
What to do when a key is lost or stolen: [docs/approval-keys.md](docs/approval-keys.md#when-a-key-is-lost-or-stolen).

**Scripts (`run-script`).** An approved command can carry a script (sh, bash, zsh, PowerShell, cmd, Python, Perl, Ruby, Node.js or AppleScript:
[the table](docs/fleet-console.md#script-languages); at most 48 KiB) with arguments, a time limit (up to 4 hours) and named checks: `exit-code N`, `output-contains TEXT`,
`file-exists /abs/path` and `program /abs/path [args]` (passes on exit 0). The body travels inside the approved payload, so the
relay cannot change it. An agent runs one only with `"scripts": {"enabled": true, "interpreters": ["sh"], "max_output_kib": 1024}`
(off by default, refused with `scripts-off` or `interpreter`; a listed one that is not installed is refused with a code that names it, such as
`no-perl`). It runs one script at a time, without a shell, in a scrubbed
environment and a private folder. **The whole output streams to the server** in chunks of up to 16 KiB at least every 2 s, up
to `max_output_kib` (beyond that it is counted, not sent, and the result says `truncated`). The result is `applied` when the
exit code is 0 and every check passes, otherwise `failed` with `exit`, `check`, `timeout`, `cancelled`, `crash` or `start`.
With `--at 03:00 --on mon,fri --until 2027-03-01`, `--every 60 --until …` or `--when "the last business day at 18:00" --until …` ([days in words](docs/schedule-rules.md); console: **On a schedule**) the command leaves the script on the machine, which runs it at those times in its own
local time, for at most 366 days. A machine that was off runs it when it is back, within `--catch-up` minutes. Every run has a result and output of its own (`updraftctl fleet runs --command ID`,
`GET /admin/commands/<id>/runs`), and the approver's right is checked again before each. **Stop**, **Pause** and **Resume** work on it as on a running job.
Output can contain anything the script prints, so only enable scripts on machines whose output you may collect.
Only the machines it is for and whoever approves it can read a script and its output, not the fleet server; that needs a machine whose key somebody vouched for.
Refusals are `clear-text` (somebody could have read it on the way) and `sealed-key`. See [docs/encrypted-scripts.md](docs/encrypted-scripts.md).
`GET /admin/commands/<id>/machines` gives each machine's result and checks; `GET /admin/commands/<id>/output?machine=&after=`
pages the output. `GET /admin/commands/<id>/envelope` gives the approved command back as it was sent (operators only; recorded as `envelope-read`), so
the console can check its signature and push it again.

**Messages (`message`).** `updraftctl fleet push --action message --title "Printer moved" --text "…" [--urgent]`, or **Send…** in the console, shows a text to the people at the machines, with the
name of who approved it. It has no links and no formatting. An urgent one stays in a window until somebody closes it. The result is `queued` until somebody saw it, then `shown`; `not-shown` when nobody did
before the command expired. `"messages": {"enabled": false}` refuses them (`messages-off`). The fleet server can read a message.

**Downloads (`fetch`).** An approved command can name a file to download (an ISO, a disk image): its file name, an
https address (or plain http to the machine itself), its SHA-256 and its size, up to 64 GiB. An agent takes one only with
`"downloads": {"enabled": true, "hosts": ["mirror.example.com"], "dir": "/srv/isos", "max_gib": 64}` (off by default; `dir`
defaults to `<state_dir>/downloads`); otherwise it refuses with `downloads-off`, `host` (the address, or any redirect, is
not on `hosts`) or `size`. A fetch that arrives while another downloads waits its turn: its result is `queued` (counted
as running) until it starts, up to 32 waiting, then `busy`. The queue survives a restart. The command names only the file, never a folder. The file
is downloaded with a download manager of its own (no update-source credentials, never in the way of an update), resumed
after a restart, throttled by `max_bytes_per_sec`, and checked against the approved hash before it takes its name. A file of
that name already there is kept: `present` when it is the same file, `exists` (failed) when it is another. Other failures
are `hash`, `size`, `host`, `network`, `io` and `disk` (it needs the file's size plus 1 GiB free). Progress lines come back
as the command's output, so `fleet output --command ID --follow` and the console follow it. A fetch is an explicit request:
like a manual install it does not wait for the maintenance window or a metered connection. Scripts get the folder as
`UPDRAFT_DOWNLOADS`, so a run-script can attach or unpack what a fetch brought.

**Network boot (`netboot`).** An agent on a lab host can be the lab network's boot server. It runs dnsmasq for DHCP
and TFTP and serves iPXE scripts, kernels, initrds, ISOs and installer answer files (Ubuntu autoinstall, Debian preseed,
RHEL-family kickstart) to UEFI and BIOS machines. Everything about the network is the owner's, in `"netboot"` (off by
default; the system agent only, unless `"dhcp"` is `"none"` or `"helper"`: then a small [boot helper](docs/netboot.md#an-agent-that-is-not-root-the-boot-helper) runs dnsmasq as root). An approved `netboot` command carries the profiles: MAC, host name,
kind, the kernel and initrd (and Ubuntu's ISO) as files in the downloads folder pinned by SHA-256, extra kernel arguments
and the answer file. Each listed machine installs once. When its installer calls `{{done_url}}`, it and every unlisted
machine boot their local disks. The command is applied when every machine called back, and fails with `timeout` when it
expires first (`file` when a file does not match, `replaced` when a newer netboot command arrives). Refusals are
`netboot-off`, `needs-system`, `boot-helper`, `interface`, `dnsmasq`, `port` and `file`. The command's output names host names only
unless `report_clients` is on. See [docs/netboot.md](docs/netboot.md). A profile can name the hypervisor (`vmware`,
`qemu`), so the answer file installs its guest tools (`{{guest_tools}}`), and an agent package that the installer fetches
with its config (`{{agent_install}}`, from the owner's `netboot.agent_config`), so the new machine enrolls on first boot.
Windows 11 installs the same way (`"kind": "windows"`): iPXE starts WinPE through wimboot, and Setup runs from an SMB
share of the ISO's contents named in the owner's `netboot.windows` (`wimboot_arm64`, `wimboot_amd64`, `share`,
`share_port`, `share_user`, `share_password`). A profile it cannot serve is refused with `windows-source`. See
[docs/windows.md](docs/windows.md). Proxmox VE does too (`"kind": "proxmox"`), and its agent can then make VMs there. With
`"dhcp": "proxy"` the boot server works beside a router that keeps handing out the addresses.

**OS packages (`packages`).** An approved `packages` command installs, updates or removes OS packages through the machine's
package manager (apt, dnf, yum, zypper, brew, winget, pkgman): `{"op": "install", "packages": [{"name": "htop", "version": "3.3.0-4"}]}`.
What may be named is what a person let in with a grant ([docs/software-portal.md](docs/software-portal.md)); the owner can turn it off with `"os_packages": {"enabled": false}` or `"remove": false`
(`{"op": "upgrade"}`, every waiting update, goes past the grants and needs `"upgrade": true`; with names it updates those where they are installed).
`{"op": "system-update"}` installs the operating system's own updates (Windows Update, macOS' `softwareupdate`, or the Linux package manager) and needs
`"os_updates": {"enabled": true}`; it never restarts the machine. On Windows it can name KB numbers to install now, and `hold-updates` and
`release-updates` hold updates back until a day and let them go (`"os_updates": {"hold": true}`). The result is what the package manager says is installed afterwards, not what the tool printed. Refusals
are `packages-off`, `not-granted`, `remove-off`, `upgrade-off`, `pinned` (the policy decides that package), `os-updates-off`, `no-manager`, `needs-system` (apt, dnf and zypper run as root) and
`needs-user` (brew never runs as root), and on Windows `windows-only`, `hold-off`, `hold-ended`, `hold-too-long` and `updates-held`; failures are `locked`, `exit`, `timeout`, `missing`, `health`, `output`, `restart-needed`, `managed` and `not-offered`. Commands run one at
a time (`queued` while one runs). A package product follows the approved policy's `"packages"` section (one version string or
`"latest"` per channel, pins and platform overrides, no rollout) and goes back to the version before when its health check
fails (`rollback-unavailable` when the repositories no longer have it). See [docs/packages.md](docs/packages.md).

**Restarts (`restart`).** An approved `restart` command restarts a machine whose owner turned it on with `"restart": {"enabled": true,
"defer_hours": 8, "warn_minutes": 10, "window": {...}}`. The person at it is warned and can put it off within `defer_hours`; it never
interrupts an install, and is `applied` only once the machine was seen to start again. See [docs/restarts.md](docs/restarts.md).

**Files (`collect`).** An approved `collect` command brings back files its owner listed: `"collect": {"enabled": true, "entries":
{"nginx": ["/var/log/nginx/*.log"]}, "max_kib": 2048}`. The command names an entry, never a path. The files are sealed to the approving
key, so the fleet server cannot read them; it sees the entry names, the number of files and their size. With `"telemetry"` the
agent reports the names of the lists (`collect.lists`). It can also bring a picture of what a VM's screen shows, when the owner set
`"vms": {"pictures": true}`. See [docs/collect.md](docs/collect.md).

**Virtual machines (`vm`).** An agent with VMware Fusion, UTM, Tart, libvirt, Hyper-V, VirtualBox, plain QEMU on a Mac or a Proxmox VE server can create, start, stop, suspend, resume and delete VMs from an approved
`vm` command, with an iPXE boot disk that chains to its own boot server, so a new VM installs itself over the network.
Everything it may use is the owner's, in `"vms"` (off by default; the system agent only drives Proxmox VE): the hypervisors, templates, networks and
limits. It only ever starts, stops or deletes VMs it created. Refusals are `vms-off`, `needs-user`, `hypervisor-off`,
`template`, `network`, `limit`, `exists`, `not-ours`, `boot` and `busy`; failures are `tool`, `automation` (macOS did not
allow the agent to control UTM) and `mac` (the hypervisor gave the VM another MAC). On Fusion and libvirt the same command takes a snapshot, goes back to one (**everything since is lost**; the
console and CLI ask first) or deletes one, within the owner's `max_snapshots` and `max_snapshot_gib`; the others do not
(`snapshots-unsupported`). See [docs/vms.md](docs/vms.md#snapshots).

**Stopping and pausing work (`job`).** An approved `job` command stops, pauses or resumes the work an earlier command started
on that machine, named by the earlier command's id: `{"action": "job", "job": {"op": "pause", "command": "cmd-…"}}`. It
adds no new gate and runs nothing: it only reaches work the agent is already doing for an approved command, and the agent
answers `applied` (with `pending` when it takes effect at the work's next safe point) or `refused` with a reason:
`no-job` (nothing of that id is running or waiting here), `not-stoppable`, `not-pausable`, `cannot-pause` (the platform
cannot suspend a process), `already-paused` or `not-paused`. The work's own result says `paused` while it holds (not
final) and goes back to `started` or `queued`; a stopped job ends `failed` with `cancelled`. A pause lasts until it is
resumed or its command expires, and never longer than 24 hours, then the work goes on by itself; pauses do not survive a
restart of the agent. An install command's own result is final once the install is accepted unless `report.install_logs`
is on, so the console offers controls for a running install only with install logs; the CLI works either way. What can
be controlled:

| Work | Stop | Pause and resume | Platforms |
|---|---|---|---|
| A running script | yes: the whole process group (POSIX) or job object (Windows) ends | yes: SIGSTOP/SIGCONT to its process group; on Windows the processes of its job object are suspended. The time limit stands still while paused | macOS, Linux; Windows written, not verified |
| A download (`fetch`) | yes, the part already fetched is kept | yes: the transfer stops; it goes on with a Range request and the whole file is still checked against the approved hash | all |
| A download waiting its turn | yes, removed | yes, held in its place | all |
| An install or rollback (package) | yes: before the install phase it ends `cancelled`; in it the installer stops before its next step and rolls back everything it changed (`rolledback`) | yes: the download stops (as above), or the installer holds between steps | all |
| A vendor installer, a self-update, a health check | refused (`not-stoppable`, `not-pausable`): they cannot be undone from here | | |
| An install waiting its turn | yes, removed | yes, held | all |
| OS packages running | refused: a package manager is never cut off part-way | | |
| OS packages waiting their turn | yes, removed | yes, held | all |
| A `vm` command running | refused: a hypervisor tool is never cut off part-way | | |

A VM itself is suspended or resumed with the `vm` command's `suspend` and `resume` ops (Fusion: `vmrun suspend … hard`
and `vmrun start`; UTM: `suspend … with saving` and `start`). The tray app and `updraftctl agent` do the same locally for
the machine's own work (`stopWork`, `pauseWork`, `resumeWork` with `{"job": N}` or `{"command": ID}`; `work` lists what
is under way, each entry with `can`: the operations the agent would take now), with the same rights as `cancel`: an
administrator or the agent's own user. The agent's window lists that work under *Working*, with **Stop…**, **Pause** and **Resume** for the
chosen entry. A button is on only when the agent's `can` lists that operation. The agent's answer, a refusal included, is shown in words
([light](docs/screenshots/agent-paused-light.png),
[dark](docs/screenshots/agent-paused-dark.png)).

**Screen sharing and macros (`desktop`, `macro`).** From the console's Desktop window an operator can see a machine's screen,
control it, and play mouse and keyboard macros. The owner turns each on, all off by default:
`"desktop": {"enabled": true, "control": true, "macros": true, "ask": true, "max_minutes": 60, "max_fps": 60}`. The person at
the machine is asked (only the owner can set `"ask": false`, and only on a machine-wide agent), sees a banner the whole time and can end it. Pictures and
input are encrypted between the machine and the console; the fleet server's relay (`--desk-port`, off by default) cannot read
them. **What leaves the machine:** everything on the shared screen while a session runs, to the operator who asked, and to the
fleet server only how it went (duration, number of keys and clicks, never what was typed). `unattended`, which a person
has to approve, also shows the sign-in and lock screen, without a question. The console's setting **Lighter sessions** (off) sends less over slow lines. See [docs/desktop.md](docs/desktop.md).

**Terminal (`terminal`).** From the console's Terminal window an operator can use a shell on the machine, **with all the agent's
rights: root, or SYSTEM on Windows, on a machine-wide agent**. Off by default: `"terminal": {"enabled": true, "max_minutes": 60}`.
Nobody at the machine is asked; the Updraft app there says when one is opened. It is encrypted between the machine and the
console, over the same relay as screen sharing. **What leaves the machine:** what the shell shows, to the operator who asked, and to
the fleet server only how it went (duration, bytes typed and shown, never what). See [docs/terminal.md](docs/terminal.md).

**Services, processes and the log.** `"manage": {"enabled": true}` (off by default) lets an approved command look at them live, `"control": true` also start, stop and end them. The machine searches its
log itself and sends only the newest lines that match. **What leaves the machine:** what is looked at, to the operator who asked, encrypted; to the fleet server only that it was opened and how it
ended. See [docs/manage.md](docs/manage.md).

**Commands at once (the live channel).** `"report": {"commands": true, "live": true}` keeps a line to the fleet server open, on which it says
"there is something for you". The agent then makes its ordinary report and gets the approved command with the reply, so a push, a
script or a terminal starts within a second and not at the next check. When the fleet server also hands out the updates, it says so when another policy concerns this machine,
and the agent checks at once. The line carries no command and no data. It uses a WebSocket, else
server-sent events, else long polling; `"live": ["sse", "poll"]` names the ones to use, for terminals too. Off by
default, because an open line shows the server when this machine is switched on. The console shows how each machine is connected.
Without it nothing is missing, only slower. On the server, `"live": ["poll"]` in its config offers fewer ways, and `[]` turns the channel off;
it keeps at most 5000 lines, and at most half of what `ulimit -n` allows. See [docs/live.md](docs/live.md).

**Install logs.** `"report": {"install_logs": true}` (off by default: logs can name paths) streams every install, update and
rollback's log to the server as it is written: the installer's own output (package installers and vendor installers) and the
agent's lines about that job, warnings and errors apart, capped by `scripts.max_output_kib`. Each job sends an `install_log`
record when it starts and when it ends (`succeeded`, `failed`, `rolledback`; `held` when it was downloaded to wait for
approval, a window or a schedule; `handed-off` when the agent restarts to update itself); a job a fleet command started uses the command's
id, so its log also shows under that command. `GET /admin/machines/<id>/installs` lists a machine's last 50;
`GET /admin/machines/<id>/installs/<log>/output?after=` pages one.

**Fleet console and CLI.** `updraft-fleet` (Qt Quick) shows Overview, Machines, Software, Rollouts and Compliance, edits
compliance rules in a form, and sends commands in three steps (what, for whom with a live count, review and
approve). The approval key can be [kept on your computer](docs/approval-keys.md), so it is chosen once, and has [a certificate that ends](docs/approval-keys.md#looking-after-it). A [script editor](docs/fleet-console.md#script-editor) writes, approves and runs a script in one step, and
[results](docs/fleet-console.md#results) puts what a command came to on every machine together. The same operations exist for scripts:

```
updraftctl fleet machines   --server URL [--json | --csv]
updraftctl fleet machines   ... --where 'disk.free < 10 GB'            # those a condition holds for; fleet push takes --where too
updraftctl fleet except --server URL --rule ID --machine ID --until 2027-03-01 --reason "New disk ordered"   # may fail it until then
updraftctl fleet doctor MACHINE --server URL                   # why a machine does not answer, and which setting its owner would change
updraftctl fleet forget ID --server URL                                      # a machine that is gone for good; needs an admin's sign-in
updraftctl fleet wake ID --server URL --key FILE               # through a machine that is awake there (docs/wake.md)
updraftctl fleet tag --server URL --machine ID --add lab      # tags and notes live on the server; push --tag lab names the machines
updraftctl fleet compliance --server URL [--json | --csv] [--fail-on-noncompliant]   # exit 1 for CI
updraftctl fleet rollout create --server URL --product P --version V --policy-file channels.json \
                                --ring group:canary,soak=1h --ring 25%,soak=4h,max-failures=10%,min-results=5 --ring everyone
updraftctl fleet rollout create ... --script fix.sh | --install NAME   # stage a script or an OS packages job instead
updraftctl fleet rollout show ID [--json]              # what each ring reported; exit 3 when halted
updraftctl fleet rollout advance ID --key KEY [--override REASON] [--dry-run]   # approves ONE ring: the next
updraftctl fleet rollout recall ID --key KEY                         # approves the version's recall and takes the plan's pins out
updraftctl fleet push --server URL --key KEY --action install --product P --version V --group lab [--dry-run]
# asks first where the machines are the server's word: --tag, --where, a script to a group or everyone, a name nobody vouched for
updraftctl fleet push ... --action run-script --script provision.sh [--interpreter NAME] [--arg A] [--timeout-min 30] \
                          [--check "nginx:program:/usr/bin/pgrep nginx"] [--check done:output-contains:READY]
updraftctl fleet push ... --action run-script --script report.sh --when "every weekday at 09:00 and 17:00" [--from DATE] --until DATE   # prints the next runs first
updraftctl fleet schedules --server URL [--ended] [--json]   # every script that runs by itself, and how it went
updraftctl fleet push ... --action fetch --url https://mirror.example.com/os.iso (--sha256 HEX --size BYTES | --from-file os.iso) [--name F]
updraftctl fleet push ... --action netboot --profiles profiles.json   # the boot server's profiles; {"profiles": []} clears them
updraftctl fleet netboot example --kind debian|ubuntu|rhel|windows|proxmox --dir DIR [--arch arm64] [--hypervisor vmware|qemu]
updraftctl fleet netboot windows-files ISO-OR-FOLDER --dir DIR [--name PREFIX]   # WinPE's bcd, boot.sdi, boot.wim and their pins
updraftctl fleet push ... --action packages (--install NAME[=VERSION] ... | --remove NAME ... | --refresh)
updraftctl fleet push ... --action vm --vms vms.json                  # create, start, stop, suspend, resume or delete VMs on a VM host
updraftctl fleet push ... --action vm --op suspend|resume|start|stop|delete --vm NAME [--vm NAME]   # VMs the agent made
updraftctl fleet push ... --action vm --op snapshot|revert|delete-snapshot --vm NAME --snapshot S [--confirm S]   # revert and delete ask first
updraftctl fleet push ... --snapshot-first S --snapshot-vm NAME [--vm-host ID]   # any push: a snapshot first, the push only once it is taken
updraftctl fleet push ... --action job --op stop|pause|resume --job COMMAND_ID   # the work an earlier command started
updraftctl fleet push ... --action macro --macro macro.json   # play mouse and keyboard steps; the person there is asked
updraftctl fleet macro check macro.json                                      # is this macro valid? nothing is sent
updraftctl fleet vm example --hypervisor fusion|utm|libvirt|hyperv|tart|virtualbox|proxmox|qemu [--guest debian|windows] --dir DIR   # a VM, its netboot profile and answer file
updraftctl fleet push ... --wait [--timeout 20m] [--group-output] [--format csv]   # any action, then the combined results of every machine
updraftctl fleet results  --server URL COMMAND... [--wait] [--group] [--format text|csv|json]   # the same for an earlier push
updraftctl fleet output   --server URL (--command ID | --log ID) --machine M [--follow]   # exit 1 unless it passed
updraftctl fleet installs --server URL --machine M [--json]
```

`--server` may be left out: `$UPDRAFT_FLEET_SERVER` is used, else the server `fleet login` last signed in to (its address only, in
`updraft-fleet/profile.json` in your data folder; `$UPDRAFT_FLEET_PROFILE` names another file). Which one is said on stderr. `--machine`
takes a whole id, at least its first 6 characters, or an exact label; one that could be several machines is refused.

`push` picks a script's language from its first line or extension and says which. `push` targets exactly one of `--all`, `--group G` (repeatable) or `--machine ID` (repeatable); `--dry-run` prints the approved
command without sending it. The Rollouts page flags a command when failures reach 20% of the machines that answered (at least 3). See [docs/fleet-console.md](docs/fleet-console.md).
A failed health check rolls back automatically, and a failed target is not retried until the policy changes or someone asks.

**Self-update.** An agent updates itself, its window, the console and the server once a person granted their packages: [docs/self-update.md](docs/self-update.md). A product with `"self": true` in its settings is the agent's own package too. The agent never installs it itself: after the
download and checks it copies `updraft-swap` into `<state_dir>/swap/` (never run from the directory being replaced), writes a
plan there, starts the helper and exits. The helper waits for the agent to exit, runs the normal journaled install into the real
directory but does **not** commit it, restarts the agent (`self_restart_command`, default `launchctl kickstart -k` /
`systemctl restart updraftd` / `sc start UpdraftAgent`) and waits. The new agent writes a confirmation once it has stayed up for
`self_confirm_ms` (default 30000); the helper then commits. With no confirmation within `self_swap_timeout_ms` (default 180000)
the helper stops the agent (`self_stop_command`, Windows only by default), replays the journal back to the old version and
restarts it; the agent records the bad version and does not retry it until someone asks. Every phase is written (fsync'd)
before it happens: if the helper dies, the next agent start resumes it, and running `updraft-swap --dir <state_dir>/swap` by
hand does the same. The generated service units set `KillMode=process` (systemd) and `AbandonProcessGroup` (launchd) so the
helper survives the agent's exit. `self_max_boots` is gone (the helper owns rollback).

**Delta updates.** `updraftctl delta OLD.upkg NEW.upkg -o X.udelta` makes a zstd patch (the old package is the reference
prefix, long-distance matching). `updraftctl release create --delta 1.0.0=X.udelta NEW.upkg` uploads it and adds an approved `delta_from` entry.
`release create --delta-from OLD.upkg` (repeatable) builds and attaches it in one step; with `--to dir:PATH`, `--delta-last 3` does so for
the last three releases in that folder. It prints what each upgrade will download, and leaves out a delta that saves less than 20%.
An agent uses only a delta from the version it has. The first update after a setup-program install is a full download, because setup
does not fill the agent's package cache.

**Waking machines.** With `report.wake` a machine reports its network cards' hardware addresses and the name you give its network; with `wake.send` one
that stays on wakes the others there, for an approved `wake` command. Both off by default; see [docs/wake.md](docs/wake.md).

**Packages from a machine nearby.** With `nearby`, one machine at a site shares its cached packages and the others take them from it before
using the internet line. Off by default on both sides; see [docs/nearby.md](docs/nearby.md).
The agent uses a delta only when the installed version's package is still cached and the delta is smaller; it rebuilds the package,
checks the full package's sha256/size from the manifest, and falls back to the full download on any mismatch. Packages over 1 GiB get no delta.

**Progress and timing.** Every place an installation runs shows how far it is and how long it has taken. All of them
use one tracker (`updraft/base/Progress.h`), so they show the same numbers. It never goes backwards. It only estimates
the time left once there is some progress and some time to go on, using the average rate over the whole run. Until then
it uses the median of the product's last five successful jobs, and it drops that guess once a run is slower.
- **Installer wizard:** an overall bar, the current step with the file being copied, and the elapsed time with the time
  left. When bundled prerequisites are installed first, a second bar shows the package at hand. A step that copies a whole folder (`File /r`, `CopyFiles /r`) reports bytes as it goes, so the bar
  does not freeze on large files. A large package shows a "Preparing setup" window while it is copied, checked and
  unpacked.
- **Main window:**
  - an overall bar, a bar for the current phase (looking up, downloading, checking space, installing, health check),
    and a status line;
  - a progress bar in the product's row;
  - an **Activity** tab listing every install, update and rollback with its start time, result, duration and how far it
    got.
- **Colors:** *View ▸ Colors…* sets the main color and the gray, for light and for dark mode; the agent and the fleet console share them. One that would be hard to read is made darker or lighter.
- **Tray:** any click opens the menu, for the agent and the fleet console alike; on Wayland a left click opens the window (`ui_style::TrayMenu`). The icon becomes a progress ring while a job runs. The tooltip and menu show the percentage and time left.
- **Command line:**
  - `updraft-setup /S`, `updraftctl run` and `updraftctl uninstall` draw a bar on stderr when it is a terminal.
  - `updraftctl agent install|rollback … --wait` follows the agent's job with a bar, prints how long it took, and exits 1
    if the job fails.
  - `updraftctl agent jobs` lists recent jobs with durations.
  - Away from a terminal nothing extra is printed. `UPDRAFT_PROGRESS=lines` prints one line per 10% instead (for logs),
    and `UPDRAFT_PROGRESS=off` turns the bar off.
- **Agent:** sends at most five progress updates a second, plus every phase change; each update is a database write and
  an IPC broadcast. History lines read "update to 2.0.0 succeeded in 0:42". The `jobs` IPC method returns the same timing.

**Installer options.** `updraft-setup --silent /PAGE.options.EDITION=pro --set NAME=VALUE --lang de` (`/PAGE.<page id>.<VAR>=value`
is checked against the script: an unknown page or field is an error, and it may not contradict a `--set` of the same variable). `updraftctl sfx PKG -o setup.exe --sign-cmd "signtool sign /fd SHA256 /a {file}"`
runs your signer after the package is appended and rejects the result if the embedded package can no longer be read
or was altered; a signed Windows installer is found through the PE certificate table. CMake: `-DUPDRAFT_SIGN_COMMAND=...` for the Windows installer target,
`-DUPDRAFT_STATIC_SETUP=OFF` to skip the static stub.
`--verbose` prints every step of a silent run (as the `--log` file has them). Exit codes: 0 done, 1 failed (rolled back),
2 cancelled, 3 usage, 4 elevation refused, 5 license activation refused or the server unreachable (see
[License activation](docs/uds-grammar.md#license-activation)), 6 the computer does not meet the script's `Requires`
(see [Prerequisites](docs/uds-grammar.md#prerequisites)).
`updraft-setup --modify DIR` / `--repair DIR` change or repair an installation
([details](docs/uds-grammar.md#changing-and-repairing-an-installation)); script authors can step through a run with
`updraftctl run --trace` ([Debugging scripts](docs/uds-grammar.md#debugging-scripts)).

**macOS packaging.** `updraftctl macapp` builds `Name.app`: the `updraft-setup` wizard as its executable, the package in
`Contents/Resources/`, an `Info.plist` from the script (`MacBundleId`, `Name`, `Version`, `WizardIcon` as the app icon)
and, with `--deploy-tool macdeployqt`, the Qt frameworks. Unlike the single-file installer it can be signed: `--sign-cmd`
runs on the finished bundle, and the test checks `codesign --verify --deep --strict` after an ad-hoc signature.
`updraftctl dmg` wraps the app with an `/Applications` link (`hdiutil`, UDZO). `updraftctl pkg` makes an Installer
package for MDM (`--agent-config FILE` also drops a fleet enrollment config in `/Library/Application Support/Updraft/agent.json`
if none exists; a file agents would refuse is refused here, as in the `.deb` and `.rpm`): `pkgbuild` puts the app in `/Library/Application Support/Updraft/Setup/` and a `postinstall` runs it
silently (`--set`/`--sections` become its answers), then `productbuild [--sign IDENTITY]`. Notarization is up to you
(`xcrun notarytool submit … --wait`, then `xcrun stapler staple`); updraftctl never handles Apple credentials.

**Linux packages and one layout on every OS.** `updraftctl deb` and `updraftctl rpm` write native packages without dpkg or
rpm (`updraftctl deb app.upkg -o acme.deb --stub updraft-setup-linux-x64 [--arch amd64|arm64] [--set N=V] [--sections a,b]
[--agent-config F] [--maintainer "…"]`; rpm takes `x86_64|aarch64`). `--stub` is a Linux `updraft-setup` build and is required
because this repository cannot build one on a Mac; its ELF header is checked against `--arch`. The wrap is the same on macOS and
Linux: the package carries the setup program and the `.upkg` in a fixed place and a post-install step runs it silently,
so the product lands in `$APPDIR` with its normal `.updraft` record and agent updates, Change/Repair and uninstall behave the
same whichever installer put it there.

| | setup + package | log |
|---|---|---|
| macOS `.pkg` | `/Library/Application Support/Updraft/Setup/<App>.app` | `/Library/Logs/Updraft/<id>-setup.log` |
| deb / rpm | `/usr/lib/updraft/setup/<product>/{updraft-setup, setup.upkg, agent.json?}` | `/var/log/updraft/<product>-setup.log` |

Removing a deb/rpm runs `updraft-setup --uninstall` (deb `prerm remove`, not on upgrade; rpm `%preun` when `$1 = 0`); the `.pkg`
has no uninstall hook. Versions map `1.2.0-beta.1` → `1.2.0~beta.1`. `--agent-config` copies a fleet enrollment file to
`/etc/updraft/agent.json` (0600) only when none exists. Once the agent updates the product, `dpkg -l` / `rpm -q` / `pkgutil`
still show the version that was packaged.

**The agent's own Linux package.** On Debian or Ubuntu, `cmake --build BUILD --target updraft_agent_deb` writes
`updraft-agent_<version>_<arch>.deb` with `updraftd`, `updraftctl` and the self-update helper (no Qt, no window; everything in
`/usr/lib/updraft/agent`). Build it on the oldest release it is for. It needs `dpkg-dev` and `file` there. It starts the service once there is an
`/etc/updraft/agent.json`, which it never replaces; removing the package keeps that and `/var/lib/updraft`, purging deletes both.
An agent that came by it updates by the next one ([docs/self-update.md](docs/self-update.md#an-agent-from-its-deb)).
It is the package a netboot profile's `agent` names for Debian and Ubuntu machines. There is no `.rpm` of it yet.

## Vendor installers
An artifact can be a vendor's MSI, setup `.exe`, `.pkg`, Qt Installer Framework installer or a `.dmg` with an application, hosted with the release or pinned to the vendor's
https URL. Each needs a grant that a person approved, naming its hosts and licences; a machine's owner can turn them off with `external_installers.enabled`.
`external_installers.without_grant` (off) lets the products in a machine's own settings do without one. See
[docs/external-installers.md](docs/external-installers.md).

## Security

See [docs/SECURITY-AUDIT.md](docs/SECURITY-AUDIT.md): 27 findings fixed, a review and trials with 16 more, and 3 open, each with a
recommended fix. Rules that affect operators:
- The agent's state directory must belong to the agent's user (or root) and must not be writable by anyone else. The
  agent makes it 0700 (a protected ACL on Windows, untested) and refuses to start otherwise. `updraftd` likewise refuses
  a config file that other users can write.
- Over IPC, `status`, `listProducts`, `history` and `checkNow` are open to anyone who can connect. Every other method
  needs root or Administrators, or the agent's own user. No dedicated "updraft" group exists: the system socket is open
  only to the daemon's primary group.
- One stolen key can approve whatever its account may, until it is revoked or its certificate ends. Two people can be asked for on commands, not on policies and releases ([docs/approval-keys.md](docs/approval-keys.md)). Keep the root's key offline.
- A policy ends after 90 days unless `policy expire DAYS` (or `never`) says otherwise. An ended one starts nothing new once that time has passed: no install, update or move off a recalled
  version. What is installed stays, its recalls still hold, and approved commands still work. The agent says so until the publisher approves
  a newer one (`policy renew`, or any edit), so approve more often than it expires. The console says so a month before, and a
  fleet server that approves renews its own policy by itself.
- Manual installs and rollbacks never go to a version the policy recalled, and `rollback` only goes to an older version.
- **Approved packages.** `updraftctl approve-package FILE.upkg` writes `FILE.upkg.sig`, approved by an account that may publish
  releases, and `updraftctl sfx` embeds it. Build `updraft-setup` with `-DUPDRAFT_SETUP_ROOT=root.pem`: it then refuses
  packages that are not approved, wrongly approved or approved for something else, and accepts no other `--root`. Without a
  built-in root certificate, `--root FILE` turns the check on. With neither, packages are **not** checked, and silent
  runs say so. Setup always works on a private copy, verified before extraction, and `--sha256 HEX` pins its hash. The
  agent vouches with the approved manifest's hash instead.
- **Downgrades are opt-in per release:** `updraftctl release create --allow-downgrade`. Without it, a manual install of
  an older version, or `rollback V`, is refused. Recalls that a person approved for, and automatic rollbacks, always work.
  **One exception, undoing a recent update:** going back to the version installed just before is allowed without its
  `--allow-downgrade` when all of these hold:
  - the target is the version this machine had immediately before the current one (no chains: after undoing 3 → 2,
    going on to 1 needs consent again);
  - the current version finished installing less than `undo_window_hours` ago (agent config, default 72; 0 turns the
    exception off). When the clock went back since, that is unknown, and it refuses;
  - the current version's release was not published with `--no-undo` (for releases that change data one way; if the
    agent does not know, it refuses);
  - the target is not recalled by the policy, and the caller is allowed to roll back at all (an administrator or the
    agent's own user).
  A refused rollback says which condition failed. An allowed one is logged as "allowed as an undo of a recent update".
- **The Windows installer runs `updraftd prepare-state`** before installing the service. It moves aside a
  `ProgramData\Updraft` folder, or files in it, that another user created, restricts the folder, and creates
  `agent.json` from the sample if there is none. The Windows ACL code is untested.
- The daemon sets `umask 022` (units: `UMask=0022` / `Umask`), so software it installs is readable by its users.

## Windows installers (behind a flag)
Two flags, both off by default:
- `-DUPDRAFT_WINDOWS_SUPPORT=ON` compiles the native Windows backends (real registry, `.lnk` shortcuts, SCM via `sc.exe`, UAC `runas`, `WM_SETTINGCHANGE`). Without it Windows-targeted scripts still run against the sandbox's file-backed registry, and on a real Windows system they fail with a clear message instead of pretending.
- `-DUPDRAFT_WINDOWS_INSTALLER=ON` (requires the first, Windows only; configure fails fast otherwise) adds two `.msi` files, and the packages (`.upkg`, target `updraft_windows_packages`) that Updraft updates itself with where it didn't come by an `.msi`. Both are built from the same staged files (`cmake/UpdraftWindowsInstaller.cmake`):

| `.msi` (target) | Installs |
|---|---|
| `Updraft-<ver>-<platform>.msi` (`updraft_msi`) | `%ProgramFiles%\Updraft`: the `UpdraftAgent` service (LocalSystem, restarted on failure; config `%ProgramData%\Updraft\agent.json`, never overwritten), the tray app with a Start menu entry, PATH |
| the same, with **Updraft Fleet** ticked | `%ProgramFiles%\Updraft Fleet`, too: `updraft-fleet.exe` with a Start menu entry, and `updraftctl.exe`. It needs Windows 10 version 1809 or later with a desktop: elsewhere the box is grey and `ADDLOCAL=Fleet` is refused |
| `UpdraftFleetServer-<ver>-<platform>.msi` (`updraft_fleet_server_msi`) | `%ProgramFiles%\Updraft Fleet Server`: the `UpdraftFleetServer` service as LocalService, its settings in `%ProgramData%\Updraft Fleet Server\server.json` |

- **They are built with WiX 5** (`dotnet tool install --global wix --version 5.0.2`, `wix extension add --global WixToolset.UI.wixext/5.0.2`): later versions have a licence to accept or to pay for.
- **Group Policy and Intune:** `msiexec /i Updraft-….msi /qn CONFIG=C:\path\agent.json` starts the agent from that config when the machine has none. `ADDLOCAL=Main,Fleet,Autostart` chooses the parts; without it only the agent and its window are installed. A newer `.msi` replaces an older one and keeps the parts; uninstall with `msiexec /x` or Add/Remove Programs.
- **Uninstalling** keeps `%ProgramData%\Updraft` (the agent's config and state) and `%ProgramData%\Updraft Fleet Server` (the fleet's data); the console's settings live in each user's profile.
- **The fleet server's service** writes `server.json` on its first start (`--config FILE` makes one when missing): `bind` 127.0.0.1, port 8444, `fleet.sqlite` beside it, readable only by Administrators and the service. To serve agents on other machines, set `bind`, `tls` and `tls_key` there and open the port in the firewall. Keys: `bind`, `port`, `data`, `db_url`, `tls`, `tls_key`, `updates`, `updates_upload`, `updates_limit` (GiB), `updates_port`, `gopher_port`, `updates_bind`, `old_clients_port`, `root`, `signer`, `sso` ([company sign-in](docs/accounts.md#company-sign-in-single-sign-on)); options on the command line win over the file. Make the first account as Administrator: `updraftfleetd user add NAME --role admin --config "%ProgramData%\Updraft Fleet Server\server.json"`.
- Network-booted Windows machines can take the agent as the `.msi` too: name it as the profile's `agent` ([docs/windows.md](docs/windows.md)).
- Signing: `-DUPDRAFT_SIGN_COMMAND=...` signs the `.msi` files.

## Not verified / not done (be skeptical of these)
- **Second approvals** are tested end to end on macOS with throwaway keys (`tst_approvers`, `tst_two_people`,
  `tst_fuzz_two_people`, `tst_console_core`) on SQLite. On PostgreSQL 17 pushing, approving, declining and reporting were tried once
  by hand. The suites also pass on Windows and Linux. There is no hardware key support.
- **Pausing a script on Windows** (a job object, then `NtSuspendProcess` on each of its processes) and stopping its whole
  process tree are covered by the suites on Windows 11 arm64. `vmrun suspend` and UTM's `suspend … with saving` are
  checked as argument lists against fake tools only; neither has been run against a real VM. A pause is not saved: if the
  agent restarts, paused work is gone (a script) or starts again from its saved state (a queued download or install). A
  pause running out (the command's expiry, or 24 hours) is tested with the engine's clock moved on, not by waiting.
- **VMs on Hyper-V** are checked against a stand-in only; none was made for real yet. VirtualBox and plain QEMU were tried on Apple silicon only. Copying any VM of the host was tried for real on Proxmox only, and no copy of a Windows VM was made. Tart takes VMs from a template only, since iPXE crashes under Apple's firmware.
- **VM snapshots and pictures** were tried with empty VMs on Fusion and libvirt, off and running; not with an installed system in the guest.
- **Fleet accounts**: company sign-in was tested only against a stand-in provider, never a real one. The real macOS Keychain was not
  exercised (the test is opt-in, `UPDRAFT_TEST_REAL_SECRET_STORE=1`), nor were the Windows Credential Manager, the Linux Secret Service, or
  the account tables on PostgreSQL (`UPDRAFT_TEST_PG_URL` runs that suite).
- **Start Menu, file associations and default apps** are tested against the sandbox (registry records, `.lnk`/`.desktop` files,
  `mimeapps.list`, a LaunchServices stand-in) on this Mac. The native Windows code (`IShellLink`, `SHChangeNotify`, the
  Default apps page, the `DefaultAssociationsConfiguration` policy) and the Windows and Linux native tests
  (`tests/native/TstNativeWin.cpp`, `TstNativeLinux.cpp`) have **never been compiled or run**. The macOS native test
  (`tst_native_mac`) skips unless `UPDRAFT_NATIVE_TESTS=1`, because it changes this Mac's default app for a made-up
  `.updrafttest` type (and restores it). Run by hand on macOS 27, it showed that macOS asks the user to confirm each change of
  default app, so it needs someone at the Mac to click.
- **Screen sharing** was tested end to end on this Mac with a made-up screen (sessions, consent, macros, a real local relay over
  `ws` and `wss`, VideoToolbox and tiles). In containers, X11 under Xvfb and GNOME 48 on Wayland were seen and controlled for
  real, KDE Plasma 6.3 only its dialogs and input (`tests/desk/wayland`). On GNOME all mouse events went missing in one run, which
  did not happen again. A Windows 11 and a Debian machine in
  virtual machines were seen and controlled with nobody signed in. A real macOS screen, several monitors, and H.264 by a graphics card
  on Linux (its headers are checked against Apple's decoder, the card's part is not) are untried.
- **License activation** was tested end to end on this Mac against `updraft-activation-server` over plain HTTP on 127.0.0.1.
  Its `--tls` mode (OpenSSL) is tested in-process with a self-signed certificate (`tst_httpserver`); a real HTTPS deployment,
  proxies and captive portals have not been tried. The server keeps state in one
  JSON file and is meant for small deployments and tests, not for heavy load.
- The activity log's result lines ("Installation completed…", "Rolled back…"), the client's activation messages, the
  tray and main window (including the What's new card) and the CLI are English only; the server's own messages are
  whatever the server sends. The wizard has `de/fr/es` catalogs, including its activation and Change/Repair texts and the
  prerequisite headings; the line describing each unmet requirement is built by the runtime and stays English.
- **Windows:** the agent (as an SCM service), `updraftctl` and the tray app are built with MSVC and run on Windows 11
  arm64, where every suite passes ([docs/windows.md](docs/windows.md)). The `.exe` and `.msi` installers were installed, upgraded and
  uninstalled on a clean Windows 11 VM, as SYSTEM and without the wizard's window. `runas` elevation and amd64 are untested, and so are
  pkexec/osascript elevation and live service start/stop on macOS and Linux.
- Real GitHub was never contacted; the publisher/agent are tested against an in-process fake (including its write endpoints, which only approximate GitHub's behaviour).
- Built and tested on macOS only, but only against sandboxes/fakes where they touch the OS: agent self-update (restart + rollback), custom wizard pages, locked-file / delete-on-reboot, firewall / scheduled-task ops, delta updates, `LangString` and wizard translations, `--sign-cmd`. The real `netsh`/`schtasks`/`ufw`/`launchctl` calls, `MoveFileEx`, and Authenticode/`codesign`/notarization with real certificates have never run. The PE-signed trailer lookup was tested with synthetic PE headers, not a real signed `.exe`.
- The `de/fr/es` translations were machine-written and need a native-speaker review.
- **macOS single-file installers cannot be signed or notarized as they are.** Checked here with an ad-hoc signature: `codesign` refuses a Mach-O with a package appended ("main executable failed strict validation"), and `updraftctl sfx --sign-cmd` correctly reports the failure instead of shipping the file. For macOS, ship a `.pkg`/`.dmg` or an app bundle that carries the package in `Resources`. The PE (Windows) path is the one `--sign-cmd` is designed for, and it has only been tested with synthetic PE headers.
- Packages built with `LangString`, custom pages or wizard branding (`WizardIcon`/`WizardImage`/`WizardColor`) keep script format 1, so an older setup shows them without those parts. Scripts with `Requires` or `Activation` are format 2 (`Requires memory` 4) and an older setup refuses them (tested by reading a format-3 program). This includes `Activation` packages built before the gate existed: a setup from before it refuses new activation packages. Agent configs and manifests have no version number: an older agent ignores `install_mode`, `source` and `report`.
- **Prerequisites** are tested against the sandbox's `prereqs.json`. The real detectors (registry for `vcredist-*`,
  `dotnet --list-runtimes`, free disk space through `QStorageInfo`, `/detect` commands) ran only on this Mac where they
  apply (disk space, commands); the Windows registry path and a real bundled runtime installer have never run.
- **Change/Repair** were tested in the sandbox and the wizard on this Mac. Add/Remove Programs' `ModifyPath` and
  `NoModify` are written by Windows code that has never been compiled. The tray app's **Change or repair** menu repairs
  through the agent, and opens `updraft-setup --modify` for a product whose setup offers Change.
- **deb and rpm** were run through real tools in Docker on this Mac's arm64 architecture (Debian stable-slim with dpkg, Fedora
  with rpm 6.1): `dpkg -i`, `dpkg -V`, `dpkg -r`, and `rpm -i`, `rpm -V`, `rpm -U --force`, `rpm -e` all succeed, and
  `rpmkeys -Kv` reports the header and payload SHA-256 digests OK. That check found three rpm bugs, now fixed: no payload digest
  (rpm 6 says "no digest"), an `identity` payload that rpm cannot open (it is a gzip stream of stored blocks now), and the
  payload-size tag that must be the uncompressed size. Still unchecked: x86_64 packages (never emulated), other rpm
  versions (older RHEL/SUSE rpm 4.x), Ubuntu/older dpkg, rpm and deb **signing** (packages are unsigned; rpm needs
  `--nosignature`), `apt`/`dnf` installing from a repository, and the install scripts running a *real* `updraft-setup`:
  the stub was `/bin/true`. No Linux `updraft-setup` has been built. Packages are uncompressed (the `.upkg` inside is
  compressed already).
- **Pre-download and schedules** were tested in the engine with an injected clock (floor, host group, admin slot, user time,
  wake after sleep, recall while held, `predownload`, `next`, newer policy format), in the UI (card, table, screenshot
  [agent-install-later](docs/screenshots/agent-install-later-light.png)) and through the publisher CLI. Not tried: a real sleep/wake cycle, a
  clock change or time-zone change while a timer is armed (the timer is recomputed from the clock each time it fires, at
  most six hours ahead), a daylight-saving transition on a real machine, and the
  tray notice for a scheduled update was not seen in Notification Center. An agent built before this version has no
  policy format check: it ignores `install_at`, `next`, `predownload` and `schedules` and would install at once, so those
  must be updated before a policy uses the keys (nothing has shipped yet; this matters for any build already deployed).
  Agents with this version refuse a policy whose `format` they do not know and keep following the last one they accepted. Fetching ahead
  adds a download for every machine that is not at the target (`predownload` is off unless the publisher asks).
  Daylight-saving behaviour was measured under `TZ=Europe/Berlin` (`tst_install_schedule_dst`) and that found a bug, now fixed: a
  weekly slot whose start falls in the spring gap (02:30 on 2026-03-29) was skipped for a week. What happens now: a
  local `install_at` in the gap means the first minute after it, an ambiguous one (autumn) means the first occurrence, a
  weekly slot in the gap opens at 03:00. Other zones were not run, and the engine tests do not change zone.
- **Fleet snapshots** are new state in the same outbox, capped with the job reports at 100, so a long outage can push old job
  reports out. The server keeps only the latest snapshot per machine.
- **macOS packaging** was checked on this Mac with an ad-hoc signature: `codesign --verify --deep --strict` (also on the app
  inside the mounted `.dmg` and inside the expanded `.pkg`), `hdiutil verify` and `pkgutil --expand-full` pass. The app
  was not opened from the `.dmg` in Finder, and the `.pkg` was **not installed** (it
  needs an administrator), signing with a Developer ID and notarization have not been tried, and `macdeployqt` output
  was not checked on a clean Mac.
- **Ask before installing**: the "Update ready" notification and the What's new card were tested and photographed
  ([agent-whats-new](docs/screenshots/agent-whats-new-light.png)); a real notification in Notification Center was not seen.
- **Static-host sources** were tested against a local fake host and `file:` mirrors, not against a real CDN or bucket.
- **Fleet reports** were tested with the fleet server in-process and as its own program on 127.0.0.1 over plain HTTP.
  HTTPS is tested in-process only (`tst_httpserver`); a real deployment and many agents at once have not been tried.
- **Ageing out and the server's record** were tested on SQLite and on PostgreSQL 17 (a scratch container on this Mac; set
  `UPDRAFT_TEST_PG_URL` to run those cases), with a few thousand rows, and once on a 400 MB SQLite file with 100,000 logs (debug build: the longest batch held the database for
  about 60 ms, the median 5 ms; removing by the size limit was not timed; `UPDRAFT_SWEEP_TIMING=1` repeats it). A database of many gigabytes and PostgreSQL's own space reuse were not. The webhook was
  tested against a receiver on 127.0.0.1 over plain HTTP only, not over https to a real service. `--syslog` was seen in the macOS log once by hand;
  Linux was not tried.
- **Freeing the seat on uninstall** was tested against `updraft-activation-server` on 127.0.0.1.
- The self-update helper was tested with fake restart/stop commands (`cmake -E true`) and a fake "new agent" in the test process; the default `launchctl`/`systemctl`/`sc` commands and the `KillMode`/`AbandonProcessGroup` behaviour have not been run against a real service manager. On Haiku they have: a good version was confirmed, one that didn't start was undone. If the helper dies **and** the new agent cannot start at all, nothing resumes the swap until `updraft-swap --dir <state_dir>/swap` is run by hand.
- `updraft-setup-static` links the Updraft libraries statically and no Qt. On Linux it needs nothing but the C library (libcurl is loaded only for an activation); on a Mac it still loads libzstd, libsodium, utf8proc and pcre2 from Homebrew, so it is not a lone-file installer there. The GUI wizard stub is not static at all. There is no install RPATH yet.
- Delta packages are limited to 1 GiB.
- Backups are fsync'd, but directory durability on Windows is best-effort and untested.
- The GUI was exercised by tests and photographed in real macOS windows ([docs/screenshots](docs/screenshots)). The tray icon's
  progress ring was checked as an image but never seen in a real menu bar. The real tray/menu-bar look, macOS
  `LSUIElement` behaviour and Linux StatusNotifier fallbacks need a manual pass.
- The wizard's `de/fr/es` texts are machine-seeded and need a native-speaker review. Progress texts built outside the
  wizard ("elapsed", "left", phase names in the main window) show in English.
- The GUI look (icons, badges, cards) was checked in real macOS windows in dark mode and offscreen with a
  light palette. It has not been seen on Windows or Linux desktops, or in macOS light mode in a real window. Only macOS
  gets a bundle icon (`Updraft.icns`). On Windows, `updraft.exe` embeds `Updraft.ico`, rendered at build time by
  `updraft-icongen`, and it was seen in the taskbar of a Windows 11 VM.
- The wizard tests run offscreen by default; `QT_QPA_PLATFORM=cocoa` with `UPDRAFT_SCREENSHOTS=<dir>` runs them in real
  windows and saves the screenshots (that is how `docs/screenshots` was made).
- The terminal bar was watched in a real macOS terminal (a 480 MB silent install). It redraws with a carriage return and
  padding (no escape codes) and reads the terminal width, which should work in any console but was not seen on
  Windows (that code has never been compiled).

## Licence

[GNU AGPL, version 3](LICENSE), with [two exceptions](LICENSE-EXCEPTIONS.md): installers you make with Updraft are yours, for software under any terms, and the clients for old systems may be linked with their compilers' libraries.
Whoever passes on a changed Updraft, or lets others use one over a network, has to offer its source under the same licence.
What others wrote that is in Updraft keeps its own terms: [installer/licences](installer/licences/THIRD-PARTY.txt), and `libs/legacy/cross/zlib` in the source.
