# Updraft security audit (2026-12-16)

## Scope and method

The audit covered:
- the agent daemon (`updraftd`) and the self-update helper (`updraft-swap`);
- the IPC layer, networking and state database;
- the installer runtime (UDS ops), the package, delta and SFX formats;
- `updraft-setup` and the publisher CLI.

Two read-only reviews were run, one for the installer and packages and one for the agent, IPC, network and publisher. I then confirmed every finding below against the code before rating it. The severities here are my own and do not copy the reviewers' labels.

Threat model:
- **Local users without privileges.** They can use the IPC socket and can write temporary and other user-writable directories.
- **Values the user enters.** Custom-page answers, `--set` and `/PAGE.` arguments reach script variables.
- **A network attacker or a compromised GitHub repository.** Neither holds the publisher's Ed25519 key.

The agent and the installer often run as root or SYSTEM.

What was tested: every fix with a test below has a regression test that passes on macOS (`ctest`, 26 suites). Code that runs only on Windows or Linux is marked *untested* because it has never been compiled here.

## Fixed

| # | Severity | Finding | Fix (file:line) | Regression test |
|---|----------|---------|-----------------|-----------------|
| 1 | High | **Package swapped after its hash was checked.** <br>• The agent verified the cached `.upkg` and then installed from the same path. `SetupSession::load` and the swap helper re-read that path without checking it again. <br>• The elevated `updraft-setup` child re-read a `--package` path that the user controls. <br>• Anyone able to write the cache (on Windows, ProgramData by default) or the `--package` file could have a different package installed as root. | • Setup now copies the package (embedded or `--package`) into its private 0700 work directory, hashes that copy, and reads only the copy (`libs/setup/src/SetupSession.cpp:77`). <br>• The new `--sha256` option, `SetupOptions::expectedSha256`, pins the hash. <br>• The agent passes the signed manifest's hash (`libs/agent/src/AgentEngine.cpp:743`), and so does the swap plan (`SwapPlan::sha256`). <br>• The elevated parent passes the hash it saw, and the child checks its own copy against it (`libs/setup/src/Elevation.cpp:33`). | `tst_setup::packageHashIsCheckedOnAPrivateCopy`, `tst_swap::packageReplacedAfterPlanningIsRefused` |
| 2 | High on Windows, Medium on POSIX | **The state and swap directories were trusted without any check.** <br>• On restart the agent ran `<state>/swap/updraft-swap` and followed `plan.json`, which names commands to run as root. <br>• The helper accepted any `confirmed` file. <br>• The state directory, package cache and `.part` files were created with whatever permissions the umask gave; on Windows they inherit ProgramData's "Users may create". | • New `isTrustedPath` and `makePrivateDir` (`libs/base/src/TrustedPath.cpp:24`). A trusted path exists, is not a link, is owned by this user or root, and nobody else can write it. On Windows the check covers the owner and DACL, and the fix sets a protected DACL (*untested*). <br>• The agent makes the state directory private on start and refuses an unsafe one (`AgentEngine.cpp:145`). <br>• The swap directory is created with mode 0700. <br>• The agent runs no helper and reads no plan that fails the check (`AgentEngine.cpp:233`). <br>• The helper refuses an untrusted directory, plan or state file and writes nothing into it (`libs/swap/src/Swap.cpp:275`). It only accepts a trusted `confirmed` file. | `tst_agent::privilegedPathsMustBeOursAlone`, `tst_swap::untrustedSwapDirectoryIsNotFollowed` |
| 3 | Medium | **Any IPC peer could call any method.** That includes `install`, `rollback`, `setChannel`, `pause` and `cancel`, so a peer could force a signed but vulnerable older version and pause the agent there. In practice, on POSIX the system socket is reachable only by root's group (see O9). | • `ipc::peerOf` reads the peer's identity from the OS: `getpeereid` on macOS, `SO_PEERCRED` on Linux (*untested*), and the client token on Windows (*untested*) (`libs/ipc/src/Ipc.cpp:50`). <br>• `AgentService::authorize` keeps `status`, `listProducts`, `history`, `jobs` (read-only: recent jobs with timing) and `checkNow` open. Everything else needs root or Administrators, or the agent's own user (`libs/agent/src/AgentService.cpp:17`). | `tst_agent::ipcChangesNeedAPrivilegedPeer` |
| 4 | Medium | **A manual install or rollback could pick a recalled version**, and `rollback` accepted a version newer than the installed one. | • `install` and `rollback` refuse versions recalled by the stored, signature-checked policy. <br>• A `rollback` that names a version must go to an older one. A bare `rollback` still undoes the last change (`AgentEngine.cpp:547`). | `tst_agent::manualInstallOfARecalledVersionIsRefused` |
| 5 | Medium | **Line breaks in generated files.** <br>• A user value reaching `ServiceInstall`, `ScheduledTask`, `CreateShortcut` or `RegisterFileAssoc` could add `ExecStartPre=` to a root systemd unit or extra keys to a `.desktop` entry. <br>• The `.command` shortcut put arguments into `sh` without quoting. <br>• Name and time regexes ending in `$` accepted a trailing `\n`. | • Control characters are refused (`libs/uds_runtime/src/OpsPlatform.cpp:149, 198, 329, 672`). <br>• Each word is quoted for its target format with `systemdArg`, `systemdText`, `desktopExecArg` and `shellArg` (`libs/uds_runtime/src/SystemRules.cpp:17`). <br>• The runtime regexes use `anchoredPattern`. | `tst_uds_platform::userValuesCannotInjectIntoGeneratedFiles` |
| 6 | Medium | **Elevated relaunch damaged the arguments.** <br>• `--elevated` was appended after `/D=`, which takes the rest of the command line, so the child installed into `"<dir> --elevated"` and was never marked as elevated. <br>• On Windows the arguments were joined with spaces and no quoting. | • `elevatedArguments` puts `--elevated` and `--sha256` first. <br>• `windowsCommandLine` follows the `CommandLineToArgvW` rules (`Elevation.cpp:47`). The `ShellExecute` call itself is *untested*. | `tst_setup::elevatedRelaunchKeepsArgumentsIntact` |
| 7 | Low | **User answers were treated as script text**, so a `$` typed into a field referenced other variables or failed the install. | An answer that still equals the script's default expands as before. Any other answer has `$` escaped (`SetupSession.cpp:229`). | `tst_setup_wizard::validateFunctionsAndPageAnswers` (case v5b) |
| 8 | Low | **The daemon read any config file**, even one another user could write. The config supplies `health_check`, the restart commands and the publisher key. | `updraftd` refuses a config that fails `isTrustedPath` (`apps/updraftd/main.cpp:65`). | Covered by the `isTrustedPath` test; the daemon check is not run by a test. |
| 9 | Low | **Cache pruning for product `app` deleted `app-helper-*.upkg`**, removing another product's offline-rollback package. | Only exact `<product>-<semver>-<platform>.upkg` names are pruned (`AgentEngine.cpp:905`). | `tst_agent::cachePruningLeavesOtherProductsAlone` |
| 10 | Low | **SFX trailer sizes of 2^63 or more became negative** when compared. | Unsigned comparison (`libs/package/src/Sfx.cpp:78`). | `tst_setup::installerTrailerWithAHugeSizeIsRejected` |
| 11 | Low | **The installation record and delta output followed a planted link.** `writeAtomic` opened `<record>.tmp` with a plain `WriteOnly`; the delta output did the same with `.part`. | Remove the file, then open it `NewOnly` (O_EXCL) (`SetupSession.cpp:61`, `libs/package/src/Delta.cpp:147`). The broader symlink race is still open (O3). | none (needs a race) |
| 12 | Low | **The delta's `targetSize` was unbounded.** It decides how much is written before the final hash check. | Capped at 9 GiB (`Delta.cpp:58`). `windowLog` (at most 30) stays: the agent checks the delta's own hash from the signed manifest before parsing it, so its header is authenticated. | existing delta fuzz tests |
| 13 | Info | **The umask depended on how the daemon was started.** `--daemonize` set 027, which made software the agent installed unreadable to other users; the service-manager default was unspecified. | `umask(022)` set explicitly. The units now carry `UMask=0022` (systemd) and `Umask` 18 (launchd). The agent's state is kept private by its 0700 directory, not by the umask. | `tst_agent::serviceUnitsLetTheHelperOutliveTheAgent` |
| 14 | Low | **Custom-page answers passed patterns with a trailing line break.** The `^(?:pattern)$` wrapper matched `"80\n"` against `[0-9]+`, and a newline is reachable through `/PAGE.` and `--set`. | Patterns are matched with `QRegularExpression::anchoredPattern`, and answers containing control characters are refused (`libs/uds_lang/src/Program.cpp`, `validateField`). | `tst_setup_wizard::validateFunctionsAndPageAnswers` (cases v5c, v5d) |
| 15 | High | **Standalone `updraft-setup` checked no signature** (was O1). Packages given with `--package` or embedded in an installer were trusted as given. | • New `updraftctl sign-package` writes `FILE.upkg.sig`: an Ed25519 signature over `{"type":"updraft-package","sha256","size"}` (`libs/package/src/PackageSignature.cpp`). <br>• `updraftctl sfx` embeds it in a new `UDSFX002` trailer. <br>• Setup verifies it on the private copy **before** extracting anything. <br>• The trust anchor is a key built in with CMake `UPDRAFT_SETUP_PUBLIC_KEY`. Such an installer refuses unsigned packages, stripped (`UDSFX001`) installers and any other `--public-key`. Without a built-in key, `--public-key` turns the check on. <br>• The agent and `updraft-swap` vouch instead with the hash from the signed manifest, through `SetupOptions::trustedSha256`, which has no command-line option; `--sha256` does not count. <br>• With no key at all, the package is **not** checked, and silent runs print a warning. | `tst_setup_key` (a setup library built with a test key), `tst_setup::signedPackagesWithAPublicKey`, `smoke_updraftctl` |
| 16 | High (Windows) | **The installer trusted a `ProgramData\Updraft` folder or `agent.json` that another user had created first** (was O2). | • The installer now runs `updraftd prepare-state` before the service is installed (`installer/updraft.uds.in`, `libs/agent/src/StatePrep.cpp`). <br>• A folder that is a link or owned by someone else is moved aside and created anew. <br>• A folder we own is restricted: mode 0700 on POSIX, a protected DACL for SYSTEM, Administrators and the installing user on Windows. Every entry in it that fails `isTrustedPath` is moved to a quarantine folder beside it. <br>• An untrusted config is moved aside and recreated from the sample. A trusted config is kept. Nothing is deleted. <br>• The Windows ACL code has **never been compiled**; the same logic is tested on POSIX through the real `updraftd`. | `tst_installer::foreignStateDirectoryAndConfigAreNotTrusted`, `tst_agent::stateDirectoryIsLockedDownBeforeFirstStart` |
| 17 | Medium | **`downgrade_allowed` defaulted to true** (was O4). | • The parser, `ManifestBuilder` and `updraftctl release` now default to false. Publishers opt in with `--allow-downgrade`; `--no-downgrade` is still accepted. <br>• The flag only gates **manual** downgrades. Downgrades the signed policy decides (recall → `previous`, pins) and the automatic rollback after a failed health check are unaffected (`AgentEngine.cpp`, `phaseResolve`). | `tst_agent::manualDowngradeNeedsThePublishersConsent`, `tst_manifest::downgradesAreOptIn`; the recall tests pass unchanged |

