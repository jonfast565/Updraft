# Updraft

A cross-platform (macOS verified; Windows/Linux written, not verified) software updater and fleet manager on Qt 6 / C++20.
Agents (`updraftd`) poll a signed `channels.json`, install and roll back; the fleet console (`updraft-fleet`) shows machines,
telemetry and compliance and pushes signed commands through `updraftfleetd`.

## Layers
- `libs/*`: static/shared libraries made with `updraft_add_library()` (`cmake/UpdraftLibrary.cmake`; generates
  `updraft/<name>/Export.h`, macro `UPDRAFT_<NAME>_EXPORT`). Backend libraries (`base`, `model`, `fleet`, `package`, ...) are
  standard C++20 and never mention Qt (`tests/qt_free_lint.cmake` checks). Qt lives only in the GUI libraries, `ui_style` (theme,
  icons, tray), `quick_style` (the Qt Quick look: QML module `Updraft.Style`), `ui` (agent window + tray, QML module `Updraft.Agent`), `settings_ui` (the form for a machine's settings, QML module `Updraft.Settings`: agent and console share it), `fleet_ui` (the console, QML module `Updraft.Fleet`) with what it is made of (`fleet_forms`, `console_core`, `session_ui`, `catalog_ui`, `people_ui`), `packager_ui` (the packager, an app and a console pane),
  `software_ui` (software as icons or a list with search and filters: agent and console share it), `code_edit` (the text editor for scripts, QML module `Updraft.Code`), `ide_ui` (the script IDE, an app and a console window), `help_ui` (the help window, QML module `Updraft.Help`) and `setup_ui` (the setup wizard, QML module `Updraft.Setup`), in the Qt adapters (`io_qt`,
  `qt_convert`) and in the desktop apps. The network clients (`client`, `fleet_client`) are std C++; `ui::QtAgentClient` and
  `fleet_ui::QtFleetClient` bridge them to signals.
- The console is six libraries with one namespace, `updraft::fleet_ui`, each with a QML module: `fleet_forms` (`Updraft.Fleet.Forms`: forms, lists and results that don't know who is signed in), `console_core` (`.Core`: `ConsoleCore`, scripts, results, rollouts. Only its `CommandSender` approves and sends commands, `MachineOrders` makes them for jobs, VMs and waking, `ServerCalls` asks the server), then side by side
  `session_ui` (`.Sessions`), `catalog_ui` (`.Catalog`) and `people_ui` (`.People`), and on top `fleet_ui` with the other pages, the windows, the tray and all QML files. A class goes into the lowest one that has all it needs; `cppherd move <old library> <new library> <class>...` moves some into a new library.
- `libs/discover` (question, answer, proof; the old clients have it, too), `discover_net` (UDP) and `fleet_find` (console, `updraftctl`) find a fleet server that moved, and the one that made a code (`docs/finding-servers.md`). **Who answers counts for nothing before `Answer::problem` is ""**, and only then an entry goes into `io::Detours`,
  which sends everything for one address to another and pins the server's TLS key. Settings are never changed by it. Tests put a `Seeker::Ask` of their own there: no suite asks the real network.
- `base::PathBuilder` builds the text of a path as each system writes it and takes it apart (one class per way: Posix, Windows, Mac OS 9, RISC OS). It never looks at a disk, so all of them are tested everywhere.
  The old clients' `legacy::Paths` and the setup scripts' `Ground` are built on it: a new system gets a class there and a line in `forPlatform`, never another `if` on the style.
- **A thread is held by a `base::ThreadHandle`**, never by a bare `std::thread`: it starts it, asks it to stop, wakes it and waits for it, and whoever is to manage the thread gets the handle. Work asks `stopping()` or sleeps with `sleepFor()`, instead of a flag, a lock and a wake-up of its own.
- `libs/rule_lang/RuleSchema`: the single definition of rule objects, fields, types and operators. The parser, completion, highlighter and
  `docs/rule-language.md` all read it; change it there, then regenerate the table with `updraftctl fleet rules reference` (a test checks).
- `libs/day_rules/DayRule`: the language for schedules in words (BasicBudget's, with times of day). One function per grammar rule, the grammar is in `docs/schedule-rules.md` and a test parses its examples.
  It comes over the network and old clients compile it: no regex, no locale, bounded work. `fleet::RuleTimes` works its days out once, and `TaskSchedule::read` never depends on the time zone.
- `libs/desk_helper` + `apps/updraft-desk`: the agent's helper for a screen nobody sits at (`desktop.unattended`, protected): root or SYSTEM, one session, no Qt. On a Mac the app does it (`updraft --unattended`), before Qt starts.
- `libs/sound`: the devices, packing and echo of sound in a screen session, for `libs/desk` (`HostSound` on the machine, `ViewerSound` in the console). Suites use `TestSoundDevices` and never a device of this computer. The machine's microphone needs a yes of whoever sits there, each time (decided by the owner): `HostSound` asks, and no setting answers for them.
- `libs/boot_helper` + `apps/updraft-boot-helper`: root's part of a boot server whose agent runs as a user; `libs/boot_net` is what both share. The agent names machines and nothing else: never let it send a path, a file or a network.
  The program may load only the system's libraries (`tests/system_links.cmake`), so what it uses of `base` must not need Homebrew's (why `TextCase.cpp` is apart). Which dnsmasq root runs is `DnsmasqProgram`'s to say.
- The agent is eight libraries with one namespace, `updraft::agent`, each only on those before it: `agent_config`, `machine_facts` (what a machine reports), `machine_care` (accounts, services, firewall, kept settings), `agent_run` (scripts, vendors' installers), then side by side `agent_install` (`InstallDesk`, the agent's own updates),
  `agent_work` (network boot, VMs, system packages) and `agent_sessions`, and on top `agent` (the engine, its endpoints, reports). A class goes into the lowest one that has all it needs.
- `libs/os_packages` (`PackageManager`: apt, dnf, brew, ...) and `libs/vm_hosts` (`VmHost`: Fusion, libvirt, Proxmox, ...): one interface, a class for each, one list of them all (`PackageManagers`, `VmHosts`).
  What one of them can't do or does in another way is a method of the interface with a default, **never a comparison with its name outside of its class**. A new one gets a class and a line in the list; tests compare the names with `Grant::managers` and `fleet::Vms::hypervisors`.
- The compiler of setup scripts is `uds::Compiler` (which section or function a line is in) with a reader for each kind of line in `libs/uds_lang/src/compile` (header, requirements, activation, pages, flow, conditions, commands), all on `LineReader` and sharing a `ScriptUnit`: a new header line or flag goes into the reader it belongs to.
- **What systems do differently is an interface with a class for each system**, each in a file of its own (`src/system/` of its library), and one place that chooses (`here()` or `forSystem()`): `SystemCalls`, `ProcessCalls`, `FileCalls`, `AppFolders`, `PathTrust` (`base`), `FactSource` (`machine_facts`), `ProcessSource` (`manage`),
  `ScreenSession` (`agent_sessions`), `ServiceManager` (`machine_care`), `RestartTool` (`agent`), `SocketCalls` (`httpserver`), `Waker` (`io`), `Disk`, `FileSource`, `VersionSource` (`uds_runtime`), `ServiceSetup` and `ProcessHost` (`updraftd`). A class that is only text (folders, service files, commands) compiles everywhere and is tested everywhere.
  A new difference goes into these, not into an `#if` in the code that uses them; one `#if` around one call may stay.
- What the agent does with a policy: `PolicyDesk` looks at the update source and checks what it finds (signature, form, number), `ReleaseDesk` decides which release each product gets and when (gates, waiting releases, approvals), `AgentAnswers` tells windows and `updraftctl`. Each knows the agent only as its host.
- Work that can be stopped, paused or resumed is a class on `agent::Work` (`libs/agent/src/work`, one for each kind) and a line in `WorkTable`; `WorkControl` finds it and ends its pauses.
  `VmRunner` has `libs/agent_work/src/vm` (`VmRefusals` says whether a command may run, `VmWork` runs it on the worker's thread, which knows only copies).
  A part that only wants to say something (history, log, events to windows) or to know the time gets the engine's `Voice`, not the engine.
- What a command does is a class on `agent::CommandHandler` (with work in the background: `BackgroundCommand`; `libs/agent/src/commands`) and a line in `CommandTable`. `CommandIntake` has checked signature, account, right, expiry, serial and target before `CommandDesk` hands it over; a handler says only whether the owner allows it, and who approved it is `CommandOrder::by`.
- The software of a machine is `agent::SoftwareDesk`'s, with a class for each part (`libs/agent/src/software`): `ProductList` (what is here), `SoftwareChoices`, `SoftwareOffers` (what may be done, and why not), `SoftwarePortal` (for whoever sits there), `AssignedKeeper` (what the fleet assigned), `SystemSoftware`, `OwnWindow`. They share a `SoftwareContext` and know the agent as a `SoftwareHost`.
- What goes over the line to the fleet server is in `libs/agent/src/fleet`: `FleetLink` (joining, reports, the wake line), `CommandInbox` (commands in its answers), `SettingsRounds` (new settings, until they count), `SystemDesk`, `MachineState` (what it is told of the machine), `NearbyDesk`.
  `FleetSide` owns and connects them, hands out what the server answers and gathers what it is told.
- `AgentEngine` only puts the parts of the agent together, in an order that matters, and passes requests on: it grows by a line for a new part, not by a method. When it looks for updates and what holds that back is `Rounds`'; what follows once a job is done, `JobAftermath`'s.
  A part that comes with the start is a member of `RunningParts` with a class of its own in `libs/agent/src/start`, which gets a `PartContext`; `PartStarter` starts them all and ends them, those with threads while everything they talk to is still there.
  What the agent touches of the machine and tests replace is a line in `MachineAccess`, not a setter. What a desk asks of the agent is answered by its `...Side` (`InstallSide`, `PolicySide`, ...), whose `Around` names the parts it needs, never the engine.
- Installing, rolling back and removing is `agent::InstallDesk`'s (queue, phases, health check, way back), with `InstallQueue`, `FailedInstalls`, `ReleaseLookup`, `PackageFetch`, `InstallWorker`, `VendorInstalls` and `HealthProbe` for the parts.
  How something gets on or off the machine is a class on `InstallWay` (`src/ways`: package, vendor's installer, system feature, removal, the agent's own update) and a line in `InstallWays`; it tells the desk through `InstallCourse` and everyone else through `JobTeller`. It knows the agent only as an `InstallHost`: whether something may be installed at all is `InstallGrants`' to say.
  A session with a console (terminal, services and logs) is a class of its own on `agent::SessionBroker`, which has what they share: never copy a broker.
- A class of the console that a page or window sees stays a thin front, with the work in classes of its own in a folder beside it: `RolloutPlans` has `console_core/src/rollouts` (publishing, approving a ring, recalling, what a person is asked, all on `RolloutPart`, knowing the console only as a `RolloutHost`),
  `MachineSettingsDesk` has `fleet_ui/src/settings` (offers of places, how settings stand, what waits for approval). `ConsoleDesk` has `fleet_ui/src/console` (the notice, the first steps, questions, links between pages, the server's line),
  `MachinesDesk` `src/machines`, `ComplianceDesk` `src/compliance`, `ApproversDesk` `people_ui/src/approvers` (`ListCheck`: whether the chosen root vouched for the server's list; ask it before believing any of it), `RuleForm` `fleet_forms/src/rule`. In `libs/desk`, `HostSession` holds the locks and threads, and pictures, pointer and macro are parts that know it only as a `PictureHost`.
- **Files of machines** (`docs/files.md`): `libs/files` has all of it that is not about a network. `files::Reach` alone says what may be touched, for window, commands and old clients; each system's disk is a `files::Disk`, each operation a `files::Task`, and `FileQueue` (several at once) or `FileTurn` (one thread) runs them.
  `libs/file_session` is the live session, `libs/file_post` the encrypted parcels by way of the server's `FileShelf`, which never learns a name. On the agent `MachineFiles` has the one queue, whoever asked. A new operation is a `Task` and a line in `Operation`, never a second way to the disk.
  In the console everything that shows operations is `TransferBoard`. The old clients' disks are `legacy::DiskCalls`, a class for each system (`WinDisks`, `Mac9Disks`, `RiscDisks`, `MacOSXDisks`); `FileOrders` and `FilesDesk` use them, `FileWork` is their queue, and their windows show `FileRows`.
- An old Mac OS X shows its screen through `apps/updraft-macosx/screen`, a helper in the person's session: `legacy::FarScreen` asks it, `legacy::ScreenServer` answers there, both only text and portable. How a program gets into that session is `legacy::SessionCommand`'s to say, where a picture comes from a class on `ScreenSource`.
- `libs/terminal_screen` hands libvterm only what `Guard` lets through: libvterm trusts its input, and a machine's output is untrusted.
- `libs/notify`: notification policy (`notify::Gate`: categories, mute, de-duplication, rate cap), standard C++ only; the Qt
  `notify::Notifier` wrapping it and the delivery (`ui_style::TraySink`) live in `ui_style`.
  Anything that wants to tell the user something goes through `notify::Notifier`, never `QSystemTrayIcon::showMessage` directly.
- `libs/keys`: the only place that finds a signing key. Name it with a `KeyRef`, never pass a path or keep a copy; tests get a ring in memory
  (`KeyRing::use`), and only `main()` calls `useSystem()`. A new one-click action goes into `CommandSender::harmless` only if it loses nothing.
- `help/*.md` is the help in the windows, one set of articles for all programs (`docs/` is the reference). `libs/help` reads it; `help::HelpPages` says which page has which article. macOS shows it as a Help Book, Windows as a `.chm`, Linux in `help_ui`'s window,
  which also opens where the system's viewer can't; the old clients have `help/old`, in ASCII. **Who changes a page changes its article in the same piece of work**, and a new page gets one: `tests/help_lint.py` finds names the windows no longer have.
- `libs/script_text` is the text of scripts (languages, colours, templates, lint) and runs nothing. `day_rules`, `script_text` and `rule_lang` are below `libs/fleet` and share its namespace; `libs/stuffit` is below `libs/legacy`. A file that moves is moved in `cmake/LegacyCore.cmake`, too (`legacy_core_lint` tells).
- `libs/fleet_setup`: founds a fleet on this computer (`NewFleet`: keys, trust file, first admin, server as a service of the user). All or nothing: until `adopt()`, `undo()` leaves nothing.
- `libs/certs` (OpenSSL) issues and checks certificates; `libs/model/Trust` (agent: `TrustKeeper`) says whose signature counts for what: ask it, never compare keys yourself (`docs/central-control.md`).
  The root is configured on each machine and chosen by a person in the console and `updraftctl` (`keys::KnownFleet`), never taken from the server. It signs the trust file and nothing else.
- A machine takes an older version only on a person's word (decided by the owner): `GoingBack` in `libs/model/StepBack` decides it for every agent, and a new way to a version goes through it. A service or automation account never signs a `StepBack`.
- Machines prove themselves with a key of their own (`model/MachineKey`, server: `MachineRegister`, agent: `Enrollment`); who a machine is comes from the signature, never from the body.
  What the fleet may set on a machine is in `model/SettingsSchema` and nowhere else: a setting that can run code or name a program, path, host or source is `Protected`, and `locks`, trust and the server's address never get in. A new agent setting gets a line there or a reason not to.
- `agent::OwnParts` is the one table of Updraft's own programs that the agent keeps up to date (`docs/self-update.md`); a server set up in the console is `fleet_setup::OwnServer`'s. **The fleet server's tables only gain columns** (`tests/schema_lint.cmake`):
  a server that was put back has to work with the newer database. All versions come from `UPDRAFT_BUILD_VERSION`.
- `libs/settings`: what people see and change of a machine's settings, for the agent's window, the console and the old clients. What only the machine's own file has is in `LocalSettings`, never in `SettingsSchema`. A new setting needs an entry in one of the two, a name in `SettingWords`
  and its value in force (`SettingValues`; old clients: `legacy::OwnFile`); tests check. `OwnSettings::apply` is the only thing that changes a machine's file for a window: the window never writes it and never runs elevated, and no secret goes into a view, an argument, a log or the history.
- `system.*` (`docs/system-settings.md`) keeps the operating system as set: `SystemItems` reads and checks it, `SystemKeeper` (`libs/model`, for every agent) decides, one `SystemPart` for each kind of thing reads and changes it. **What the server may sign of it can only make a machine stricter**, and no longer asking for it loosens nothing (decided by the owner).
  The value from before is on the disk before anything changes, and only what was read back is in place.
- `fleet::Rights` is the one table of actions, their rights and who may hold them: a new command needs a line there. Tests make a fleet with `tests/support/TestFleet.h`; keys and certificates are never checked in.
- What a machine's system can't do is said by the machine (`fleet::Abilities`), never guessed from its platform: `agent::SystemLimits` and `MachineState::lacks`, old clients `legacy::Commands::abilities`. Console and server switch it off with the reason. **A new command that some system can't do gets a line there.** A switch of the owner's is no such limit, and unknown is never "can't".
- Alerts of the fleet server (`docs/alerts.md`): `AlertDesk` decides, `TrustWatch` finds machines without the newest trust file, `AlertSender` tells (`libs/mail`, `Webhook`), `fleet::AlertSettings` checks each field for server and console. A limit is a compliance rule, never a second language.
- **A permanent VM is never deleted** (`OwnedVm::permanent`, `docs/vms.md#permanent-vms`): `VmRefusals` refuses it, and for one that was taken over (`adopt`, Proxmox only, `vms.manage_others`) the agent's token has no right to. Whatever deletes a VM asks there first.
- **Build pools** (`docs/build-pool.md`): `libs/build_pool` decides what is next for each VM (`PoolPlan`: no network, no clock), writes it down first (`PoolRecord`) and gets runners (`RunnerSource`, `GitHubRunners`); `agent_work`'s `PoolKeeper` does it. VMs without a person exist inside an approved pool only (decided by the owner), and an automation account still may not use `vm`.
  The pool deletes nothing that isn't in its record, by number and UUID. GitHub's key is in the host's own file (`updraftd github-setup`) and goes to no server, log, command or build VM. What `proxmox-setup` changes on a server goes through `PveChanges`; `ProxmoxBuildNet` makes the network for builds.
- Self-service (`docs/self-service.md`): `agent::SelfService` answers whoever sits at the machine over `PortalEndpoint`. Who that is comes from `ipc::Peer`, never from the window, and what the agent does there with its own rights has a `Protected` setting.
  Administrator rights for a time go through `agent::AdminTerms` and nothing else: it writes the end down before it gives them.
- `libs/mcp` + `McpTools` in the fleet server (`docs/mcp.md`): the console API as tools for AI clients. **A new endpoint gets a line in `McpTools`, or one in `McpLeftOut` with the reason** (a test checks). Rights are decided by
  `accounts::EndpointTable` and `KeyScopes`, never by a tool; no tool may make a key, an account or a signature by a person's key.
  A program can also sign a person in on the server's own pages (`OAuthDoor`, `--mcp-sign-in`): it drives the sign-in of `AccountsApi` (`SignIns`), never a second one, and never gives `KeyScope::Run`. Those pages have no scripts, and `OAuthPages` escapes every text.
  What it wants done on machines is a `fleet::CommandDraft`: never a command, and whoever signs makes a new one from what they were shown.
- A key that nothing proves is granted only with its fingerprint typed as its owner reads it out (`certs::ReadOut`, asked for in `RootKeyForm` and by `updraftctl cert`): never show one that waits before that fits, not even its beginning.
  A root key kept on a computer goes after 30 days, but never the only copy (`KeyRing::savedRoot`, `copyRootTo`).
- `accounts::ServerWord`: what the console and `updraftctl` may believe of each answer of the fleet server, which can be stolen (`docs/stolen.md`). **A new endpoint says it in its line of `accounts::EndpointTable`** (it does not compile without): who checks its proof, or that it is only shown, and then what keeps
  a person from approving a lie in it. What is approved is what was on the screen: no `--yes` for the server's words, a machine's unvouched name is said (`JoinDesk::doubts`), and `tests/support/LyingServer.h` tries it.
- `libs/live` + `libs/live_server`: the one live channel for agents and console (`docs/live.md`). It carries hints, never data or commands, and every feature must
  work over a WebSocket, server-sent events and long polling: a new one gets a test on each.
  An old client's session has the same numbered messages whoever carries them: a way to carry them is a class on `legacy::Carrier` (`libs/legacy/src/link`), `DeskLink` takes the best that works at each turn, and a new way is a line there.
  **Connections stay open unless something in between can't** (decided by the owner), and a line without encryption of its own proves itself every 5 seconds (`LineProof`).
- `apps/*`: thin `main.cpp` + CMake per executable. The fleet server is `libs/fleet_server` on `libs/server_stores` (its tables and what reads them: no requests, no signatures), `updraftctl` is `libs/ctl`: static, headers beside the sources, for that one program and the tests.
- In `updraftctl` (`libs/ctl`) a verb of `fleet` that asks one server is a class on `FleetVerb` (`src/fleet`) and a line in `FleetCommand::verbs()`; what `push` sends for an action is a class on `PushAction` (`src/push`) and a line in `PushActions`; a verb of `cert` is one on `CertVerb` (`src/cert`), or on `TrustChange` when it changes the trust file.
  Whoever wants to ask the server uses `FleetApi`, never `FleetCommand`: nobody below knows the list.
- In the fleet server, `FleetServer` starts and stops the parts, `ServerStores` opens and closes the database with its stores, `RequestDoor` lets requests in, and one class for each area answers them: `MachineDoor` (`/v1/`), `MachinesApi`, `CommandsApi` (its `push` is the one way into the queue), `ResultsApi`, `SigningApi`, and
  for accounts `AccountsApi` (the one door: `admit` asks `EndpointTable` before anything runs) with `Callers` (who asks and what they may), `SignIns`, `OwnAccountApi`, `AccessKeysApi` and `AccountAdminApi`. What they answer with is in `Replies`.
  A store that has several jobs has an object for each: `MachineStore` (`MachineReports` takes in, `MachineRows` puts together, `RuleStore`), `CommandQueue` (`ResultStore`, `InstallLogs`). `AlertDesk` decides, with `ContactWatch`, `AlertWords` and `AlertTeller`; `Repository` has `ReleaseShelf` and `Uploads`.
- There is more than one agent: `updraftd` (`libs/agent`), and the clients for old systems on `libs/legacy`: `apps/updraft9x` (two programs: Windows 3.1 to Me, and NT 3.1 to 8.1),
  `apps/updraft-macos9` (System 6 to Mac OS 9, for 68K and PowerPC), `apps/updraft-macosx` and `apps/updraft-riscos` (RISC OS 5). **A change to one is ported to the others as far as they can take it**, in the same piece of work:
  put it in code they share (`libs/model`, `libs/legacy`) where that works, with a test in `tests/legacy`. Their windows have the same pages in the same order (`ui::AgentDesk`, `legacy::Contents`); a page with nothing to show stays and says why. What can't be ported (they have no
  sessions, and of the commands only those in `legacy::Commands::obey`) is said in `docs/old-systems.md` and to the user. A client that can't be built or tried here is named as such.
  Their engine is the interface `legacy::Engine`; `libs/legacy/src/engine` has one class for each part of the work (`ClientEngine` puts them together, `Common` is what they share). What only some systems have is a part of `Host` that is null elsewhere (`Screen`, `SystemAccess`, `Computer`, `SignerCheck`, `WebAccess`),
  and what each does in its own way is an interface with a class for each way (`OwnChange`: how a client replaces itself): never a yes/no question in the engine.
  They keep themselves up to date unasked (`OwnProduct`), so a release without one of the old systems' packages leaves those behind (`tools/release/approve.sh` stops).
  One that stays open checks when `legacy::Watch` says so (every hour, and when the fleet server it asks every 2 seconds has something): a new program gets its loop from there, and no timer of its own.
  A join code of an old system vouches for a server the trust file doesn't list (`Trust::vouchFor`): that it is the server, and nothing else.
  The setup script of a package is `Script`'s (`libs/legacy/src/setup`: sections, jumps, conditions); a command is a line in one `CommandGroup` (`setup/script`: flow, files, texts, registry, programs, system). They change files and registry only through `FileChanges` and `RegistryChanges`, which write the journal first.
  Their TLS, random numbers and signature checks (`libs/legacy/cross`, `legacy::RandomPool`) are for connections and vendors' installers only: never make a key with them. A computer's own key is worked out (`legacy::Membership`), and `check_no_keys.py` fails the build when a program could make one by chance.
- `tests/*`: one doctest suite per area (`tests/support/Test.h`), registered with `updraft_add_test()` in `tests/CMakeLists.txt` (`PARTS` splits a slow one, so that its cases run side by side),
  linking no Qt; suites for windows and Qt adapters live in `tests/gui` (`updraft_add_qt_test()`). Mutation-fuzz tests in
  `tests/fuzz` for every parser.

## Coding conventions
- The rules are in `docs/conventions.md`, and `cppherd` applies those marked *tool*. **After every change to C++, Objective-C or QML, before the build and the commit**: `cppherd fix .`, then `cppherd check .`, which must find nothing.
  Commit what `fix` changed along with your change. It moves types and helpers into files of their own and updates the CMake lists, so read `git diff --stat` afterwards.
- `.qmlformat.ini` says how QML is laid out (Qt's `qmlformat` 6.11, plus braces around every statement).
- `cppherd` is at `~/Documents/GitHub/cppherd/build/cppherd` (https://github.com/jonfast565/cppherd; its README says how to build it, with LLVM 23). Where it can't run, say so to the user instead of imitating it by hand.
- When it stops and says that a person has to decide, put the decision with its reason into `.cppherd.json`. A rule that does harm is changed in `cppherd`, with a test, never worked around here.
- A new class gets a comment above it that says what it is for: its first sentence becomes the description in the header's box. The box itself is `cppherd`'s to write.
- Everything that can be modelled is a class; use static members of the class that needs a helper, not free functions.
- Guard clauses, keep nesting to about two levels; small functions (15-20 lines); prefer a table of handlers to long if/else chains.
- Short explanatory comments, never change-log comments.
- Parsers validate everything and reject the whole input with a reason. Verify a signature over the raw bytes before parsing them.
- Unknown is never Pass: agents report facts, not verdicts.

## User interface rules
- **Nobody writes JSON or other structured text by hand.** Every structured input is a form with the right control per field; files are only
  imported and exported by the form. Scripts and compliance rules are languages and keep their editors.
- **What can be looked up is chosen, not typed.** Names the fleet, a machine or this computer already knows (accounts, services, packages, versions, tags, volumes, addresses) come from a list
  (`USelect`, `PickList`, or `SuggestField` where unknown ones must stay possible). Typing is for what only a person knows, and for machines that report nothing; the form then says so.
- **The approval key is transparent.** A stored key approves without a key field, a question about the key or a second step, the same in the console, the packager, the IDE and `updraftctl`. A key is asked for only when none is stored or the stored one can't be used,
  and the one that is chosen then is stored unless the person says no (`KeyEntry` with `KeyModel`, `ApprovalKey::find`). What is approved is still shown: a question about that is not a question about the key.
- **People approve or deny; they don't "sign"** (decided by the owner). In everything people read (windows, messages, `updraftctl`, guides) it is approve / deny, "who may approve", "approval key", never sign, signer, reject or decline: `tests/words_lint.py` checks it, and holds the few exceptions with their reasons.
  Names people type follow it, too (`fleet approve`, `--two-people`, `--approval-key`, `approver` in the server's config), and so do names in the code: `ApprovalKey`, `Approver`, `ApprovedBy`, `needsTwo`, `deny`; input that is no good is refused, not rejected.
  "Sign in" stays for logging in. "Signature" and "sign" stay for the bytes themselves (`Signatures`, `CommandSigner`, `Crypto::sign`), in server addresses, stored names, formats and guides about the cryptography,
  for a vendor's own code signature, for what a machine proves with its own key, and where a check of bytes failed ("the signature is wrong"): "not approved" would hide that something was changed.
- **Every field is checked as it is edited**, by the validator the parser uses, and shows its problem at the field, not on submit.
- Windows are Qt Quick, on the controls of `libs/quick_style`. No widgets (`tests/widget_lint.cmake`): only the tray menu and the system's file and colour dialogs.
  QML holds layout only: what may be done, why not, and every text that depends on something is a property of a C++ model, tested without a window.
- **Text from outside is never markup**: every text goes through `UText`, `USelectable` or `UNotes`. The QML engine (`quick_style::Engine`) loads only what is
  compiled in. `tests/qml_lint.cmake` checks both, and that `qmllint` has no warning. No `QtQuick.Controls`: installed apps carry no QML folders.
- Text has one of five sizes, each with its job: `Theme.display`, `title`, `body`, `small`, `fine` (`quick_style/Theme.h`). Only a title is bold, whatever else stands out is semi-bold, and **no heading is smaller than the rows or text under it**. `tests/qml_lint.cmake` checks it.
- Windows must work without a GPU (Qt's software renderer): no effect carries meaning. A desktop app's `main()` starts with `quick_style::Graphics`.
- The name over a list or a page is a `UHeader`. A message is a `UBanner` where it belongs to a page, else a `UToast`: framed, floating at the top right, above every row of buttons. Good news goes by itself, a problem stays.
- Lines: each part ends with one, none begins with one, and it goes from edge to edge.
- One main action per view. What cannot be undone asks first, names its verb on the button, and has Cancel as default.
- Every list has four states: loading, empty, no match, failed.
- **One display for one machine and for many** (decided by the owner): what shows something of machines is one view on one model, grouped by machine, and where only some of them matter it is the same view limited to those.
  Never a second display for a single machine, or for "many". What happens at the same time is shown at the same time, with a bar for each and one for the machine.
- Nothing wide or lossy on one click: no target is preselected, and an action says how many machines it reaches.
- A disabled control says why beside it. A label ends in "…" exactly when a click asks something first. State is never colour alone.

## Privacy and security rules
- Reports are privacy-preserving by default (hashed machine id; no host/user names, IPs, paths). New data is opt-in per agent
  config (`report.telemetry`, `report.identify`, `report.commands`, `report.software`, `report.requests`) and documented in `docs/reports.md`.
  `report.identify` is on from the start for a machine that joins a fleet (decided by the owner, so that the console shows names); the machine's owner can switch it off.
  `report.details` (serial number, addresses, who is signed in: `ComputerDetails`) follows `report.identify` unless it is set itself.
  One exception, decided by the owner: `trust` (which root and which trust file a machine has) goes with `report.state`, because a revoked account is gone only once every machine has the new file.
  Another, decided by the owner: while `system.apply` isn't `off` (a person signs that), names, states and reasons of what is kept go along (`SystemReport`), never values, paths or texts.
  Also sent without a switch by a machine that joined a fleet: `settings_seen` (numbers of its settings, its locks, names of what it can't use), because the console would otherwise show settings that are not in force; and `lacks` (`fleet::Abilities`): which actions its system can't do, so that nobody is offered them.
- Commands are signed locally with a person's own key, and for them the fleet server is an untrusted relay; agents verify signature, account and right,
  expiry, strictly increasing serial (per account) and target. A fast push never outlives the signed policy.
- A fleet server may have a service account (`ServerApprover`): it signs `policy`, `settings` and `software` and nothing else but its own address for whoever looks for the server (`ServerApprover::sayWhere`, `DocumentKind::Address`; decided by the owner), only what it made itself from requested changes, and only for an admin
  signed in with an account of their own (`accounts::Access::Approving`), never for a token without a session. One exception, decided by the owner: an access key an admin ticked `approve` for (off by default). A new endpoint that leads to a signature uses that access. Never widen a service account's rights in `fleet::Rights`. A new kind of account, or a new exception to who may approve, is the owner's decision.
  Whatever makes the server sign, or lets somebody else do that, needs a second factor shown in the last 15 minutes (decided by the owner): `Callers::unsure`, for sessions of every kind; a company's provider can answer for it.
  The clients ask for the code in place and send the same request again (`QtFleetClient::setConfirm`, `updraftctl`). For everything else a second factor is recommended, and required only where the owner of a server switches that on for a role.
- A machine's name is the server's word until a person vouched for it (`certs::MachineVouch`, `EnrolledMachine::called`, `MachineName`). Whatever lets a person act on one machine they chose by its name asks when it isn't.
- Commands without a person come from an account of the kind `Automation` only (decided by the owner; `docs/central-control.md#automation`): named machines, at most 50 over all such accounts (`Account::kMaxAutomated`), the actions marked for it in `fleet::Rights` and `Right::automatic`, 30 days, never one of two people, and only where
  the machine's owner turned on `automation.enabled`. It is not a person: whoever asks "service, else person" gets it wrong. Never add an action that shows or steers a screen, changes accounts, or makes and boots computers. `file-job` is in one folder only, named by the owner (`automation.build_folder`, `fleet::BuildFolder`), send and get and nothing else.
  On the server `AutomationApprover` signs them, for access keys an admin ticked `run` for and nothing else (`Access::Automatic`: no session). Such a key works outside of `/mcp` only at `KeyScopes::forBuildSteps`, for `updraftctl fleet push --automatic` (`AutomaticPush`). Its key (`OwnKey`) is apart from the `ServerApprover`'s, and Stop takes back what no machine has fetched.
- Software gets onto machines by a **grant** a person signed (`Catalog`, right `grant`), never by a service account: vendors' installers with their hosts and licences, and system packages. A machine's owner has the switches
  (`external_installers.enabled`, `os_packages.*`, `portal.enabled`) and can lock them. One exception, decided by the owner: `external_installers.without_grant` (off, protected) lets vendors' installers of a machine's own `products` do without a grant. Never relax a gate because a manifest or the catalogue asks, and never install what nobody chose or signed (`docs/software-portal.md`).
  What a machine offers, and why not, is decided in `SoftwareOffer` (`libs/model`), for the agent and the old clients.
- A value of a machine category is the tag `<category>.<value>`. It decides which settings and software a machine gets, so it changes only through `MachineSorting` (`Access::Approving`): every other way to set tags refuses it.
  The console reads and changes the catalogue only through `fleet_ui::CatalogStore`.
- Assigned software (`Assignments` on the server, `AssignedSoftware` in `libs/model`) is a part of a machine's signed settings, never a command. It names only granted packages. Unknown neither installs nor releases, many new matches wait for a person,
  and tags or smart groups a standing assignment goes by change only with `Access::Approving`. `fleet::MachineSelector` is the one way to say "these machines".
- Never commit keys, tokens or `.vm/` material. `.gitignore` covers `*.key`, `*.pem`, `.env`, `*.sqlite`.

## Build and test
```
cmake --preset mac-debug && cmake --build --preset mac-debug
ctest --preset mac-debug -E native        # about 2 minutes; the native suite is opt-in
QT_QPA_PLATFORM=offscreen UPDRAFT_SCREENSHOTS=/tmp/shots build/mac-debug/tests/tst_fleet_ui   # the agent's window: tst_ui, tst_agent_looks
```
- Always run commands from the repository root with absolute paths; `build/` is ignored.
- **No explainer text on the screen** (decided by the owner): a label, a value, a reason, a problem, a question, no sentence that tells how something works. Such a text goes, or stands behind the button beside what it explains (`info` of `FormField`, `UCheck`, `USwitch`, `USheet`; else `UInfo`).
  A bubble describes: what the thing does, what each choice leads to, its limits, an example. One that only says what the label says is removed. `hint` is for what a field stands at or the form it has to have. No marketing copy. Warnings before a dangerous step stay visible, in a few words.
- GUI changes: look at the screenshots in light and dark mode, and keep accessible names on every control
  (`tst_fleet_ui` fails on an unnamed control and on tone colours below 3:1 contrast).
- The icon (`Updraft.icns`) is rendered at build time by `updraft-icongen` from the brand mark in `libs/ui_style`.

## Finishing work
- Never consult the advisor tool.
- Finished work is merged to `main` and pushed to `origin`, without asking again: commit on the branch, merge `origin/main` into it, run the build and the tests on the result, then `git push origin <branch>:main`.
  Never force-push. A failing test that the change caused is fixed first; one that it did not cause is named to the user.
- Another session may have uncommitted work in the main checkout: leave its files, its branch and its stash alone, and say that local `main` has to be brought up to date there.

## Versions
- One version for everything, in `cmake/UpdraftVersion.cmake` (`base::BuildVersion`, `Theme.version`). Whoever merges a line of features to `main` raises the minor there and in `vcpkg.json`, fixes alone raise the patch (`docs/versions.md`).
  A new program calls `updraft_program_version()`, takes `--version` and gets a place in the test `programs_say_version`.

## Docs
`README.md` stays short (150 lines) and links every guide in `docs/`; `tests/docs_lint.py` checks that, and that links lead somewhere. A fact stands in one guide.
- A new agent setting gets a line in `docs/agent-settings.md` (a test checks), what a machine sends a section in `docs/reports.md`, a command one in `docs/commands.md`, a server option one in `docs/fleet-server.md`.
  What works on which system is in `docs/platforms.md`: a new feature, a new system, or one that was tried now changes its cell there, in the same piece of work.
- `docs/architecture.md` is the map of the libraries. What nobody tried is a line in `docs/not-tried.md` or in its guide; what was thought of and not built, one in `docs/ideas.md`. A plan that is built is deleted.
