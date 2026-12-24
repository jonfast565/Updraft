# Updraft

A cross-platform (macOS verified; Windows/Linux written, not verified) software updater and fleet manager on Qt 6 / C++20.
Agents (`updraftd`) poll a signed `channels.json`, install and roll back; the fleet console (`updraft-fleet`) shows machines,
telemetry and compliance and pushes signed commands through `updraft-fleet-server`.

## Layers
- `libs/*`: static/shared libraries made with `updraft_add_library()` (`cmake/UpdraftLibrary.cmake`; generates
  `updraft/<name>/Export.h`, macro `UPDRAFT_<NAME>_EXPORT`). Backend libraries (`base`, `model`, `fleet`, `package`, ...) are
  standard C++20 and never mention Qt (`tests/qt_free_lint.cmake` checks). Qt lives only in the GUI libraries, `ui_style` (theme,
  icons, style sheet), `ui` (agent window + tray), `fleet_ui` (console pages), `packager_ui` (the packager, an app and a console page) and `setup_ui`, in the Qt adapters (`io_qt`,
  `qt_convert`) and in the desktop apps. The network clients (`client`, `fleet_client`) are std C++; `ui::QtAgentClient` and
  `fleet_ui::QtFleetClient` bridge them to signals.
- `libs/fleet/RuleSchema`: the single definition of rule objects, fields, types and operators. The parser, completion, highlighter and
  `docs/rule-language.md` all read it; change it there, then regenerate the table with `updraftctl fleet rules reference` (a test checks).
- `libs/terminal_screen` hands libvterm only what `Guard` lets through: libvterm trusts its input, and a machine's output is untrusted.
- `libs/notify`: notification policy (`notify::Gate`: categories, mute, de-duplication, rate cap), standard C++ only; the Qt
  `notify::Notifier` wrapping it and the delivery (`ui_style::TraySink`) live in `ui_style`.
  Anything that wants to tell the user something goes through `notify::Notifier`, never `QSystemTrayIcon::showMessage` directly.
- `libs/keys`: the only place that finds a signing key. Name it with a `KeyRef`, never pass a path or keep a copy; tests get a ring in memory
  (`KeyRing::use`), and only `main()` calls `useSystem()`. A new one-click action goes into `ConsoleWindow::harmless` only if it loses nothing.
- `libs/certs` (OpenSSL) issues and checks certificates; `libs/model/Trust` (agent: `TrustKeeper`) says whose signature counts for what: ask it, never compare keys yourself (`docs/central-control.md`).
  The root is configured on each machine and chosen by a person in the console and `updraftctl` (`keys::KnownFleet`), never taken from the server. It signs the trust file and nothing else.
- Machines prove themselves with a key of their own (`model/MachineKey`, server: `MachineRegister`, agent: `Enrolment`); who a machine is comes from the signature, never from the body.
  What the fleet may set on a machine is in `model/SettingsSchema` and nowhere else: a setting that can run code or name a program, path, host or source is `Protected`, and `locks`, trust and the server's address never get in. A new agent setting gets a line there or a reason not to,
  and a name in `fleet_ui/SettingEditor`.
- `fleet::Rights` is the one table of actions, their rights and who may hold them: a new command needs a line there. Tests make a fleet with `tests/support/TestFleet.h`; keys and certificates are never checked in.
- `libs/live` + `libs/live_server`: the one live channel for agents and console (`docs/live.md`). It carries hints, never data or commands, and every feature must
  work over a WebSocket, server-sent events and long polling: a new one gets a test on each.
- `apps/*`: thin `main.cpp` + CMake per executable.
- There is more than one agent: `updraftd` (`libs/agent`), and the clients for old systems on `libs/lite`: `apps/updraft9x` (Windows 95 to 7),
  `apps/updraft-macos9` and `apps/updraft-macosx`. **A change to one is ported to the others as far as they can take it**, in the same piece of work:
  put it in code they share (`libs/model`, `libs/lite`) where that works, with a test in `tests/lite`. What can't be ported (they have no TLS, no
  commands and no random source) is said in `docs/old-systems.md` and to the user. A client that can't be built or tried here is named as such.
- `tests/*`: one doctest suite per area (`tests/support/Test.h`), registered with `updraft_add_test()` in `tests/CMakeLists.txt`,
  linking no Qt; suites for widgets and Qt adapters live in `tests/gui` (`updraft_add_qt_test()`). Mutation-fuzz tests in
  `tests/fuzz` for every parser.

## Coding conventions
- Everything that can be modelled is a class; use static members of the class that needs a helper, not free functions.
- Guard clauses, keep nesting to about two levels; small functions (15-20 lines); prefer a table of handlers to long if/else chains.
- Short explanatory comments, never change-log comments.
- Parsers validate everything and reject the whole input with a reason. Verify a signature over the raw bytes before parsing them.
- Unknown is never Pass: agents report facts, not verdicts.

## Privacy and security rules
- Reports are privacy-preserving by default (hashed machine id; no host/user names, IPs, paths). New data is opt-in per agent
  config (`report.telemetry`, `report.identify`, `report.commands`) and documented in the README.
  One exception, decided by the owner: `trust` (which root and which trust file a machine has) goes with `report.state`, because a revoked account is gone only once every machine has the new file.
  Also sent without a switch by a machine that joined a fleet: `settings_seen` (numbers of its settings, its locks, names of what it can't use), because the console would otherwise show settings that are not in force.
- Commands are signed locally with a person's own key, and for them the fleet server is an untrusted relay; agents verify signature, account and right,
  expiry, strictly increasing serial (per account) and target. A fast push never outlives the signed policy.
- A fleet server may have a service account (`ServerSigner`): it signs `policy`, `settings` and `software` and nothing else, only what it made itself from requested changes, and only for an admin
  whose session had a second factor (`accounts::Access::Signing`), never for the shared token. A new endpoint that leads to a signature uses that access. Never widen a service account's rights in `fleet::Rights`.
- Vendor installers run only when the machine owner enables `external_installers` and names product, hosts and licences; never relax a gate because a manifest asks.
- Never commit keys, tokens or `.vm/` material. `.gitignore` covers `*.key`, `*.pem`, `.env`, `*.sqlite`.

## Build and test
```
cmake --preset mac-debug && cmake --build --preset mac-debug
ctest --preset mac-debug -E native        # about 2 minutes; the native suite is opt-in
QT_QPA_PLATFORM=offscreen UPDRAFT_SCREENSHOTS=/tmp/shots build/mac-debug/tests/tst_fleet_ui
```
- Always run commands from the repository root with absolute paths; `build/` is ignored.
- Keep screen text to a few words: explanations go into a `ui_style::InfoBubble`, no marketing copy. Warnings before a dangerous step stay visible.
- GUI changes: look at the screenshots in light and dark mode, and keep accessible names on every control
  (`tst_fleet_ui` fails on an unnamed control and on tone colours below 3:1 contrast).
- The icon (`Updraft.icns`) is rendered at build time by `updraft-icongen` from the brand mark in `libs/ui_style`.

## Docs
`README.md` (layout, config keys, fleet reports), `docs/fleet-console.md`, `docs/SECURITY-AUDIT.md`, `docs/uds-grammar.md`.