Behaviour changes that may affect existing setups:
- `updraftd` refuses a config or state directory that other users can write, or that is a link. An existing state directory it owns is tightened to 0700.
- An installer built with `UPDRAFT_SETUP_PUBLIC_KEY` refuses unsigned packages, so sign them with `updraftctl sign-package` before `updraftctl sfx`.
- Manual downgrades (`install` of an older version, `rollback V`) need releases published with `--allow-downgrade`. Recalls do not.
  **Relaxed since the audit (fix 17):** undoing a recent update needs no consent. This means going back to exactly the
  version installed before the current one, within `undo_window_hours` (default 72, 0 = off) of the current
  version's install, unless that release says `--no-undo` (unknown counts as no), and never to a recalled version.
  Only callers that may roll back at all can use it. It cannot be chained. The release consent still guards every
  other manual downgrade. Tests: `tst_agent::undo*`.
- The Windows installer may move an existing `ProgramData\Updraft` folder, or files in it, aside into `Updraft.quarantine-<time>` / `*.untrusted-<time>`.
- Over IPC, a caller who is not an administrator and not the agent's own user can only read status and request a check.
- A `$` in an answer the user typed is now literal. The wizard shows field defaults raw, so a user who edits a default such as `$INSTDIR/data` gets the literal `$INSTDIR`.
- `--daemonize` uses umask 022 instead of 027.

## Open: decisions or platforms this machine cannot test

| # | Severity | Finding | Recommended fix |
|---|----------|---------|-----------------|
| O3 | Medium | **Root writing into directories a user can write.** <br>• `QSaveFile` and `setPermissions` follow symlinks (confirmed in `qsavefile.cpp:194`), and parent directories are not checked. <br>• The uninstall record (`.updraft/program.udsc`, `install-log.json`) is trusted, and `replayFile` deletes any absolute target. <br>• The precondition is an INSTDIR that a user can write, and that user already controls the binaries an administrator runs from it. | Rework file operations on `openat`/`O_NOFOLLOW`/`fchmod` from a validated directory fd. Keep install records in the private state directory, or HMAC them. Limit replay to INSTDIR plus logged system paths. |
| O5 | Low | **`Exec`/`ExecWait`/`ExecCapture` split the interpolated string with `QProcess::splitCommand`** (`libs/uds_runtime/src/OpsProc.cpp:16`). There is no shell, but a user value containing quotes or spaces can add arguments. On Windows a `.bat`/`.cmd` target is parsed again by cmd.exe. | Add an argv-list form of `Exec`, or turn each interpolated value into exactly one argument. |
| O6 | Low | **Windows tools are started by bare name** (`sc.exe`, `netsh`, `schtasks`; for example `libs/uds_runtime/src/Platform.cpp:45`). | Use absolute `%SystemRoot%\System32` paths. |
| O7 | Low | **The policy has no expiry**, and a fresh machine accepts any old signed `channels.json` (`libs/state/src/StateDb.cpp:165`). | Add a signed `expires` field, and ship a minimum serial with the config. |
| O8 | Low | **Publisher token handling.** <br>• The token is sent to `uploads.github.com` whatever `apiBase` is, and only host and port are compared (`libs/publish/src/GitHubPublisher.cpp:32-34`). <br>• `--token` is visible in `ps` (`apps/updraftctl/Publish.cpp:68`). <br>• `github_token` is kept as plain text in `agent.json`. | Require https, and send to the uploads host only when `apiBase` is api.github.com. Drop `--token`, or read it from stdin. Restrict who can read the config. |
| O9 | Info | **There is no dedicated "updraft" group** (two code comments claiming one were corrected). The system socket is open only to the daemon's primary group, so ordinary users cannot use a system agent's tray or `updraftctl`. That limits the exposure in fix 3 today. | Add an `ipc_group` config option with `fchown` after `listen()`. The authorization from fix 3 stays in force. |
| O10 | Info | **IPC broadcasts queue without limit for slow readers**, and connections are not capped. Each request line is capped at 1 MiB. | Drop or disconnect a client whose write buffer passes a limit, and cap connections. |
| O11 | Info | **Secret keys are not wiped from memory.** One key signs both policies and manifests, and documents have no `type` field. Today their required fields do not overlap. | `sodium_memzero`, and a signed `type` field. |
| O12 | Info | **`Delete`, `RMDir` and `Rename` accept absolute paths derived from user values.** `isDangerousRoot` refuses only `/`, `$HOME` and one-level paths. | Limit the destructive ops to INSTDIR and the script's declared system locations. |
| O13 | Info (functional) | **Op flags (`/args`, `/desc`, `/workdir`, ...) are never `$`-expanded** (`libs/uds_runtime/src/Machine.h:179`). A `$VAR` in a flag stays literal. | Document it, or expand flags. **Do not expand them without fix 5's quoting**, because that would let user values into `/args`. |

## Fleet console: signed commands and telemetry (design review, not an audit of the code)
- **Trust boundary.** The fleet server is an untrusted relay. Commands are Ed25519-signed by the publisher on the operator's own machine, the way `updraftctl` signs policies. The server holds no key, so a compromised server can drop, delay or reorder commands but cannot forge one.
- **What an agent checks, in order:** envelope size, the signature over the exact payload bytes (base64 carries them unchanged, nothing is re-serialized), then parsing, expiry, issue time (at most 5 minutes in the future), a strictly increasing serial and the target (machine id or host group). The serial is stored before the command runs, so a crash cannot replay it.
- **Blast radius.** A command only calls the engine's public operations (`checkNow`, pause/resume, `install`, `rollback`), so signed manifests, the recall list, downgrade rules, health checks and automatic rollback still apply. A fast push does not outlive the signed policy: the next check returns the machine to the policy's target. Durable changes go through `policy promote/rollout`.
- **Off by default.** `report.commands`, `report.telemetry` and `report.identify` are all false unless set. Telemetry facts are scalars only (no paths, users, addresses). The host name and label are sent only with `identify`.
- **Open points.** The signing key is a file today; a Keychain-backed key is planned. A leaked publisher key is a fleet-wide remote-install capability, as it already is for policies: keep it offline, and rotate by shipping a new `public_key`. Command `expires` should stay short (default in the console: 1 hour). The server's admin and report tokens are bearer secrets over HTTP unless `--tls` is used.

## Scripts and install logs (design review, not an audit of the code)
- **Widened trust.** `run-script` lets a signed command run arbitrary code as the agent's user. The body is inside the signed payload, so
  the relay cannot alter it, but a leaked publisher key becomes remote code execution on every machine that enabled scripts.
- **Gates (fail closed).** `scripts.enabled` is false by default and each interpreter must be listed; signature, expiry, serial and target
  are checked as for any command. Payloads are 64 KiB at most for run-script and stay at 8 KiB for the other actions.
- **Execution.** No shell around the interpreter (`bash --noprofile --norc`, `zsh -f`, `python3 -I`, PowerShell `-NoProfile`), the
  interpreter is found on a fixed PATH, scrubbed environment, a private 0700 folder removed afterwards, a time limit, one script at a time.
- **Data leaving the machine.** Script output and (with `report.install_logs`, off by default) install logs go to the server as plain
  text and may contain paths, host names or anything a script prints. Both are capped (`scripts.max_output_kib`, default 1 MiB; the
  server keeps 4 MiB per command and machine). The console shows output as plain text, never as markup.
- **Open points.** The server stores output unencrypted and does not age it out yet. A script runs as the agent's user (root for a
  system agent): scripts that need fewer rights must drop them themselves.

## Downloads (design review, not an audit of the code)
- **What a key can do.** A signed fetch names a file, an address, a SHA-256 and a size. A leaked publisher key can fill the downloads
  folder of machines that turned downloads on, from the hosts their owners listed, up to `max_gib` per file and leaving 1 GiB free.
  It cannot choose a folder (the name is a bare file name: no separators, no leading dot), skip the hash, or replace a different file
  that is already there.
- **Gates (fail closed).** `downloads.enabled` is false by default. The first host and every redirect hop must be on `downloads.hosts`;
  an empty list allows nothing (the download manager alone would read it as any host). https only, or plain http to the machine itself.
- **Transfer.** A download manager of its own, with no request factory: the update source's `Authorization` never reaches a fetch host,
  also when a fetch resumes after a restart. A wrong hash or size fails at once (no five retries of a large image) and removes the
  partial file; the file takes its name only after it matches.
- **Open points.** Downloaded files are not aged out; the owner manages the folder. A script that uses one should check it is the
  file it expects (the agent checked it when it arrived).

## Network boot (design review, not an audit of the code)
- **A new boundary.** An agent with `netboot` on is the DHCP server of a network: a mistake there takes addresses from
  every machine on it. Everything about the network belongs to the owner's config: the interface, the address, the range,
  the router, DNS and the iPXE binaries. None of it comes from a command. The agent refuses to start when the interface
  does not carry the address, when the range leaves the subnet or includes the address, and, for dnsmasq, in user scope.
  dnsmasq is bound to that interface only (`bind-interfaces`), serves no DNS (`port=0`), reads only the agent's config
  (`--conf-file`) and must pass `dnsmasq --test` first.
- **What a key can do.** A signed netboot names MACs, host names, files already in the downloads folder (pinned by
  SHA-256) and the answer files. A leaked publisher key can reinstall the listed MACs on the owner's lab network with
  answer files of its choosing, which is root on those machines, until the command expires. It cannot pick files outside
  the downloads folder or ones that do not match their hash, change the network, or reach machines on other networks.
  The kernel command line is restricted to plain text without `" ' $ ; | & #` or backslashes, so it cannot add iPXE
  commands.
- **One shot, fail closed.** Unlisted MACs, machines whose installer called back, and every machine after the command
  expires get a local-disk boot script. Until the files are checked, the profile's machines boot locally too. Only the
  installer's call to the profile's done address counts as done, so a machine that never calls back makes the command
  fail with `timeout`, never pass.
- **In the clear on the lab network.** Answer files (password hashes, SSH keys), the done addresses (128 random bits per
  profile and command) and the boot files are served over plain HTTP to anyone on the lab network, as PXE requires. Put
  secrets that matter in a later run-script, not in the answer file. The HTTP server is bound to the lab address, serves
  only the files the profiles and iPXE pins name, and answers 404 to everything else.
- **Privacy.** The command's output names host names. MACs and leased addresses are added only with `report_clients`.
- **dnsmasq's files.** dnsmasq drops root to `nobody` and then reads its hosts file and TFTP files, so they live in a
  world-readable `work_dir` beside the private state folder, not in it. They hold only MACs, host names, the iPXE
  binaries and dnsmasq's config. Answer files are never written there.
- **Open points.** dnsmasq's DHCP log is read only for leases, and its other lines are not reported. The QEMU checks
  covered BIOS (SeaBIOS's iPXE) and UEFI (OVMF with iPXE's `ipxe.efi`). A real bridge with dnsmasq as root was not run.

## Windows network installs (design review, not an audit of the code)
- **The share's account is in the clear.** WinPE needs the SMB share's user name and password, so they are written into
  `updraft.cmd`, which is served over plain HTTP under the profile's random token, like the answer files. The owner's
  config is the only place they come from, and they must be plain words (no spaces, quotes or `%^&|<>!`), because they go
  into a batch file. Use a read-only account that opens only that share. They are never put in the answer file, which
  Setup copies to `C:\Windows\Panther` on the installed system.
- **What a key can do.** The same as any netboot: reinstall the listed MACs with an answer file of its choosing, which is
  administrator on those machines. Driver names are checked (`.inf`, `.sys`, `.cat`, `.dll`, `.exe`, no paths, at most 64)
  and pinned like every other file, so a command cannot add batch commands through them. A driver `.exe` is copied, not
  run, by `updraft.cmd`; `drvload` loads the `.inf`.
- **Lab VMs skip Windows 11's hardware checks.** For a profile that names a hypervisor, Setup's `LabConfig` keys bypass
  the TPM, Secure Boot, RAM, storage and CPU checks, and Fusion VMs are made with Secure Boot off, because iPXE and wimboot
  are not signed and neither hypervisor can add a virtual TPM from a script. A profile for a physical machine gets no
  bypass. The docs say these systems are for labs only.
- **The lab administrator.** The starter answer file makes a local administrator whose password is in the answer file in
  the clear, and logs it on once to run the first-logon commands. Change it, or remove the account, after enrolment.
- **The agent on Windows.** `prepare-state` locks `%ProgramData%\Updraft` down to SYSTEM and Administrators before the
  config is written, and the `UpdraftAgent` service runs as LocalSystem. Its HTTPS trusts the Windows certificate store,
  and Schannel checks revocation best effort: a certificate that is revoked is refused, but one whose CA publishes no
  revocation list (lab and private CAs) is accepted, where Schannel would otherwise refuse every connection.
- **winget agreements.** A winget install accepts the package's and the source's agreements, because it runs unattended,
  and installs machine-wide (`--scope machine`), because the agent runs as SYSTEM.
  The owner's `os_packages.allow` is that consent; with `"*"` it covers any package in winget's sources.
- **Private files and folders on Windows, now compiled and tested on Windows arm64.**
  - `TrustedPath::restrictToOwner` gives a protected ACL with only SYSTEM, Administrators and the current user, and
    `TrustedPath::isPrivate` checks for exactly that. They back `Fs::Access::Private`, `ScratchDir` and
    `makePrivateDir` (`tst_base_fstime` checks them on Windows).
  - The agent's IPC pipe has the same protected ACL, with Authenticated Users added read/write only for the group
    socket (`tst_ipc_server`).
- **The self-update helper's folder on Windows.** The MSVC runtime DLLs are copied beside the helper in the private
  swap folder, and a DLL there would be loaded by it. So each one must pass the same trust check as the helper itself
  before the helper runs (`SelfUpdate::trusted`).
- **Payload paths on Windows.** An `/installer` path with a drive (`c:/x`) is refused as outside the payload. Joined
  onto the payload folder, it would have replaced the folder and named a file on the build machine.
- **Open points.** Windows 11 24H2 arm64 was installed end to end on UTM and Fusion. Physical machines, amd64, Secure
  Boot on and activation were not.

## OS packages (design review, not an audit of the code)
- **What a key can do.** A leaked publisher key can install, upgrade or downgrade, as root, only the packages the owner's
  `os_packages.allow` names. With `"*"` that is anything in the machine's repositories. Removing needs the owner's
  `remove: true`. It cannot add repositories or keys, or name a file: names and versions are plain words (no leading `-`,
  no trailing `-`, which apt would read as "remove"). Each is a separate argument, never run through a shell, from `/`
  as the working folder.
- **Planted tools.** apt, dnf, yum, zypper, rpm and dpkg are taken only from the root-owned system folders, which are
  also their whole `PATH`. Homebrew's prefixes, which their owner can write to, are used only for brew, and brew never
  runs as root.
- **Facts, not verdicts.** A result is what the package manager says is installed afterwards. A failed health check on a
  package product goes back, and a version gone from the repositories is reported as `rollback-unavailable`.
- **Open points.** winget is written but not verified. `package.<name>.version` is collected on the engine's thread
  with one query per allowed package at each telemetry report.

## Virtual machines (design review, not an audit of the code)
- **A new boundary.** An agent with `vms` on drives hypervisors as its user: it can make VMs, which use CPU, memory and
  disk, and start network-booted installs. Everything it may use is the owner's: the hypervisors, templates, networks
  (owner names mapped to Fusion and UTM networks) and limits (number of VMs, memory, disk, CPUs). The system agent refuses
  (`needs-user`).
- **What a key can do.** A leaked key can create VMs within those limits, on those networks, from those templates, and
  start, stop or delete only VMs this agent created. They are recorded by `.vmx` path or UTM id, never matched by name
  against VMs the owner made.
- **No injection.** Fusion's tools get every value as a separate argument. UTM's AppleScripts are fixed text, and every
  value reaches them through `on run argv`. Names, MACs and sizes are checked by the parser before any of it runs.
- **UTM's Automation permission** is the owner's to give, in macOS's own prompt. A refusal is reported as `automation`.
- **In the clear on the lab network.** The agent config that netboot serves to a new machine (`agent.json`, with the
  report token) goes over plain HTTP like the answer files, under the profile's random token. Use a report token that
  is only for lab machines.
- **Open points.** A clone of a VM that already ran the agent keeps its machine id; the docs say to install the agent on
  first boot instead.

## Vendor installers (design review, not an audit of the code)
- **Widened trust.** The agent can now run a vendor's code as its own user. The signed manifest names the file by SHA-256 and size, so a hostile
  relay or host cannot swap it, but a leaked publisher key can now make agents run an arbitrary installer, not just a `.upkg`.
- **Gates (fail closed).** `external_installers.enabled` is false by default; the product, every download host (including redirects) and any named
  licence must be listed in the machine's own config. A manifest alone never makes an agent run an installer.
- **Execution.** Re-hash before launch, argv array without a shell, scrubbed environment, private working dir, timeout, 1 MiB output tail. A
  declared signer that cannot be verified (non-macOS) refuses the install. Pinned downloads never carry the update source's `Authorization`.
- **Open points.** Rollback of a vendor install exists only if its manifest gives an uninstall command, which runs with the same gates as an install. Windows Authenticode is not checked. A vendor installer is still the vendor's code: the hash proves it is
  the file the publisher meant, not that it is safe.

## Checked and fine
- Policies and manifests are signature-checked before they are parsed, and an unverified policy is never used as a fallback. Older serials, and changes made under the same serial, are rejected.
- Package size and hash from the signed manifest are checked after download, on a cache hit, and after a delta rebuild. An unverified delta base is harmless because the output is checked.
- Asset names reject `/`, `\` and `..`. Cache paths are built from config values and a version that matched the semver regex.
- The token is dropped on cross-origin URLs and redirects, https→http redirects are refused, there is no `ignoreSslErrors`, `github_api` must be https, and response sizes are capped.
- Package reader: entry paths are validated (no absolute paths, `..`, `\`, drive letters or control characters, no duplicates), links and special tar entries are refused, files are extracted `NewOnly` into a 0700 temporary directory, and there are total-size, entry-count and script-size limits.
- `Exec` uses argv through `QProcess` and never a shell. `EnvSet` snippets are single-quoted. launchd plists are written with `QXmlStreamWriter`. Firewall ops take an integer port and a protocol enum.
- `RMDir /r` refuses symlinks. `CopyFiles` refuses symlinked sources. Interpolation is single-pass.
- `keygen` refuses to overwrite a key and writes the secret key with mode 0600. The token is not logged.
- The macOS osascript and Linux pkexec argument quoting is correct.
