# Updraft security audit (2026-12-16)

This record uses the technical words: a signature is what the windows and `updraftctl` call an approval, and a signing key is a person's approval key.

## Scope and method

The audit covered:
- the agent daemon (`updraftd`) and the self-update helper (`updraft-swap`);
- the IPC layer, networking and state database;
- the installer runtime (UDS ops), the package, delta and SFX formats;
- `updraft-setup` and the publisher CLI.

Two read-only reviews were run, one for the installer and packages and one for the agent, IPC, network and publisher. Every finding below was then confirmed against the code and rated independently of the reviewers' labels.

Threat model:
- **Local users without privileges.** They can use the IPC socket and can write temporary and other user-writable directories.
- **Values the user enters.** Custom-page answers, `--set` and `/PAGE.` arguments reach script variables.
- **A network attacker or a compromised GitHub repository.** Neither holds a signing key of the fleet.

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
| 8 | Low | **The daemon read any config file**, even one another user could write. The config supplies `health_check`, the restart commands and the root certificate. | `updraftd` refuses a config that fails `isTrustedPath` (`apps/updraftd/main.cpp:65`). | Covered by the `isTrustedPath` test; the daemon check is not run by a test. |
| 9 | Low | **Cache pruning for product `app` deleted `app-helper-*.upkg`**, removing another product's offline-rollback package. | Only exact `<product>-<semver>-<platform>.upkg` names are pruned (`AgentEngine.cpp:905`). | `tst_agent::cachePruningLeavesOtherProductsAlone` |
| 10 | Low | **SFX trailer sizes of 2^63 or more became negative** when compared. | Unsigned comparison (`libs/package/src/Sfx.cpp:78`). | `tst_setup::installerTrailerWithAHugeSizeIsRejected` |
| 11 | Low | **The installation record and delta output followed a planted link.** `writeAtomic` opened `<record>.tmp` with a plain `WriteOnly`; the delta output did the same with `.part`. | Remove the file, then open it `NewOnly` (O_EXCL) (`SetupSession.cpp:61`, `libs/package/src/Delta.cpp:147`). The broader symlink race is still open (O3). | none (needs a race) |
| 12 | Low | **The delta's `targetSize` was unbounded.** It decides how much is written before the final hash check. | Capped at 9 GiB (`Delta.cpp:58`). `windowLog` (at most 30) stays: the agent checks the delta's own hash from the signed manifest before parsing it, so its header is authenticated. | existing delta fuzz tests |
| 13 | Info | **The umask depended on how the daemon was started.** `--daemonize` set 027, which made software the agent installed unreadable to other users; the service-manager default was unspecified. | `umask(022)` set explicitly. The units now carry `UMask=0022` (systemd) and `Umask` 18 (launchd). The agent's state is kept private by its 0700 directory, not by the umask. | `tst_agent::serviceUnitsLetTheHelperOutliveTheAgent` |
| 14 | Low | **Custom-page answers passed patterns with a trailing line break.** The `^(?:pattern)$` wrapper matched `"80\n"` against `[0-9]+`, and a newline is reachable through `/PAGE.` and `--set`. | Patterns are matched with `QRegularExpression::anchoredPattern`, and answers containing control characters are refused (`libs/uds_lang/src/Program.cpp`, `validateField`). | `tst_setup_wizard::validateFunctionsAndPageAnswers` (cases v5c, v5d) |
| 15 | High | **Standalone `updraft-setup` checked no signature** (was O1). Packages given with `--package` or embedded in an installer were trusted as given. | • New `updraftctl approve-package` writes `FILE.upkg.sig`: an Ed25519 signature over `{"type":"updraft-package","sha256","size"}` (`libs/package/src/PackageSignature.cpp`; since 2026-12 a `CarriedProof`, see [central-control.md](central-control.md)). <br>• `updraftctl sfx` embeds it in a new `UDSFX002` trailer. <br>• Setup verifies it on the private copy **before** extracting anything. <br>• What counts is the root certificate built in with CMake `UPDRAFT_SETUP_ROOT`. Such an installer refuses unsigned packages, stripped (`UDSFX001`) installers and any other `--root`. Without a built-in one, `--root` turns the check on. <br>• The agent and `updraft-swap` vouch instead with the hash from the signed manifest, through `SetupOptions::trustedSha256`, which has no command-line option; `--sha256` does not count. <br>• With no key at all, the package is **not** checked, and silent runs print a warning. | `tst_setup_key` (a setup library built with a test root), `tst_setup::packagesSignedUnderARoot`, `smoke_updraftctl` |
| 16 | High (Windows) | **The installer trusted a `ProgramData\Updraft` folder or `agent.json` that another user had created first** (was O2). | • The installer now runs `updraftd prepare-state` before the service is installed (`installer/updraft.uds.in`, `libs/agent/src/StatePrep.cpp`). <br>• A folder that is a link or owned by someone else is moved aside and created anew. <br>• A folder we own is restricted: mode 0700 on POSIX, a protected DACL for SYSTEM, Administrators and the installing user on Windows. Every entry in it that fails `isTrustedPath` is moved to a quarantine folder beside it. <br>• An untrusted config is moved aside and recreated from the sample. A trusted config is kept. Nothing is deleted. <br>• The Windows ACL code has **never been compiled**; the same logic is tested on POSIX through the real `updraftd`. | `tst_installer::foreignStateDirectoryAndConfigAreNotTrusted`, `tst_agent::stateDirectoryIsLockedDownBeforeFirstStart` |
| 17 | Medium | **`downgrade_allowed` defaulted to true** (was O4). | • The parser, `ManifestBuilder` and `updraftctl release` now default to false. Publishers opt in with `--allow-downgrade`; `--no-downgrade` is still accepted. <br>• The flag only gates **manual** downgrades. Downgrades the signed policy decides (recall → `previous`, pins) and the automatic rollback after a failed health check are unaffected (`AgentEngine.cpp`, `phaseResolve`). | `tst_agent::manualDowngradeNeedsThePublishersConsent`, `tst_manifest::downgradesAreOptIn`; the recall tests pass unchanged |
| 18 | High (Windows) | **Unquoted service paths.** `ServiceInstall` gave `sc.exe` the whole command as one unquoted path, so the agent service installed by `UpdraftSetup.exe` ran `C:\Program Files\Updraft\bin\updraftd.exe …` unquoted: Windows tries `C:\Program.exe` first, and anyone who can write it gets LocalSystem. The uninstall entry was unquoted too, and pointed at the Qt wizard, which cannot start alone. | • The command is split into words; only the program is a path, and the line is built with the quoting `CommandLineToArgvW` undoes (`libs/uds_runtime/src/OpsServices.cpp`, `windowsImagePath`). <br>• The scripts quote the program and the config path; the uninstall entry runs the self-contained `updraft-setup-static.exe` with `/S` (`installer/*.uds.in`). <br>• The MSIs use Windows Installer's own `ServiceInstall`, which quotes the path. | `tst_installer` (installs under a folder with a space and checks `ImagePath` and `UninstallString`) |
| 19 | Medium (Windows) | **A fleet server installed as a service would have shown its tokens to every local user.** It took them only on the command line, which `sc qc` and the process list show. | • `--config FILE` reads them from a JSON file; on first start the server makes the folder private to its own account, SYSTEM and Administrators, and writes the file with fresh random tokens (`libs/fleet_server/src/ServerConfig.cpp`). A folder or file another user could write is refused. <br>• The installers run the service as LocalService, not LocalSystem (`ServiceInstall … /account localservice`). <br>• It listens on 127.0.0.1 until the owner changes `bind`. | `tst_server_config`, `tst_installer::fleetServerInstallsAsLocalService` |
| 20 | Medium | **Root wrote into directories a user can write** (was O3). Links were followed, folders above were not checked, and the record an uninstall goes by was trusted. | • As an administrator every file operation of the installer walks the folders itself (`openat`, `O_NOFOLLOW`) and follows only links nobody else could have put there (`libs/uds_runtime/src/Files.cpp`). <br>• The records must belong to the administrator and match their hashes. <br>• The clients for old systems share the rules; on old Mac OS X a folder swapped at that very moment is not noticed. Run as real root on Debian (2026-12-25), over links another user had put in the way of an install and an uninstall. | `tst_uds_*`, `tst_setup`, `tst_legacy_packages` |
| 21 | Low | **`Exec` and its relatives split a line after the variables were put in** (was O5), so a value could add arguments, and a `.bat` had it parsed again. | A variable is part of one word, whatever it holds; a whole command line needs `/words`. What cmd.exe would act on is refused for `.bat`, `.cmd` and `cmd` ([uds-grammar.md](uds-grammar.md)). | `tst_uds_*`, `tst_legacy_packages` |
| 22 | Low | **Windows tools were started by bare name** (was O6). | They come from the system's folder, then from `PATH`, never from the setup's folder or the current one (`libs/base/src/Process.cpp`). *Untested.* | none: Windows only |
| 23 | Low | **The policy had no expiry** (was O7), so an old signed one could be shown to a machine for ever. | A new policy ends after 90 days, and each signing renews it. The console says so a month before. A fleet server that signs renews its own by itself. `policy expire never` is still possible, and policies from before stay as they are. `min_policy_serial` helps a fresh machine. Expiry goes by the machine's own clock. | `tst_publish::everySigningRenewsAnExpiringPolicy`, `tst_server_approver::itsPolicyDoesNotEnd`, `tst_accounts_quick::whatEndsIsNamedInTime` |
| 24 | Low | **Tokens were visible** (was O8): in the process list, in an `agent.json` others could read, and to `uploads.github.com` whatever server was named. | • `--token-file`, `--fleet-token-file`, `--admin-token-file` (`-` = standard input) or an environment variable; the switches that took the token itself are gone. <br>• The agent makes an `agent.json` with a `github_token` readable by its owner only. `updraft --embedded-agent` does not. <br>• The uploads host gets the token only when the API is `https://api.github.com`. | `tst_machine_copy::aTokenIsNotLeftReadable`, the suites of `updraftctl` |
| 25 | Info | **Connections to the agent's socket were not limited** (was O10). | 16 for one account and 128 together. Administrators and the agent's own account are neither counted nor turned away. A client that reads nothing is dropped. | `tst_ipc_server::strangersAndCrowdsAreHungUpOn` |
| 26 | Info | **Secret keys stayed in memory after use** (was O11). | The classes that hold one overwrite it when they go. Best effort: copies the compiler makes, and the text of JSON values, are not covered. | none: it can't be seen from outside |
| 27 | Info | **`Delete`, `RMDir` and `Rename` went wherever a user's answer led** (was O12). | With an answer in the path they work only in `$INSTDIR`, in `$TEMP`, on what this run installed, and below a folder the script itself names. The system's own folders are refused always (`libs/uds_lang/src/SystemFolders.cpp`). | `tst_uds_*` |

Behaviour changes that may affect existing setups:
- `updraftd` refuses a config or state directory that other users can write, or that is a link. An existing state directory it owns is tightened to 0700.
- An installer built with `UPDRAFT_SETUP_ROOT` refuses unsigned packages, so sign them with `updraftctl approve-package` before `updraftctl sfx`.
- Manual downgrades (`install` of an older version, `rollback V`) need releases published with `--allow-downgrade`. Recalls do not.
  **Relaxed since the audit (fix 17):** undoing a recent update needs no consent. This means going back to exactly the
  version installed before the current one, within `undo_window_hours` (default 72, 0 = off) of the current
  version's install, unless that release says `--no-undo` (unknown counts as no), and never to a recalled version.
  Only callers that may roll back at all can use it. It cannot be chained. The release consent still guards every
  other manual downgrade. A clock that went back since the install counts as unknown, so no. The clients for old systems follow the same rule (`UndoRule`). Tests: `tst_agent::undo*`, `tst_install_permit`.
- The Windows installer may move an existing `ProgramData\Updraft` folder, or files in it, aside into `Updraft.quarantine-<time>` / `*.untrusted-<time>`.
- Over IPC, a caller who is not an administrator and not the agent's own user can only read status and what the computer is (its serial number too, which Linux itself tells only root), and request a check.
- A `$` in an answer the user typed is now literal. The wizard shows field defaults raw, so a user who edits a default such as `$INSTDIR/data` gets the literal `$INSTDIR`.
- `--daemonize` uses umask 022 instead of 027.
- An MSI-installed agent is updated by a newer MSI. It refuses to update itself, because that would replace files
  Windows Installer owns. A product with `"self": true` in its `agent.json` still does it: leave that out there.

## Open: decisions or platforms this machine cannot test

| # | Severity | Finding | Recommended fix |
|---|----------|---------|-----------------|
| O9 | Info | **There is no dedicated "updraft" group** (two code comments claiming one were corrected). The system socket is open only to the daemon's primary group, so ordinary users cannot use a system agent's tray or `updraftctl`. That limits the exposure in fix 3 today. | Add an `ipc_group` config option with `fchown` after `listen()`. The authorization from fix 3 stays in force. |
| O15 | Info | **Nobody outside the project has reviewed the code.** All reviews so far, that of December 2026 below included, were made with the same tools that wrote it. | Have it reviewed before it guards machines of others. |

O13 (flags were never expanded) is out of date: flags take variables, and the rule of fix 21 holds for them.
O14 (an installer loaded DLLs that lie beside it, Windows) is fixed: the installers are linked so that every DLL comes from System32 (`cmake/UpdraftStaticRuntime.cmake`).
Tried on Windows 11 (arm64) with a DLL that says so when it is loaded, under the name of each one an installer is linked to or names: a program without the link option
loaded it, and none of the three installers did, with `--version` and in a silent dry run. Installers made with `updraftctl sfx` from another stub are as good as that stub.

## Review of the code (2026-12-25)

Several read-only reviewers went through the agent, the servers, the console, the publisher's tools and the old clients. What they found was checked against the code. All of it is fixed:

| Severity | Finding | Fix |
|---|---|---|
| Medium | One machine could fill the fleet server: with made-up names of logs, values and live topics. | A share for each machine: 2,000 logs, 100 values with a history. A machine's hints count only for itself (`tst_fleet_care::oneMachineCantFillTheServer`). |
| Medium | Slow or silent connections could take all places of a server, large requests were read anew with every piece, and an exception in one request ended the server. | Limits for each network until a request is there, a time limit for each part of an answer, one pass over a request, and 500 for the request that failed (`tst_httpserver`). |
| Medium | Behind a proxy all outsiders shared one limit. | `trusted_proxies` ([accounts.md](accounts.md)); `tst_accounts_api::behindAProxyEachHasTheirOwnLimit`. |
| Medium | A server could give a grant or a machine's settings a number so high that nothing could follow. | Only a number a clock could have given counts (`tst_catalog_changes::aMadeUpNumberStandsInNobodysWay`; a withdrawal still outlives its signer, `aWithdrawalOutlivesItsSigner`), and settings numbered more than a day ahead are not signed. |
| Medium | Whoever signs settings saw how many machines they were for, not which. | Up to six are named, with the first part of the id: the name is the server's word, the id is what gets signed. |
| Low | A release put under another one's name on the update server could be joined and signed under the wrong version. | Product and version have to be the same (`tst_repository::anotherReleaseIsNotJoined`). |
| Low | A pipe in place of a person's `authorized_keys` held up the agent. | Only regular files are read there (`tst_base_fstime::onlyRegularFiles`). |
| Low | An agent running as root started a `dnsmasq` from Homebrew's folder, which a person can write. | Unless it is named in `netboot.dnsmasq`, it and its folders have to be root's. |
| Low | The packager took an archive it couldn't look through for one without stray links. | It is refused (`tst_packager`). |
| Low | The console read an answer of any size. | 64 MB at most (`tst_fleet_client::anAnswerHasALimit`). |
| Low (old Mac OS X) | The signer's name was looked for in the whole answer of `pkgutil`, a package's own name included. | Only below "Certificate Chain:". *Not tried.* |
| Low (Windows) | A pipe's client was known by its process number, which another process can get. A line without an end was read without limit. | The account of who wrote is asked from the pipe itself, and the length is limited. Tried on Windows 11 on 2026-12-26 (`tst_ipc_server`), which showed that the check had closed every connection after its first request; fixed. |

Trials with Keycloak and as root on Debian (2026-12-25) (and a check of the fixes) showed four more, fixed too:

| Severity | Finding | Fix |
|---|---|---|
| Medium | Renewing or replacing a certificate while keeping the releases signed with the old one went on reading an account in memory that had been given up. With several releases it can crash, or leave some of them without a valid signature. | The account is copied first (`tst_certs`, now also under AddressSanitizer). |
| Low | For up to a minute after the provider had changed its signing key nobody could sign in, and renewals in that minute ended sessions. | The new keys are fetched at once, once a minute at most; until then a session waits, and keeps the token the provider may have replaced meanwhile (`tst_sso::theProvidersKeysMayChange`, `aRenewalIsCheckedLikeASignIn`). |
| Low | Who was refused, or lost access, kept an open sign-in at the provider. | The server revokes it (`tst_sso::whoIsNotLetInLeavesNothingOpenAtTheProvider`). |
| Info | Two tests looped over a part of a JSON value that was gone already. | Only tests did, but it is an easy slip: such a part is now a copy (`tst_base_json::partsOfATemporaryLiveOn`). |

**Not read:** the code only Windows runs, the backends for screens, the glue to zlib, many models of windows, and `libs/io`.

## Fleet console: signed commands and telemetry (design review, not an audit of the code)
- **Trust boundary.** Commands are Ed25519-signed by a person on their own machine. For them the fleet server is an untrusted relay: compromised, it can drop, delay or reorder commands but cannot forge one. A server with a signing account can also sign the policy; see the next section.
- **What an agent checks, in order:** envelope size, the signature over the exact payload bytes (base64 carries them unchanged, nothing is re-serialized), then parsing, expiry, issue time (at most 5 minutes in the future), a strictly increasing serial and the target (machine id or host group). The serial is stored before the command runs, so a crash cannot replay it.
- **Blast radius.** A command only calls the engine's public operations (`checkNow`, pause/resume, `install`, `rollback`), so signed manifests, the recall list, downgrade rules, health checks and automatic rollback still apply. A fast push does not outlive the signed policy: the next check returns the machine to the policy's target. Durable changes go through `policy promote/rollout`.
- **Off by default.** `report.commands`, `report.telemetry`, `report.posture`, `report.disks`, `report.accounts` and `report.identify` are all false unless set. Telemetry facts are scalars only (no paths, users, addresses). The host name and label are sent only with `identify`, which is written as on when a machine joins a fleet.
- **Open points.** The signing key can be kept in the system's secret store ([approval-keys.md](approval-keys.md)); what that costs is below. A leaked key can do what its account may until it is revoked or its certificate ends: give each person only what they need. Command `expires` should stay short (default in the console: 1 hour). A session is a bearer secret, so the server takes one over plain HTTP only from its own machine.

## The server's signing account (design review, not an audit of the code)
A server with a signing account is deliberately more than a relay. The formats are in [central-control.md](central-control.md).

- **What a stolen server can do**, until its account is revoked: move machines to newer versions that were *already released*, and recall or hold them back. Not to older ones: that takes [a person's word](central-control.md#going-back-to-an-older-version) (`tst_agent::theServersWordTakesNoMachineBack`, and the same in `tst_legacy_choices`). A machine that never had a product can still be given an old version of it, and a person's word that hasn't ended can be used once more. It can also keep the news of its revocation from machines that get the trust file only from it. So its certificate ends by itself, after 90 days unless it was issued for longer.
- **What it cannot do:** run a script, open a terminal or a desktop, sign a release or a command, change who is trusted, renew its own certificate, or act on machines outside its scope. The agent refuses these whatever the trust file says, because the kind of account decides (`fleet::Rights`; `tst_server_approver::aStolenServerCanDoNoMore`, `tst_approvers::everyActionHasARight`).
- **Who can make it sign.** A session of an admin, by password or company sign-in. It takes a second factor shown in the last 15 minutes ([accounts.md](accounts.md#a-fresh-code-for-what-the-server-approves), `tst_accounts_api::signingTakesAFreshCode`); a company sign-in counts when the provider says that it used one. The server takes changes, not documents, makes them itself and records who asked. A limit per person and one for all.
- **A stolen admin session** makes nothing of this happen by itself; in the 15 minutes after a code was shown it can. Then it can change versions (not to older ones), rollouts, everyday settings (whether scripts, terminals or screen sharing are allowed, and whether the person is asked) and assign granted software. A stolen password is enough where the account has no second factor yet, because the thief can set one up. Running a script or opening a session still takes a person's key. It leaves entries in the record, which the same server keeps.
- **Requests for certificates** pass through the untrusted server. *Renew all* grants only those signed with a key the trust file lists; two for one account block each other. A new account, a renewal without proof and one with a rival are granted only with the fingerprint typed as the key's owner reads it out (`certs::ReadOut`); the console and `updraftctl` don't show it before it fits. The server prints its own at start, where its owner reads it. Eight characters can be hit on purpose with some four billion tries, so the whole one is shown afterwards ([stolen.md](stolen.md#what-the-console-believes)).
- **The trust file comes back** through `POST /admin/trust`, which takes only what the root signed, with a higher serial, made from the files that are there.
- **The root kept in a computer's key store** (off by default) ends the offline root: whatever runs in that account can issue anything. It is not in key backups, and is forgotten after 30 days, unless it is the only copy: that one stays until a copy was written and read back.
- **Changing the root** helps against an old root, not a stolen one. A machine that has not heard of the change still believes the old root.
- **The key file.** Only the server's account may read its folder, and the server does not start otherwise. The key is not encrypted there; whoever is that account, or root, has it.

## Staged rollouts (design review, not an audit of the code)
- **Who signs.** Each ring is an ordinary signed policy edit or signed commands. One signature covers one ring: nothing is signed ahead, and there is no unattended mode: neither a saved key nor the server signs a ring without a person's click on that ring. The server gained one read-only view (`GET /admin/rollout`) of outcomes it already stored; it keeps no plan and cannot advance one.
- **The gate is in the signer** (`publish::RingApproval`), not in a button: it asks the state machine again with results fetched for this signature, and refuses a halted, waiting or soaking plan unless a reason is given. The reason, what it overrode and the failures it accepted are recorded in the plan.
- **What a hostile relay can do.** It reports the outcomes a ring is judged by, and the time. It can make a bad ring look healthy, hide failures or stall a rollout. Without a signing account it cannot sign, so the most it gains is a publisher who signs the next ring on false figures. A stolen code that is still good lets made-up machines join and do the same, as many as it is for. Keep soak times long enough to notice by other means, and look at the canaries yourself.
- **Editing the policy.** The policy file must verify with the signing key before it is edited, so a file somebody tampered with is never signed over. Edits that would move machines outside the ring at once (a lower version, or another version still part-way) are refused.
- **Commands are recorded before they are sent**, so a crash cannot run a script twice. A command the server still doesn't know after 10 minutes is taken as never sent; a relay that hides a command it did receive could cause a second run on those machines.
- **The plan is not signed.** Plans are 0600 files in the user's folder. Whoever can edit them can remove a halt or change a script before it is signed, as they could replace the console itself. The signing dialog says what a ring changes, but does not show a script's text. A script in a plan is stored in clear.
- **Privacy.** Agents send nothing new. Because the raw machine id stays on the machine, the console cannot tell which machines a policy percentage reaches.

## Certificates, accounts and two people (design review, not an audit of the code)
What it is for: a key may do only what its account is allowed, ends by itself, and can be taken back in one place. One stolen key must not be able to run
code on every machine. How it works is in [central-control.md](central-control.md), how to use it and what to do about a stolen key in [approval-keys.md](approval-keys.md).

- **One thing is configured: the root certificate.** No command and no server answer changes it. The trust file counts only with the root's signature, and only with a
  higher serial than the one before. Without a trust file, or with a damaged record of it, a machine trusts nobody.
- **The root signs the trust file and nothing else.** A policy, release or command signed with the root's key is refused.
- **What is signed names its kind** (`updraft-policy-v1`, ...), so a document of one kind can't be offered as another although one key signs several.
- **Order of the checks:** signature over the raw bytes, account, right, scope, then the content. Bytes that no account signed are never parsed, not even to report the
  refusal: the agent reports their hash.
- **A service can never sign a command,** whatever the trust file says: such a file is refused as a whole.
- **The need for two people is inside the signed bytes** (`"v": 2`), so a relay can't strip one signature and pass the rest on. People are counted, not signatures: two
  keys of one account are one person. Extra or junk signatures have no effect.
- **Serials** are counted for each account, and apart for commands two people sign, each strictly upwards. So nobody can use up another person's numbers, and one that waits is
  not overtaken by the same person's next command. A serial more than 24 hours ahead of the clock is refused. The price: a relay can deliver a command for two people after a later single one, which waiting for a person does anyway.
- **What the server can do.** Drop, delay and hide, the trust file included: show a declined command again until it expires; send machines anything it was given. Not: complete, alter or forge a command, or add an account.
  Holding back a newer trust file keeps a revoked account alive on machines that get it from nowhere else, until its certificate ends. The console counts the machines that are behind, an alert comes after a day, and taking a key away names its last day. The figures are the server's word; that day is not.
- **The console and `updraftctl` take the root from a person,** never from the server, and check the server's trust file against it.
- **What the second person signs is what they see.** The review is made from the payload in memory, and those bytes are signed. Bytes that do not encode back to themselves are
  refused, so a field that this version does not know cannot be hidden from the reviewer. Invisible and direction-changing characters are written out. This can't be overridden.
- **Names** come from the trust file, for the key that signed. A name written in a command is only a claim and is not shown as if it were checked. Two labels that look the same are refused.
- **Refusals cannot be turned into a loop.** Each envelope is reported once, at most 32 an hour, and the agent tells the server which ones it has refused. A release
  refused only for its signature is tried once more when a new trust file arrives.
- **The clock.** A certificate's dates are only as good as the machine's clock. A date before the trust file was made is reported as a wrong clock. Setting the clock back needs an administrator, and lets an ended certificate count again.
- **Report data:** `trust` (fingerprint of the root, serial of the trust file, and `refused` or `damaged`) goes with `report.state`; `after_cosigned`, `refused` (hashes) and `signers` (fingerprints) with commands.

**What it does not do**
- Someone who may sign a release and a policy can put code on every machine: packages run install scripts, and two people are asked for commands only. Give those rights to few, or to different accounts.
- An action that runs code and is left out of `require_cosign` undoes the rest: as root it can rewrite the config.
- Two signatures add nothing if nobody reads first, or if both accounts are on one laptop.
- Keys are not wiped from memory (O11). Any operator can deny what waits.
- **A setup program checks alone, years later perhaps.** The signature of a package brings the trust file of that day along, and counts when that account could sign releases at the time it states. So an installer
  can't know that a key was stolen afterwards, and whoever has such a key can date a signature back into the time its certificate was good. Replace installers that people still download, and code-sign them.
- Changing the root, and releases that outlive the certificate that signed them, come with rotation.

### Signing in as a person
Accounts and company sign-in are built ([accounts.md](accounts.md)). It is not the account in the trust file: signing in gives no right to sign, and
agents never see who is signed in. Removing a person is two steps: the sign-in ends at once, the right to sign with `updraftctl cert revoke`.

## Machines and their settings (design review, not an audit of the code)
How it works: [central-control.md](central-control.md#machines).

- **A stolen machine** can act only as itself: it can't report as another, read another's settings or commands, use what it recorded a second time or on another server, renew another's key, or sign anything that a machine
  takes (`tst_machine_register`, `tst_machine_settings::aStolenMachineGetsNoFurther`). Shut it out. Its own reports can be false.
- **A stolen server** can let machines of its own in, but not pass them off as yours: the second half of a code never goes to it, and it can't vouch. That helps only where somebody looks: a machine that is *not vouched for* works all the same.
  With its signing account it can change everyday settings: switch scripts or terminals on (each still needs a person's key), lower what is reported, or stop updates. It can't name a program, a path, a host or a source, and can't undo a lock.
- **A stolen code** lets as many machines in as are left on it, until it ends or is removed. They get the settings and see which updates there are. A code for one machine that was used up by a stranger shows, because the real one can't join.
- **The person's key makes the codes' secret halves.** Whoever steals it could have vouched anyway. Old keys on that computer still work for codes made with them.
- **Settings are signed for one machine and numbered,** so they can't be used on another or put back to older ones. They are checked as strictly as `agent.json`, and what the fleet may never set is not in the table that both sides read.
- **Settings that lock everybody out** go back by themselves, unless the server can still be reached with them. `report.url`, the proxy and the root are not among them.
- **Copies.** A copied disk is noticed once both have reported. Until then the copy is that machine.
- **Privacy.** With `report.url` set an agent now asks its server at each check, so the server sees when it is on. It sends the numbers of its settings, its locks and the names of settings it can't use. The key and its fingerprint are new identifiers for the machine,
  known to this server only.
- **Names are part of the vouch.** A machine's name reaches the console through the server, which could swap two of them, so that somebody works on the wrong one of your own machines. So a vouch names the machine, too (`tst_stolen_server::swapsNoNames`).
  A session under any other name asks for a comparison, and a script for machines chosen one by one isn't sent. A machine without a name is shown by its id, which can't be swapped.
  **What is left:** *Vouch for N that joined with your codes* takes the names the server shows at that moment, because the code proves a key and not a name. Other commands (install, restart, collect) and scripts for a group or for everyone don't ask about names; groups are the server's word, too.
- **Open points.** Reports, updates and settings don't need vouching; scripts do, and a session asks for a comparison without it. The machine's key is a file that only the agent's account can read; root on that machine can copy it.

### The operating system's settings
How it works: [system-settings.md](system-settings.md).

- **What a stolen server can do:** ask for the firewall, a screen lock and automatic updates, and stop asking. There is no value that loosens anything, and no longer asking gives nothing back. Whether anything is kept, what goes back, and everything that writes something of its own take a person
  (`tst_stolen_server::makesNoMachineLooser`, `tst_system_keeper::theServerCannotLoosen`). It can annoy: a lock after one minute on every machine where a person turned `system.apply` on.
- **Whoever has the right `protected-settings` has the machine:** a file or a service is as good as a program. They could name `terminal.shell` before. Two people for it: the mode `two-people` does not cover settings.
- **Nobody signs Updraft away.** Its files, services and registry keys are refused by their real place, links and short names included, whoever signed.
- **A file is written beside its place and moved there,** with the rights of the one before, never over a link. What was there is kept where only the agent can read it, and deleted once it isn't needed. The text is not secret: the server and its database have it.
- **Cut off.** The firewall stays off while somebody who has to get in has no rule. That is a list of known programs, not a proof: another service that only you know can still be cut off, so try a new firewall on one machine first. Settings after which the server isn't reached any more are undone.
- **Privacy.** Names, states and reasons go to the server without a switch of their own, while a person's `system.apply` isn't off. A reason can have a tool's own words, cut to 200 characters and with every path taken out. No values, paths or texts.
- **Preferences of a Mac** are written with `defaults`, so a value is in the list of running programs for a moment. The file it goes to can be read by the same people.
- **Listeners.** A rule of `ufw` for the loopback card, or one of Windows for a single app of the Store, doesn't count as letting anybody in. A program behind systemd's socket is named "systemd" and always counts as needed.
- **Open:** who else manages a machine is only guessed for screen lock and updates on Windows, where a group policy uses the same value: on a machine in a domain or under device management, what is set already is left alone.

### Settings in the agent's window
How it works: [central-control.md](central-control.md#at-the-computer).

- **Looking needs no right, changing does.** `SettingsEndpoint` answers whoever sits at the screen, only with what the settings are, never with a token or password, and it changes nothing. What it shows tells a person at the screen the names of hosts and paths in the file; that was decided so.
- **The window never runs with more rights.** At Save it starts the `updraftd` beside it, and only one that nobody but administrators can change, through the system's own question for an administrator. That program does one thing (`settings-apply`).
- **What the window hands over is untrusted.** It goes through a private file that is deleted afterwards; its SHA-256 is an argument, so another file put in its place is refused. It is read once, limited to 256 KB and checked as strictly as `agent.json`,
  alone and with the fleet's settings over it, and refused when the file has changed meanwhile. No value is in an argument, a log or the history: only names (`tst_own_settings`, `tst_agent_settings`, `tst_fuzz_settings`).
- **An administrator can undo what the fleet set.** They could before, with an editor. The console shows the setting as locked.
- **The root certificate** can't be typed or changed as a setting, only by joining, where a person compares the fingerprint. Nothing that only the machine's file has got into `SettingsSchema`.
- **Old systems.** `settings.jsn` has no passwords. While Save runs, `settings.new` may have one: private on NT to 8.1 and Mac OS X, readable for anybody at the computer on Windows 3.1 to Me and Mac OS 9, as `config.jsn` is there.

## Scripts and install logs (design review, not an audit of the code)
- **Widened trust.** `run-script` lets a signed command run arbitrary code as the agent's user. The body is inside the signed payload, so
  the relay cannot alter it, but a leaked key with that right becomes remote code execution on every machine that enabled scripts.
- **Gates (fail closed).** `scripts.enabled` is false by default and each interpreter must be listed; signature, expiry, serial and target
  are checked as for any command. Payloads are 64 KiB at most for run-script and stay at 8 KiB for the other actions.
- **Execution.** No shell around the interpreter (`bash --noprofile --norc`, `zsh -f`, `python3 -I`, PowerShell `-NoProfile`), the
  interpreter is found on a fixed PATH, scrubbed environment, a private 0700 folder removed afterwards, a time limit, one script at a time.
- **Data leaving the machine.** With `report.install_logs` (off by default) install logs go to the server as plain
  text (a script's output is encrypted) and may contain paths, host names or anything a script prints. Both are capped (`scripts.max_output_kib`, default 1 MiB; the
  server keeps 4 MiB per command and machine). The console shows output as plain text, never as markup.
- **Ageing out.** The owner can limit how long output is stored and how much of it (`--keep-output-days`, `--max-output-mib`). Both are off until
  set, so an upgrade deletes nothing; the server names the options at start. Removed rows are overwritten in the SQLite file
  (`secure_delete`); its write-ahead log until the next checkpoint, backups and PostgreSQL's dead rows until autovacuum still hold them.
  The size limit removes the oldest finished output first, whoever sent it: any machine that joined can push other machines' output out by
  sending a lot. Output of a job that never reported its end goes by age only, once its command has expired.
- **Scripts are always encrypted** ([encrypted-scripts.md](encrypted-scripts.md)); an agent refuses one in clear. The server holds only ciphertext of
  script and output. The machine signs each piece for its place, so the server can hold pieces back (which is noticed) but not change, reorder or
  invent them. A script goes only to machines whose key a person vouched for, or that joined with the sender's own code, so the server
  can't offer a key of its own. With two signatures everybody who may be the second signer can read it. Outcomes, exit codes and check names stay visible.
  There is no forward secrecy: a leaked signing or machine key opens what was sealed to it before.
- **Open points.** Plans of a staged rollout and compliance fixes hold their scripts in clear. A script runs as the agent's user (root for a
  system agent): scripts that need fewer rights must drop them themselves.

## The server's record and its export (design review, not an audit of the code)
- **Limits.** The record comes from the server alone: whoever runs the server, or can write its database, can
  add, change or drop entries, and it is not signed or chained. It helps an owner who trusts their server to see what each account was used for. The
  console and `updraftctl` label it so. Sending it to a webhook or syslog on another machine keeps a copy the server cannot take back.
- **Who acted** is the account, as the server saw it; the caller's address is not recorded. The key that signed a command is named only
  and marks it as checked when the server was started with `--root` and the signature counts. Without it, the server passes on commands signed with any key.
- **What stays out.** Tokens, script text, output, rule contents, request paths and addresses. Refused requests name a fixed route, never
  text the caller chose. Reasons and names are cut to size and stripped of control characters; the readers refuse a page that has any.
- **Flooding.** Anyone who can reach the server can cause refusals: 10 a minute are listed, the rest counted, separately for machines that could not prove themselves, wrong admin
  tokens and refused admin requests, so a stranger cannot crowd out what happens to an admin. Reads of the same thing are
  listed once per 10 minutes. An operator can still fill the record with pushes (at most 500 stored commands) and rule changes.
- **Webhook.** https only (http to this machine, never through a proxy), no redirects, no user name in the address, HMAC-SHA256 over the exact body. A receiver must check the
  signature before parsing, and should refuse an `id` it has already seen: a copied request can be sent again. The address is never printed (it may hold a token). The secret file should be readable by
  the server's account only; the server does not check that. A slow or dead receiver costs at most 1000 waiting entries and never holds up a request.
- **Open points.** Entries still waiting when the server stops are not sent later (the gap in `id` shows it). A crash in the middle of a sweep loses that sweep's entry, though not
  the markers that say what was removed.

- **More languages.** Perl, Ruby, Node.js and AppleScript joined the list. An owner's `scripts.interpreters` names each language, so none of
  them is allowed until the owner adds it. An agent from before them refuses the whole command when it parses it. All of them run with a
  fixed argument list from fixed folders. perl hands a script to whatever program its `#!` line names, so a Perl or Ruby script that names
  another one is refused by the parser (agent, server, console and CLI alike).
- **Open points of the new languages.** `/usr/local/bin` and `/opt/homebrew/bin` were already searched and matter more now, because `node` and `pwsh`
  usually live there: Homebrew's folder belongs to a user, so on a Mac with a system agent that user can decide what a script's
  interpreter is. Node.js looks for `node_modules` in every folder above the script; on a system whose temporary folder is shared, another
  user could supply a module that a script asks for and that is not installed. Scripts should `require` only built-in modules.

## Saved signing keys (design review, not an audit of the code)
- **What is given up.** A saved key works whenever the person is logged in, without a password. Anything that runs in their account can then sign for the
  fleet: malware there needed to wait for a key file before, and now does not. The macOS Keychain asks before another program reads the entry; the Windows
  Credential Manager and the Linux Secret Service do not. For whoever that is too much, `require_cosign` keeps one computer from being enough, and not saving
  a key keeps the console as it was.
- **What is asked about.** One click sends only work that loses nothing, on exactly one machine: start, resume, suspend or snapshot a VM, its picture,
  pause or resume a job, wake a machine (`CommandSender::harmless`). It is a list of what may, so a new action is asked about until someone adds it.
  Anything with a warning, or that needs two signatures, is asked about too.
- **What is written where.** Secrets go to the secret store only. A file beside it lists public keys, what they sign and since when. One that is damaged
  is reported and never written over. Deleting the file loses no secret, but the keys have to be saved again.
- **On a Mac one entry opens everything** (`secret_store::Vault`): it holds a random key, and each secret is a file sealed with it (XChaCha20-Poly1305, bound to its name, mode 0600).
  Given up: whoever may read that entry reads all secrets, a root key kept there, too, where each entry had its own list of programs before. In practice every Updraft program was allowed
  every entry, and many questions teach people to click yes. The files alone, as in a backup without the Keychain, say nothing. Trusted from the start are the console, the packager and
  `updraftctl` in Applications, by their signature and not by their path. Without a certificate that signature is the exact build, so nothing else gets in, and macOS asks again after an update.
- **A releases key never signs commands.** The other way round it does, while only one is saved.
- **In memory** a key stays until the program ends, and is overwritten then on a normal exit; copies made for one signature are not.

## Script editor and results (design review, not an audit of the code)
- **One place signs.** The editor hands a command to `CommandSender::sendCommand`, the way every other command goes. It names a key
  (the saved one, or a file) and never holds it; the key is read where it signs.
- **What is confirmed is what is signed.** Pressing Run copies the text, targets and limits; the confirmation shows that copy with its SHA-256 and
  the signature covers it. Names in the dialog are shown as plain text. Invisible and direction-changing characters are pointed out.
- **Asking less.** Only the same text, arguments, checks and limit on the same single machine, after the server said it ran there, is sent without a
  second confirmation. The server is not trusted with more by this: it can only make the console sign again what the operator had
  confirmed for that machine, when the operator presses Run again.
- **Drafts and recent files** are 0600 files in a 0700 folder. A draft holds the script in clear until it is saved or discarded.
- **The syntax check runs an interpreter on the operator's computer** on text that may come from the server (the Scripts page). It uses only modes that
  parse, with a cleaned environment, a private folder and a time limit, and only when the button is pressed.
- **Results are built from what the relay says.** A hostile server can invent, hide or change outcomes and output, as before. Unknown is never
  counted as a success. Output is untrusted: it is shown as plain text, control sequences are removed for terminals and screens, and CSV
  fields cannot start a formula.
- **Saved results and temporary copies** can hold secrets. Files are written 0600; the working copies are in a private temporary folder that goes
  away with the view (a crash can leave it behind).
- **The server** gained no new endpoint. `GET /admin/commands/<id>/machines` also says what the command was and whom it was for, and when each
  machine first answered.

## Downloads (design review, not an audit of the code)
- **What a key can do.** A signed fetch names a file, an address, a SHA-256 and a size. A leaked key with that right can fill the downloads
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

## Packages from a machine nearby (design review, not an audit of the code)
- **A new listening port, off by default.** Only `nearby.serve` opens it, on one address the owner names (`0.0.0.0` and `::` are refused). It answers
  `GET /package/<sha256>` for packages this agent checked against a signed manifest, and 404 to everything else. No list, no upload, no other file.
- **Only machines of the same fleet.** A request carries the machine's certificate and a signature over the path and the time. It counts when a fleet server in the sharing
  machine's trust file issued the certificate, for ten minutes. Somebody who overhears one can ask for that same package again, and has just seen it go by.
- **Plain HTTP.** Whoever listens there can read a package. Documented; not for secret packages. A machine that was shut out keeps access until its certificate ends.
- **A peer is not trusted.** Size and SHA-256 come from the signed manifest. One attempt, five seconds of silence or a crawl ends it, redirects are
  refused, and its bytes are never continued from the real source or the other way round. Then the normal download runs.
- **Little leaks to it.** No update-source credentials, no proxy, a fixed `User-Agent`. It learns which package this machine wants, and its id from the certificate.
- **Not covered:** eight slow clients can hold every place on the sharing machine; others then download as before.

## Alerts by mail and webhook (design review, not an audit of the code)
- **Where the server connects to** is chosen by an admin signed in as a person. That admin can make it connect to any host and port with SMTP, or post to any https address, also inside your network;
  the answer says whether that worked and the mail server's own words, cut to one line. Give the admin role to nobody you would not tell that.
- **Encryption.** STARTTLS is required, not tried: a server, or somebody in between, that leaves it out gets neither the password nor a mail. Certificates are checked against the system's. Without encryption only to this computer.
- **The password** is in the database (readable by the server's account only), is not shown again, and goes only to the host, port, encryption and user it was entered with. The webhook's secret is kept the same way.
- **Text from machines** (names, facts) goes into mails: control characters are removed, a subject is one line and encoded, the body is plain text. No machine can add a header or a receiver.
- **Load.** One thread sends, one message at a time, without the server's lock. A message is one for all news, at most every 5 minutes, at most 100 lines, so that a machine that flaps or many machines at once can't flood a mailbox.
- **What it can't do.** A server that is down tells nobody. Watch it from outside, for example with `/metrics`. A machine that can report may lie about its facts.

## What changed on machines (design review, not an audit of the code)
- **No new data**, but a longer memory: up to 400 days of addresses, names and serial numbers instead of the latest ones. It follows the switches of the machine's owner, and forgetting a machine deletes it.
- **The machine's word.** A machine that lies about itself writes a false history of itself, never of another. At most 2,000 entries are kept per machine.

### Local accounts of the machines

- **What a stolen server gets.** With `report.accounts` on it knows who can sign in where, who administers the machine and when they last did. That is why it is off. It can change none of it: that takes a person's signature.
- **What a stolen operator key gets.** With the right `command:local-account`, and only where the owner turned on `accounts.enabled`, it can lock people out and make an existing account an administrator. It can create no account and set no password.
  The setting is protected, so the server's own account can't turn it on, and `cert mode two-people` asks for a second person.
- **Nobody is locked out of a machine altogether.** The agent refuses root, its own account and whatever would leave no administrator who can sign in, and it judges that on the machine at that moment, one change after another. What it can't tell
  counts as "not an administrator" there, so in doubt it refuses.
- **Names reach the system's tools as arguments**, never through a shell, and a name that starts with a dash, holds a control character, a slash, a colon or a comma is refused when the command is read, by the console, the server and the agent.
- **A lock is not a sign-out.** Sessions and programs that run go on. The console says so before it asks for the signature.

### What people do for themselves

[Self-service](self-service.md) goes through the socket that is open to ordinary users, so each call is judged by the account the system names, never by what the window says.

- **Advice on failed rules isn't signed.** The server writes it. A stolen one could put up to 200 characters on every machine, such as "Call this number". It is plain text without links or buttons, and marked as the fleet's.
- **Ending programs** runs in the window with the person's own rights. The agent, which has more, takes no such request.
- **Restarting a service** runs with the agent's rights, so the list is a protected setting, only restarting is offered, and the agent refuses what the console may not touch either.
- **Notes** can be read by the server and by everybody who may see the fleet. The form says so.
- **Administrator for a time is trust, not a sandbox.** An administrator can stop the agent, change its files or make a second account. Taking the rights back works against forgetting and against a clock that is set back, not against somebody who prepares for it. New administrators at the end are reported. A shell that was opened meanwhile can keep the rights until the person signs out (seen on Debian).
- **More than 7 days, or for good,** needs the right `unlimited-time`. The machine checks it, so the server can't lengthen a time.

## Metrics (design review, not an audit of the code)
- **A token of its own**, from a file, at least 16 characters, and good for `/metrics` alone. It ends up in a monitoring system's
  config, so it opens `/metrics` only. Without one the path does not exist. Wrong tokens go into the server's record like others.
- **Totals only.** Rule ids, product names and versions are label values and are escaped; nothing names a machine. With one machine on a version, a total of 1 still says that it exists.
- **Load.** An answer is given again for 15 seconds, so scraping cannot hold the server's lock.

## Tags, exceptions and forgetting a machine (design review, not an audit of the code)
- **All of it is the server's word.** A server, or whoever controls it, can invent a tag, an exception or a machine, or hide one. So no signed command
  targets a tag or a condition: the console and `updraftctl` turn them into named machines, show those, and sign the names. Compliance was the server's word before too.
- **A machine can't tag itself.** A `tag.` fact in a report is dropped.
- **An exception can't become permanent or a pass.** It needs a reason and an end within a year, changes only a failure, is counted apart, and ends when the rule's test changes.
- **Forgetting deletes for good**, so it needs an admin's sign-in, and is in the server's record with that person's name.
  The machine has to join again with a new code before it can report.
- **Notes and reasons** are free text that viewers can read. The record says that they changed, not what they say. CSV files are readable only by their owner.

## Wake-on-LAN (design review, not an audit of the code)
- **New data, opt-in.** `report.wake` sends the hardware addresses of a machine's own network cards and a network name its owner chose. No IP address. They
  are kept apart from the facts: no rule, export, server record or command list repeats them, and only operators can ask for them.
- **A new signed action.** `wake` carries 1 to 50 hardware addresses and nothing else. It cannot name a destination: the agent sends to the broadcast
  addresses of its own network cards, UDP port 9, at most 100 addresses a minute, and only when its owner set `wake.send`.
- **A lying server** can name wrong addresses or a wrong sender. The operator then signs a packet that wakes nobody, or another machine that allows being woken.
- **Honest result.** The agent reports `sent`. Nothing confirms that a machine woke, except its own next report.

## Network boot (design review, not an audit of the code)
- **A new boundary.** An agent with `netboot` on is the DHCP server of a network: a mistake there takes addresses from
  every machine on it. Everything about the network belongs to the owner's config: the interface, the address, the range,
  the router, DNS and the iPXE binaries. None of it comes from a command. The agent refuses to start when the interface
  does not carry the address, when the range leaves the subnet or includes the address, and, for dnsmasq, in user scope.
  dnsmasq is bound to that interface only (`bind-interfaces`), serves no DNS (`port=0`), reads only the agent's config
  (`--conf-file`) and must pass `dnsmasq --test` first.
- **What a key can do.** A signed netboot names MACs, host names, files already in the downloads folder (pinned by
  SHA-256) and the answer files. A leaked key with that right can reinstall the listed MACs on the owner's lab network with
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
- **Which dnsmasq root runs.** The system's own, or a copy in a folder of root's (`updraftd protect-dnsmasq`). Homebrew's belongs to a person. The bytes a person is shown
  (path, size, SHA-256) are the ones written, and a program that loads libraries from outside `/usr/lib` and `/System/Library` is refused, because the copy would not protect those. The
  copy is never renewed silently. It is as good as the file was when it was made. A path the owner names is not checked, only warned about.
- **The boot helper.** With it the agent needs no root. The helper is a root service that takes orders from a program that is not root, so it takes few:
  - The agent can name machines (MAC and host name, at most 64, all checked or the request is refused) and start or stop dnsmasq. It can't name a path, a file, a line of
    config or a network: those are in a file of root's that setup wrote.
  - The socket belongs to the account in that file, so no other can connect. Who does is checked again by the system's word (`ipc::Peer`), and it is one connection at a time. The agent in turn
    talks only to a helper that root serves (`ipc::ServerCheck`).
  - It has no HTTP, no keys and nothing of the fleet, and loads only the system's libraries (a test checks). Setup copies the program, the iPXE files and dnsmasq, and refuses a folder or config that others can change.
  - Setup reads the iPXE files with the rights of that account, not root's: a link in its folder can't publish a file it may not read. dnsmasq's lease file is always named, because the one it is
    built with lies in Homebrew's folder.
  - dnsmasq ends when the agent's connection closes, and with the helper when that is killed.
  - **What remains:** whoever controls that account decides what machines on that network start from. They need not sign anything: the agent's own process could serve other files. Setup and the
    docs say so.
- **Open points.** The helper was tested without root against a stand-in for dnsmasq. It has not run as an installed service, nor on Linux. dnsmasq's DHCP log is read only for leases, and its other lines are not reported. The QEMU checks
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
  the clear, and logs it on once to run the first-logon commands. Change it, or remove the account, after enrollment.
- **The agent on Windows.** `prepare-state` locks `%ProgramData%\Updraft` down to SYSTEM and Administrators before the
  config is written, and the `UpdraftAgent` service runs as LocalSystem. Its HTTPS trusts the Windows certificate store,
  and Schannel checks revocation best effort: a certificate that is revoked is refused, but one whose CA publishes no
  revocation list (lab and private CAs) is accepted, where Schannel would otherwise refuse every connection.
- **winget agreements.** A winget install accepts the package's and the source's agreements, because it runs unattended,
  and installs machine-wide (`--scope machine`), because the agent runs as SYSTEM.
  The grant that a person signed for the package is that consent.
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

## Rules from vulnerability records (design review, not an audit of the code)
- **The records are untrusted input.** They are read whole or refused, ids are limited to plain characters, and a version is written into
  a rule only when dpkg's or rpm's order (or semver's) accepts it. The finished text goes through the strict rule parser again.
- **Not signed.** OSV exports carry no signature; whoever can change the files can hide a vulnerability. Download them over HTTPS.
- **What a pass means.** Records without a fix, or with versions that cannot be compared, are not checked and are named each time. A
  package the agent cannot see, or a version without an order, is Unknown.

## Collected files (design review, not an audit of the code)
- **What a key can do.** Read the files the owner listed, and no others: the command carries names, not paths. This is the action
  that takes most out of a machine, so it is off by default and can be kept to few people, or to two at a time.
- **Links.** The agent may be root while a listed folder is not. It opens a file without following a link and refuses one with a second
  hard link. A parent folder that somebody swaps is followed: owners should list folders only administrators can write to.
- **The relay.** It stores sealed bytes (`crypto_box_seal`) and sees entry names, counts and sizes. The key pair comes from the
  signing key (HMAC-SHA-256 with a purpose), so the signing key is not used for two things. A leaked signing key opens every bundle
  sealed to it that somebody kept.
- **Not authenticated.** The relay can forge or withhold a bundle. The reader takes plain files one folder deep, checks them against
  the list in front, the command and the machine, and stops at 48 MiB.

## Restarts (design review, not an audit of the code)
- **What a key can do.** Restart machines whose owner set `restart.enabled`, inside the owner's window, after the owner's warning
  time. The command carries no time, and one that asks to override the window is refused when it is read. A leaked key can do it
  again and again: give `command:restart` to few people, or ask for two.
- **Who may put it off.** The user at the screen, on a socket made for that and nothing else, as with screen sharing; never past
  `defer_hours`, however often. On the main socket only an administrator can. Nobody can bring a restart forward there.
- **What is claimed.** The plan is saved before the machine is told to restart. Success needs a different boot id, or on Windows an
  uptime that began again: a changed clock is not proof.

## OS packages (design review, not an audit of the code)
- **The system's own updates.** `os_updates` is off by default and separate from `os_packages`. The command carries no names, sources or
  options: Apple's and Microsoft's tools decide what is offered, from the servers the machine is already set to use. The Windows script
  is fixed text without values. Licences are never accepted, a password is never asked for, and nothing restarts the machine.
  `softwareupdate`'s labels are passed on as separate arguments, and one starting with `-` refuses the whole list.
- **Holding updates back** (Windows) needs its own yes, `os_updates.hold`. A leaked key could use it to keep a machine without security fixes, so
  every hold has a last day within `max_hold_days`, the agent lifts it by itself, and `os.updates_held` and `os.updates_on_hold` show it to compliance
  rules. A key could hold again before the end: give `command:packages` to few people, or ask for two. KB numbers and
  dates are checked by the parser and reach the fixed script as environment variables. The agent undoes only values it wrote.
- **Named updates never install.** A package that is not on the machine stays off it.
- **A fix is a suggestion.** A fleet server can change a rule's fix, packages included, but it only fills in the form of a command. A person
  reads and signs it, and the grants and the owner's switches apply as to any push.
- **Change from the tray** opens the setup beside the app, on the folder and package the agent recorded, as the person at the screen; it asks for
  administrator rights itself.
- **What a key can do.** A leaked key with that right can install, upgrade or downgrade, as root, only the packages that
  have a grant; letting in another one needs the right `grant`. Removing stops with `remove: false`, and upgrading everything `upgrade: true`; that takes only what the machine's own repositories offer. It cannot add repositories or keys, or name a file: names and versions are plain words (no leading `-`,
  no trailing `-`, which apt would read as "remove"). Each is a separate argument, never run through a shell, from `/`
  as the working folder.
- **Planted tools.** apt, dnf, yum, zypper, rpm and dpkg are taken only from the root-owned system folders, which are
  also their whole `PATH`. Homebrew's prefixes, which their owner can write to, are used only for brew, and brew never
  runs as root.
- **One owner for each file.** An `.upkg` can't overwrite, move or delete a file of a system package, so it can't replace `sudo` or a library behind the package manager's back. That guards against
  mistakes, not against a package that means harm: it runs as root and could start a program that does it.
- **Holds keep updates away.** A version the policy names gets no security updates from the system until the policy moves on. The agent lifts only holds it wrote down as its own.
- **Removing takes only what was named.** The dry run comes first; an answer that can't be read removes nothing.
- **Facts, not verdicts.** A result is what the package manager says is installed afterwards. A failed health check on a
  package product goes back, and a version gone from the repositories is reported as `rollback-unavailable`.
- **Open points.** `package.<name>.version` is collected on the engine's thread
  with one query per allowed package at each telemetry report.

## Security posture facts (design review, not an audit of the code)
- **What it gives away.** Whether a machine's disk is encrypted, its firewall on, a restart or updates pending tells an attacker
  where to aim, and the fleet server stores it. So `report.posture` is its own opt-in: `report.telemetry` does not turn it on,
  and the facts are neither collected nor sent without it. They are single words and numbers: no paths, volume, user or
  package names, no tool output. The reason of an unknown is one of a fixed set of codes.
- **Read-only.** Tools run by absolute path in system folders with fixed arguments, no shell, a clean environment, nothing on
  stdin, 20 s and 1 MiB at most. Nothing elevates, prompts or changes a setting; what the agent's user may not read is
  `unknown` (`permission`). Nothing goes online by design (`apt-get -s`, `dnf -C`).
- **No false pass.** The parsers accept only answers they know in full, and a translated, cut-off or newer wording is `unknown`.
  The rule engine treats `unknown`, and any value that is not one of the fact's answers, as Unknown for every operator, so
  `!= "off"` cannot pass on it.
- **What the facts do not say.** They are the machine's own word: whoever controls it can lie. Linux disk encryption covers
  what `/` is stored on, not other volumes, swap or `/boot`. A running firewalld or ufw counts as on whatever its rules
  allow, and nftables counts by its default for incoming IPv4. Hardware disk encryption is not seen. A pending `0` is as good
  as package lists up to 7 days old; with dnf, one repository refreshed that lately is enough.
- **Open points.** The Windows part (COM, WMI, registry) has not been compiled or run, and a WMI call there cannot be cancelled when
  the agent stops. The Linux part has been tested on made-up files and tool output, not on a real machine. Whether every
  version of `needs-restarting` stays offline is not verified.

## Virtual machines (design review, not an audit of the code)
- **A new boundary.** An agent with `vms` on drives hypervisors as its user: it can make VMs, which use CPU, memory and
  disk, and start network-booted installs. Everything it may use is the owner's: the hypervisors, templates, networks
  (owner names mapped to each hypervisor's networks) and limits (number of VMs, memory, disk, CPUs). The system agent refuses
  (`needs-user`), also for VMs its own record names, with one exception: a Proxmox VE server. The agent only sends it requests with a
  token, and starts no hypervisor tool as root. What it may do there is the token's rights, so an owner who gives it a token of
  `root@pam` gives a leaked signing key as much of that server as the limits above allow, and a leaked config all of it.
- **What a key can do.** A leaked key can create VMs within those limits, on those networks, from those templates, and
  start, stop or delete only VMs this agent created. They are recorded by `.vmx` path or the hypervisor's id, never matched by name
  against VMs the owner made. Tart has only names, so a random mark in the VM's folder is checked before anything is done to it.
- **No injection.** Fusion's tools get every value as a separate argument. UTM's AppleScripts are fixed text, and every
  value reaches them through `on run argv`. Names, MACs and sizes are checked by the parser before any of it runs.
- **Deleting on VirtualBox** also deletes the disks a VM uses, so one with a disk from outside its own folder is refused.
- **A Proxmox VE server is another machine.** The agent holds an API token for it, in its config; whoever reads that has the token's rights, so
  the docs limit it to one pool, storage and bridge. It goes to the owner's address only, which is `https` or plain `http` on this machine's loopback: no redirect is followed, no proxy used, and an untrusted certificate is
  refused. It is in no message or log, and the results sent to the fleet server name neither the server nor its nodes. What the server answers is untrusted: bounded in size, and names, numbers and states are checked before use.
- **Proxmox VE over the network.** Its installer asks at one address, so whoever is on that network and knows (or guesses) a listed machine's MAC can
  read its answer file while the install waits: a password hash, public SSH keys, and the address of a script that names the agent's config, which may hold a code to join with.
  The other kinds hand out the same through `/boot/<mac>.ipxe`. Make that code for few machines and few days, and use SSH keys instead of a password.
- **`dhcp: proxy`** answers every PXE client on the owner's own network. It gives out no address and boots machines that no signed profile lists from their own disk.
- **`updraftd proxmox-setup`** runs as root and starts Proxmox's own tools with separate arguments. Names are checked first, and the agent's own
  config check passes before anything changes. The token goes into the config (0600) and into no output. It never puts a DHCP server on a bridge with a physical port, an address
  range in use, or a token another agent may hold. `--nat` turns IP forwarding on, which also lets other networks of that server reach each other unless its firewall says otherwise.
- **Numbers used again.** Proxmox gives a deleted VM's number to the next one, so the VM's hardware UUID is compared before anything is done to it. Between that look and the
  step itself somebody could still swap the VM; the time is one request long.
- **Nothing is fetched for a template.** Tart would pull an unknown name from a registry; only a local VM is cloned.
- **UTM's Automation permission** is the owner's to give, in macOS's own prompt. A refusal is reported as `automation`.
- **In the clear on the lab network.** The agent config that netboot serves to a new machine (`agent.json`, with the
  code it joins with, if you put one in) goes over plain HTTP like the answer files, under the profile's random token. Use a code for
  that many machines and few days: whoever reads it on the lab network can join in a machine's place, which shows as a code used up too early.
- **Any VM of the host** (`vms.copy_any`). Off by default and Protected, so a fleet can't switch it on. With it, whoever may sign VM commands can copy a VM the owner made and start the copy,
  so they get at all that is in it. The original is only read, must be off, and never becomes the agent's own. The names of the host's VMs are reported only while the switch is on.
- **VMs somebody else made** (`vms.manage_others`). Off by default and Protected. With it, whoever may approve VM commands can take over a VM that the agent's token may see, and then stop it, reset it or take it back
  to a snapshot, which loses what came after. Nobody can delete it by way of the agent: the agent refuses, and after `proxmox-setup --adopt` the token has no right to. That second lock holds only where the VM is
  outside the agent's pool and the token isn't one of `root@pam`.
- **Disk images** (`vms.images`, Protected). `qemu-img` reads them with the format the owner named, never a guessed one. Every file name in its answer has to be the image itself, which refuses backing
  files, data files and VMware extents elsewhere. `qemu-img` still parses a file from outside as the agent's user: take images only from where you would take an installer. Its messages are sent without paths.
- **Seed disks** may hold a password's hash or a code to join: readable by the agent's user only, and left out of copies.
- **QEMU's control socket** (`qmp` in the VM's folder) gives full control of that VM and lets QEMU read and write files as the agent's user. It has no password: the folder is open to that user only (0700).
  What comes back over it is parsed with a size limit, and the network is QEMU's own (`user`), so nothing from outside reaches the VM. The guest can reach what this Mac offers on its loopback address.
- **A copy is not its original.** The agent in a copied VM would have the original's key, and two machines would sign with it. It notices the new hardware UUID, deletes the
  key and takes an id of its own ([vms.md](vms.md#a-clone-is-a-new-machine)). The key is still on the copied disk until it is overwritten, so whoever may copy a VM may read what is in it;
  after a leak, revoke the original's certificate. The numbers of commands seen are kept, so an old command does not run again in the copy.
- **Open points.** Where the UUID can't be read (no root on Linux, a container, VirtualBox on Arm) a copy keeps the original's machine id and key.

### Pictures of VM screens (design review, not an audit of the code)
- **What a key can do.** See what is on the screen of VMs this agent made, on hosts whose owner set `vms.pictures`. It may show anything, such as
  a password in clear, and nobody at the VM is asked. A picture of the host's own screen is not possible this way.
- **Sealed like files.** The server sees the VM's name and the size, never the picture. The image waits in a folder only the agent's user can open, under the
  system's temporary folder, and is deleted once read. Only PNG and PPM are taken.
- **An image is input from outside.** The console decodes only those two formats, by name and not by guessing, and none wider or higher than 8192.
- **The VNC screen** a libvirt VM now has listens on a socket of the user's session, never on a port. Whoever is that user could already open the VM.

### VM snapshots (design review, not an audit of the code)
- **The same boundary.** `snapshot`, `revert` and `delete-snapshot` reach only VMs this agent created, by the recorded
  `.vmx` path or libvirt id, while `vms` is on, the hypervisor is still listed and `max_snapshots` is not 0. They may name a snapshot someone made
  by hand on such a VM.
- **What a leaked key gains.** It could already delete these VMs. New is a quieter harm: taking a VM back to a state
  before a security fix, or losing recent work, while it still looks healthy. The confirmation in the console and CLI
  protects against mistakes, not against a stolen key. The agent's log and the command's output name every revert.
- **A revert undoes replay protection in the guest.** The guest agent's highest serial is in its own disk, so after a
  revert it accepts again any command newer than the snapshot that has not expired, and the server offers it. Expiry is
  what bounds this: a day by default, an hour after `--snapshot-first`. The confirmations say so. Tokens and keys rotated
  since the snapshot go back too. With memory in the snapshot, random state may repeat. Not solved here.
- **Secrets at rest.** A snapshot with memory holds whatever the guest had in memory, in a file in the VM's folder, until it is
  deleted. It is never sent anywhere.
- **No injection.** Snapshot names are 1 to 32 of `a-z`, `0-9` and `-`, starting with a letter, so never an option or a path; they are
  separate arguments, without a shell. `vmrun`'s lists are read whole or not at all (the count must match the lines), so a
  hand-made name with a line break makes the list unreadable instead of adding an entry.
- **Fail closed.** An unreadable list, an unknown VM state or unknown free space changes nothing. UTM is refused rather than
  having its disk images changed behind its back.
- **Denial of service.** The number of snapshots, their space and the VM's whole folder are bounded when one is taken, with
  1 GiB kept free. A snapshot's disk still grows with the guest's writes, up to the size of its disk each time; an
  owner who needs a hard bound sets `max_snapshots` low or to 0.
- **Report data.** `vmsnaps.*` and `vmsnap.*` (under `vms` and `report.telemetry`) carry names the publisher chose, times, sizes and whether
  memory is included. Names made by hand and paths are left out, also from the tools' error text. A list of running VMs is read only to
  find this VM in it; other VMs in it are neither kept nor reported.

## Stopping, pausing and resuming work (design review, not an audit of the code)
- **What the new authority is.** A signed `job` command names an earlier command's id and one of stop, pause or resume.
  It is checked like any command (signature over the raw bytes, expiry, a strictly increasing serial, the target) and
  `report.commands` must be on. It runs nothing and opens no gate: it can only reach work the agent is already doing or
  holding for an earlier signed command on that machine; anything else is `no-job`. The id is a plain name of at most 64
  characters, checked by the parser, and the object may carry no other field.
- **What a leaked key gains.** Stopping or pausing what that key's own commands started, which it could already
  prevent by not sending them. It cannot reach work the owner started locally or the policy's own updates (an install
  matches only the id of the fleet command that asked for it), and cannot pause anything for more than 24 hours.
- **Never half done.** Stop is refused for what cannot be undone from the agent: a vendor installer, a self-update
  hand-off and a health check. A package install stops only before its next step, and then rolls back through the
  journal like any failed install. A running package manager or hypervisor tool is never cut off part-way (`not-stoppable`).
- **Pauses are leases.** A pause ends when its command expires and never later than 24 hours, so a forgotten pause
  cannot hold a machine's updates for good. It is not saved, so a restart ends it. While a script is paused its time
  limit stands still, which is what makes pausing worth having; the lease bounds how long that can stretch it.
- **Process control.** Pausing a script stops its process group (POSIX: the child is started in its own group;
  SIGSTOP/SIGCONT go to that group only) or the processes of its job object (Windows, unverified), never anything else.
  Stopping kills the same group, so a script cannot leave children behind; it could escape the group with `setsid`, as before.
- **Local control** (`stopWork`, `pauseWork`, `resumeWork`) needs an administrator or the agent's own user, like
  `cancel`; `work` (the list) is readable like `jobs`.
- **New report data.** `vm.<name>` and `vms.count` facts, only with `vms` and `report.telemetry` on, carry the names the
  publisher's commands gave the VMs and a last-action word; no ids, paths or MACs. `vms.on.<hypervisor>`, `vms.networks` and `vms.templates` add which
  hypervisor those VMs are on and the names the owner gave networks and templates, never what is behind them.

## Screen sharing, control and macros (design review, not an audit of the code)
- **A new boundary.** With `desktop` on, whoever has the right can ask to see a machine's screen, and with `control`
  or `macros` can act as the user at it. That is as much as scripts can do, as a different user, and more visible. Seeing, control
  and macros are off until an admin or the machine's owner turns each on. They are [everyday settings](central-control.md#settings), so a stolen server can turn them on too, and the question
  off, on a machine-wide agent; but it can't ask for a session, which takes a person's key. `locks` in `agent.json` keep them as the owner wants.
- **What a leaked key with that right can do.** With `ask` on: put a question on the screen of a machine whose owner turned this on.
  With an `ask: false` that counts (below): use the session or macro at once, under a banner, for at most `max_minutes`, until
  the screen is locked. With `unattended`: also at a locked screen, though a password is still needed to get past it. It also needs an operator's sign-in to reach the relay.
- **The tray app does not obey a socket.** It holds the permission to capture and type, so whoever it believes has both. (An
  independent review found that it believed anyone who answered on `<ipc_name>-desk`; this is the fix.) It asks the
  operating system who serves the socket before it sends anything: root for the machine-wide agent's name, this user or root for
  any other; on Windows the owner of the pipe, opened so that the server cannot act as the caller. The ordinary agent socket is
  checked the same way, by the tray app and `updraftctl`. What will happen is then read only from the signed command, which the
  app verifies again (signature, expiry, target), and each command id works once.
- **Same-user programs.** Those pass the check for an agent that runs as the user, and can change its config. So such an agent
  can never switch the question off, and the question says that a program under the user's account asks. "The system" means the
  machine-wide agent's own name, a server the operating system says is root (SYSTEM or an administrator on Windows) and, on
  macOS and Linux, a socket file owned by root: launchd is root and holds the sockets of a user's own jobs too. The app opens no
  file an agent names. **Left over:** on macOS a program of the user's can still make
  Updraft, which has Screen Recording and Accessibility, ask; it cannot answer. Code loaded into Updraft's process is up to
  the hardened runtime of a signed build.
- **Pipe rights (Windows).** Ordinary users may read and write the machine-wide agent's pipes, but no longer add an instance of
  them, which let them answer in the agent's place. Clients ask for exactly those rights.
  An elevated agent's pipe gives its owner nothing more either, as the owner may be a person whose other programs are not
  elevated. `tst_ipc_server` tries to add one from a process without administrator rights.
- **Inherited ports (Windows).** Programs started by a server got its listening socket too, and kept the port busy after it
  stopped. Sockets are no longer passed on.
- **What the relay can do.** Delay or drop. The console makes a one-time X25519 key and only its public half is in the signed
  command; the machine makes one too, and signs both with the session and its own id. Keys come from `crypto_kx`, one for each
  direction, and records are XChaCha20-Poly1305 with a counter that must be exactly the next, so a record that is missing,
  repeated, reordered or changed ends the session. A relay that holds everything back cannot keep a key pressed: the machine
  lets go after 4 s and ends after 12.
- **Posing as the machine.** The agent signs the handshake once per allowed session with the machine's own key, the one it joined with. The console takes
  only the key that a person vouched for, or one that follows from it by renewals; any other ends the session. A machine that **nobody has vouched for** is asked about: the relay
  sees the grant and could answer with a key of its own and show a picture of its choosing. Such a session sends no input or macro until the operator says
  that both screens show the same six digits, or compared the fingerprint with `updraftd fingerprint` on the machine.
  `ViewerSession` enforces it, not only the window. *They match* vouches for the key if the operator's account may, else it counts for that session.
  The name comes from the fleet server: a machine known here under another name is asked about again. The digits come from the shared secret: a relay cannot learn the
  machine's, nor try keys until its own match. An operator who presses *They match* without comparing gives this up.
- **Tokens.** The relay's sockets carry a ticket for one side of one session (made from a secret of the server), never a key or
  token. So the tray app of an ordinary user gets nothing but that one ticket. The relay only knows sessions
  whose signed command the server queued, takes one socket for each side, and has limits on sessions, connections, message
  size and queued bytes. Only the machine that the command names gets the ticket, with the answer to a report it signed.
- **Where the agent may be sent.** The relay's address is signed, and must be on the host of the owner's own `report.url`.
- **Local socket.** `<ipc_name>-desk` exists only while `desktop.enabled` is on. On a machine-wide agent every local user can
  reach it, and is hung up on at once unless they are the user at the machine's own screen (from the console device, logind's seat
  or the console session) or an administrator; each has at most 4 connections, and there are 16 in all. If the socket cannot be
  opened the agent runs without it and tries again. That user's own programs could answer for them: they already control that desktop.
- **The person is told.** The question names the account whose key signed, from the trust file, with Deny as the
  default and on silence. A program of the user's own that asks is shown as not verified. The banner is up before capture starts, on every screen (on macOS on every Space and over full-screen
  apps), comes back within a second if something hides it, and closing it ends the session. Starts, ends and refusals are in the machine's history and shown as notifications.
- **The system's limits stay, unless a person signed `desktop.unattended`** (below). Without it, nothing captures or controls the login window, a locked screen or UAC's prompt. The state is
  looked at before every picture and every step of a macro (on Linux it is at most about 300 ms old). A machine that cannot tell
  whether its screen is locked does not share it; that is every Linux desktop but GNOME and KDE, as other lockers do not tell
  logind. Wayland is used only through the desktop's portal, whose own
  dialog cannot be skipped by `ask: false`; restore tokens are in a 0600 file and dropped when refused.
- **Screens nobody sits at (`desktop.unattended`).** With it, a session shows and controls the sign-in screen, a locked screen and UAC's prompt, without a question. That is as much as a terminal
  as SYSTEM or root: whoever answers UAC's prompt can do anything. So it is a protected setting: a person with the right `protected-settings` signs it, for each machine; a stolen server or admin session can't. It is off by default, can be locked, and counts on a machine-wide agent only.
  - *Who runs.* The agent starts a helper as root or SYSTEM for one session. It gets a pass that is good once, by its environment or a file only root reads, and every word it says to the agent carries it: another program at the same
    socket, also an administrator's app, can't take the session or speak for the helper. The helper checks the signed command once more itself.
  - *What it reads.* The helper decodes input and compresses pictures with all rights. A mistake there weighs more than in the app, which runs as the user. The other side is the console the signed command names: the messages are sealed for its key, so the relay reaches none of that code.
  - *Nobody may notice.* At a sign-in or locked screen there is no banner. The history, the record on the server and, once somebody is signed in, the banner and the notification remain.
  - *What is left open.* When a session signed somebody in or unlocked the screen, the screen is locked as it ends. That is asked of the system (Windows: `LockWorkStation`, else disconnecting; Linux: logind; Mac: the login framework). A Linux desktop that does not listen to logind (sway without `swayidle`) stays open.
  - *Ctrl+Alt+Del.* Windows takes it only from a service, and only if a policy allows it. The agent sets `SoftwareSASGeneration` for the moment of the key press and puts back what was there.
  - *Windows' own protection of pictures* (DRM, `SetWindowDisplayAffinity`) stays.
- **Never kept.** Pictures are not written to disk or logged. Typed text is counted, not recorded.
- **Limits against a hostile other side.** The viewer keeps at most 64 undecoded packets and 160 MB, and then ends the session. The
  machine answers nothing while its own queue is full. The relay gives a session a place only once its command is queued, and
  refuses commands that expire more than a day ahead.
- **Open points.** If the Updraft app crashes or is killed by force, a key it held for the operator can stay down on Windows and X11. On X11 a release the
  server refuses is not tried again. The ordinary agent socket has no limit on connections (the desktop one has).
  The fleet server can hold back a pushed macro until it expires (15 minutes by default). A macro's text is signed but not encrypted, so the fleet server can read it,
  as with scripts. On Wayland the person's own input cannot pause a macro. Where the portal takes typed text by its own calls
  (no libei), a character the layout lacks is left out by the desktop without an error. The real capture and input backends have
  not been tried on real machines, nor has the relay been tried under load.

## Services, processes and the log (design review)
- **Less than a terminal, and still a lot.** With `manage.control`, whoever holds a key that may sign `manage` can stop any service of the machine that isn't Updraft's or the system's: a denial of service,
  and a way to switch off other protection. It runs no program of the operator's choosing. Without `control` it only reads, but command lines and logs often hold secrets.
- **`manage.enabled` and `manage.control` are everyday settings**, like `scripts` and `terminal.enabled`: the fleet server may switch them on, and each session still needs a person's key.
  `"locks": ["manage"]` keeps them as they are.
- **Names, never commands.** The console sends a typed request: an action from a fixed list and a name or a number. The agent looks the name up in the system's own list first and starts the tools by absolute
  path with separate arguments, after `--` where they take it, so a name is never read as an option or by a shell. Every message is parsed with limits; both parsers are fuzzed.
- **Nothing is trusted because it came through the relay.** The handshake is that of a terminal with a use of its own (`SessionProof::Use::Manage`), so neither can be replayed as the other. The machine checks
  `control` for every action, not only the window.
- **Memory and traffic are bounded.** A search returns at most 2,000 lines, a line at most 4,000 bytes, and the machine sends no more than 256 KiB that the console hasn't taken. Lines that come faster are counted
  and left out. A search stops after 45 seconds, so it can't keep a machine busy for long.
- **Text from the machine is untrusted**: it is plain text in the console, and control and direction characters are made visible.
- **What stays:** a person at the machine is told, not asked. What was read is not recorded, only that somebody looked.
- **The agent's own history** leaves out lesser messages from the start (`log.level`), but never who did what: a session, a command and its refusal, an install, a changed account, a new trust file.

## Terminals (design review)
- **The widest thing that can be turned on.** With `terminal` on, whoever holds a key that may sign it has a live shell as the agent:
  root or SYSTEM on a machine-wide one. `scripts` allows the same rights, one signed and recorded script at a time; a terminal's
  contents are recorded nowhere, only who, when, how long and how many bytes. It is off by default and a setting of its own. An admin can turn it on from the console, and so can a stolen server; opening one takes a
  person's key all the same. `"locks": ["terminal"]` keeps it off.
- **What a leaked key with that right can do.** Open a shell on every machine whose owner turned this on, if the thief can also reach the
  relay with an operator's sign-in. The key's holder can choose the relay's address only within the host of
  the owner's own `report.url`.
- **Two people.** Where `require_cosign` names any action, the agent opens no terminal at all: a shell could do the same alone, and edit the agent's config.
- **Nobody is asked.** The agent runs the shell itself, also where nobody is logged in. The Updraft app says so afterwards if it runs.
- **The relay and posing as the machine.** The handshake, the sealed records, the machine's key and vouching are
  screen sharing's (above), in one library (`libs/sealed`). The signature names its use, so one made for screen sharing is not taken for a
  terminal, and the other way round. Until the operator has compared the key of a machine nobody vouched for, the console sends nothing but pings and the shell is not
  started; `terminal::ViewerSession` enforces it, not only the window. On a machine without a person the fingerprint is the only
  thing to compare: the window gives no six digits to read.
- **Its end.** The shell gets a session of its own. At every ending, a lost connection included, it is hung up on and then
  killed with what runs in front; on Windows a job object ends everything started in it. On macOS and Linux a program that
  was put in the background can go on, as with SSH.
- **The machine's output is untrusted.** A compromised machine must not reach the operator's computer. Fuzzing with the address
  sanitizer found that libvterm 0.3.3 loops for ever on a repeat sequence with nothing to repeat, writes past its state with
  more than 16 parameters, and aborts or reads out of bounds when margins or a saved cursor lie outside a new size. So
  `terminal_screen::Guard` hands it only whole sequences within fixed limits, takes titles out itself and drops device control and
  clipboard strings, and both cursors and the margins are put in range before every resize. Titles lose control and direction characters, follow the machine's
  name in the window's title and are capped. History is capped at 10,000 lines.
- **Pasting.** Control characters are removed, so pasted text cannot end a bracketed paste. Text with a line break is shown first.
- **A flood** is held up at its source: each side sends at most 256 KiB the other has not dealt with.
- **Open points.** A second person cannot watch. A
  message to a machine that cannot answer (an older agent) just runs out. The terminal emulation is a C library that parses untrusted input inside the console's own process.
  Tried for real: the agent as root on Linux over TLS, in a container, and as SYSTEM on Windows with the console on another computer
  (PowerShell and cmd). Not tried: the installed Windows service, a root agent on macOS, and the shells of WSL.

## The live channel (design review, not an audit of the code)
- **Hints only.** `/v1/live` and `/admin/live` say which topics changed and carry no command or data, so a hostile server gains one thing: it can
  make an agent report sooner. The agent limits how often a hint may do that and waits longer after hints that led to nothing.
- **What the server learns.** An open line shows when a machine is on. `report.live` is off by default and needs `report.commands`.
  The clients for old systems ask every few seconds instead, as soon as they take commands: their owner has let the fleet act on them already, and "on" is all it adds.
  Such a question is sealed like their reports and leads to a check at most. The same hint counts again only after a minute, then later and later.
- **Who may listen.** An agent signs with its machine's key, a console needs a sign-in; both go in headers. The console's topics tell a viewer that something
  changed, not what. The line ends with the sign-in or the account, and does not count as use of it.
- **A machine hears only of itself.** Which machine it is comes from the signature, not from what it says.
- **Limits.** 5000 lines at most, and at most half of the process's file descriptors; one unread message per line; 32 KiB per message from a client.
- **The relay without a WebSocket.** The same tickets on every request, one client per side (another gets 409), 1 MiB per request, 4 MiB waiting per
  side. The link id only tells one client's attempts apart and is no secret: without the ticket it is worth nothing. Messages stay sealed end to end, and the ends notice one that is
  missing, repeated or out of order.

## Vendor installers (design review, not an audit of the code)
- **Widened trust.** The agent can now run a vendor's code as its own user. The signed manifest names the file by SHA-256 and size, so a hostile
  relay or host cannot swap it, but a leaked key with that right can now make agents run an arbitrary installer, not just a `.upkg`.
- **Gates (fail closed).** A grant, signed by a person with the right `grant`, must allow the vendor's installer for this product and name every download host (including redirects) and any
  licence. A manifest alone never makes an agent run an installer. `external_installers.enabled` is on by default since grants exist; an owner can turn it off and lock it.
- **Without a grant (opt-in, decided by the owner).** `external_installers.without_grant` drops that gate for the products a machine's own settings name. It is off from the start and protected, so the server can't switch it on.
  Where it is on, a stolen key that may release is enough for a vendor's code to run as root or SYSTEM, together with one for the policy, which the server's service account has. Hash, size, a named `signer`, recalls and `external_installers.enabled` hold as before.
  A withdrawn grant still blocks, also when whoever signed the withdrawal has gone, but only on a machine that has the catalogue, and only while that lists it: a stolen server can hold it back, or publish a newer one without that package.
- **What this moved.** The consent used to be in each machine's own file and is now central. A stolen key with the right `grant` lets software in on every machine without such a lock, together with one that may release and one for the policy.
  A stolen server can't: it signs the catalogue, not the grants, and an older grant than one seen is refused. It can hide software, change texts, and offer what is granted.
  Since software can be assigned, it can also install granted software on any machine without such a lock, and take that away from what people may remove (`tst_stolen_server`).
- **The portal's socket** ("Get software") is open to ordinary users of a machine-wide agent. It takes package ids and a note, nothing else; versions, files and permissions come from signed documents, and each user may hold only a few connections.
- **Execution.** Re-hash before launch, argv array without a shell, scrubbed environment, private working dir, timeout, 1 MiB output tail. A
  declared signer that cannot be verified (Linux) refuses the install. On Windows `WinVerifyTrust` checks the embedded signature and the whole chain's
  revocation, and the certificate's name must be exactly the manifest's; if revocation cannot be checked, it refuses. Pinned downloads never carry the update source's `Authorization`.
- **Applications from a disk image.** The image is opened by the system's `hdiutil`, read-only and hidden, after size and hash were checked; so the system's file system code sees a file only the publisher could have named.
  Nothing on it runs. The copy is what gets checked (`codesign --verify --strict`, with a Team ID also the team and Apple's notarization), not the image. It belongs to root when root
  installs it, nobody else may write to it, and set-user-ID bits are taken off. Only an application with the same identifier is replaced, by swapping the two in one step. No licence is agreed to for anybody.
- **Fixed on the way:** the signer check used to compare only the Team ID that `codesign -dv` prints, which it prints for a broken signature too. It now demands a valid signature by that team.
- **The packager** (`libs/packager`) reads files that may be hostile, on the publisher's computer: program headers, version resources, installer descriptions and file names are parsed as
  untrusted and fuzzed (`tst_fuzz_packager`). Archives are unpacked by the system's `tar` and `unzip` into a private folder; one with links that lead out of it is refused. It starts nothing it is given. The signing key
  is handed to the job that signs one release; none of it goes into settings, the release or a message. Names and paths go into the install script quoted, so a file name can't add a command.
- **Open points.** Rollback of a vendor install exists only if its manifest gives an uninstall command (a `.dmg` needs none), which runs with the same gates as an install. A vendor installer is still the vendor's code: the hash proves it is
  the file the publisher meant, not that it is safe.

## Updraft's own updates without a fleet (design review, not an audit of the code)
- **What is trusted.** One root certificate, built in (`HomeFleet`). GitHub is a relay as before: whoever takes over the repository can hold versions back, not make one. **Whoever has the approval key
  can run code on every computer that said yes**, as root or SYSTEM where the agent runs so. It is one person's key, on their Mac; the root key is offline and can end it (`updraftctl cert revoke`).
- **Asked once, off until then.** `OwnSetup` checks trust file, policy and catalogue against the root before it writes anything, takes it back when the agent doesn't start, and never touches an `agent.json` that says something. No reports, commands or scripts are switched on.
- **The token** (while the repository is private) can read the source code. It is in `agent.json`, for its owner only. The window passes it in a file only this person can read, with its SHA-256, which `updraftd` removes as it reads it; it is never an argument, in a log or in the history.
  Programs of the same person could read that file while an administrator's prompt is open, as they could read the keyboard.
- **A public repository.** The agent tries without the token only when GitHub refuses it, or once a day, and drops it only when the signed files can be read so. What it fetches is checked the same way.
- **Joining a fleet** replaces the built-in root, its source, the token and the kept serials together. No other root can be replaced like that.
- **Windows Installer.** An approved `.msi` is checked like every release and run by `updraft-swap` as SYSTEM. An older one is refused by the package, too; the previous one is put back only when the new agent doesn't start.
- **The Mac's apps** belong to the person who installed them, so that person's programs can change them, as any app they install. An agent that runs as root starts none of them from `/Applications` as root.
- **The one-file setup for Linux** unpacks its wizard into a new folder only this person can read. The part that runs with an administrator's rights checks the package against the SHA-256 the wizard saw.

## The clients for old systems (design review, not an audit of the code)
- **Same rules, less protection.** Signatures over the raw bytes, a serial that never goes back, the grants and a second look at the
  file's hash right before it runs are the agent's own code. The systems below are not supported by their makers: an attacker who is already on one needs no help from Updraft.
- **Who may change the settings.** On Mac OS X root refuses to work unless only root can change the folder, the settings and the client. On Windows 2000 to 7 an administrator refuses
  in the same way. Windows 3.1 to Me and System 6 to Mac OS 9 have no permissions, and on Windows NT 3.x and 4 nothing is checked: anyone at the computer decides what runs.
- **The screen of an old Mac OS X** is seen by a helper in the person's session (`ScreenHelper`, `FarScreen`). Root starts it only when nobody but root can change it or a folder above it, and it gives root's rights back before it does anything else (`ScreenProgram::becomes`, which also checks that they don't come back).
  It inherits two files, its line and a memory for pictures without a name on the disk, and a clean environment. Whoever takes the helper over has what the person's own programs have, and can show the viewer a false picture; the client takes only known words, bounded lengths and sizes from it (`tst_far_screen`).
- **Their installers.** The check sums in `SETUP.EXE` and Updraft Installer find damage, not a forgery: whoever can change the file can change them. Get it over HTTPS and compare it with `SHA256SUMS`. A `config.jsn` beside them is offered with the fleet's fingerprint, never taken unseen; the `.pkg` for Mac OS X takes none.
  On NT, `SETUP.EXE` and the `.msi` leave the client's folder to administrators and the system only, because its service runs what is in it. Not tried on NT.
  The `.msi` that updates a client is checked like every release and run from a copy in that folder. No installer makes a key.
- **HTTP and gopher.** These systems cannot do today's TLS, so what arrives is treated as if anyone had written it: nothing is parsed before its signature is right, nothing runs before size and SHA-256 are.
  An attacker on the way sees what is fetched and can hold updates back until the policy expires, or answer a **new** installation with an older policy that was once valid: set `min_policy_serial` there. The answer's
  head is limited to 16 KB, the documents and files as ever, and the time by an average speed (`tst_legacy_network`, `tst_fuzz_legacy`). The agent has no gopher and does not need it.
- **Publishing from the console** (`publish::PolicyPublisher`): the policy is verified against the signer's public key before it is sent and read back afterwards. A published policy with
  a higher serial, or another one with the same serial, is not replaced. The GitHub token is in the system's secret store, one per API address, and is sent only to https addresses (or this computer).
  Not closed: two people who publish within the same second, because the check and the write are two requests.
- **The fleet server's update folder** (`--updates`, off by default) is read without a token, as any mirror of it would be. `UpdateFolder::find` is the one door for all ports: allowed are policies and files of
  releases, by names without `..`, separators, colons or a leading dot, whose real path is inside the folder; never `.key` or `.pem` (`tst_update_folder`, with random requests). Each old-style port serves nothing else.
  Gopher connections are limited in number (128, 16 per address) and time.
- **Uploads into that folder** (`--updates-upload`, off by default; `Repository`) begin with a manifest whose signature must count for the right `release`. Only the files it names are taken, each up to its signed size, into a hidden
  folder; they are moved into place when their SHA-256 is right, the manifest last. Names go through the same check as what is handed out. A published release can only get more systems, never other files, whoever signs it. Operators and admins
  may upload, because the signature decides; removing a release and uploading pictures need a person's admin account. The folder's size, the disk's free space and the number of waiting uploads are limited (`tst_repository`).
- **Releases the server fetches from GitHub** (`ReleaseFollower`) go through the same door as uploads, after the same check of the signature. The repository is in the grant a person signed, so a stolen server or admin session can't
  name another one. The manifest and its signature are read first (at most 1 MiB and 64 KiB); nothing else is fetched before they count, are for the package of that grant, and the grant still counts. Files come in pieces of 4 MiB, each up to its signed size.
  The token is in the server's database, like the mail password, and in no answer, log or audit entry; it goes only to the API's own origin, never to where the files are. That address is set in the server's file or its options, never from the console, and has to be
  https (or this computer). An admin can replace the token without a fresh code: that brings in nothing that isn't approved (`tst_release_follower`).
- **Pictures** come from programs and files nobody checked (`libs/pictures`, `packager::AppPicture`), on the computer of whoever publishes. Sizes are checked before anything is decoded; PNGs are read by libpng; `.ico`, `.icns` and program resources by bounded readers
  with mutation tests (`tst_pictures`). Machines take only a PNG whose frame is small enough and whose hash is in the signed catalogue. Old systems get a bitmap of one fixed size, with nothing in it to parse.
- **The clock** decides whether a policy has expired. Whoever can set it back can keep an old policy alive, but not one with a lower serial.
- **One key, not made by chance.** These systems have no random source fit for keys. The machine's key is worked out from the secret half of its code, and later ones from the one before and randomness that the server sends, encrypted. The build fails if any other
- **A server by the code alone.** Where the trust file doesn't list the server, the code of an old system vouches for it: a check value over account and key, made with the code's secret half, which the server never sees. Nobody in between can put another key there. Whoever makes the code takes the key from the server they are signed in to, so a server that was stolen before can name itself, which it could do anyway. Such a key may approve nothing. The trust file wins: once it lists or revokes the account, the code's word counts no more.
  key-making code gets in (`check_no_keys.py`).
- **Reports over plain HTTP** are encrypted and signed (`SealedPost`). An onlooker sees which key talks to the server, when, and how much. There is no forward secrecy: whoever gets hold of the machine's or the server's private key can read what was recorded.
- **A line that stays open** (`LineProof`, `DeskWire`, `HttpSide`) is opened by a sealed request, whose number never comes again. The messages on it are encrypted between machine and console, so the line has no encryption of its own: an onlooker sees sizes and times, as with requests. A proof every 5 seconds over the numbers and bytes both ways tells whether the same two ends are still there. Who is in between can end the line, which costs speed, and can put a message in for at most 5 seconds: the session's own encryption refuses it and ends the session (`tst_relay_link`, `tst_old_desktop`).
- **Anyone at the computer can copy that key** on Windows 95 to Me and Mac OS 9, which have no file permissions. It speaks for that one machine. On Windows 2000 to 7 and Mac OS X only administrators, the system and the account that made it can read it. The same goes for `config.jsn` as long as the code is in it.
- **Archives and disk images.** They are opened only after signature, size and SHA-256 were checked. The StuffIt reader is our own code (`libs/stuffit`): it takes sizes, names and offsets as untrusted,
  allows no path separators, `..` or links, writes only new files below one empty folder, stops at 20,000 entries or 2 GB, and is fuzzed (`tst_fuzz_legacy`, also run with memory checks). A disk image is opened by the
  system's `hdiutil`, read-only and hidden, and so by the system's own file system code. What is installed belongs to root, nobody else may write to it, and set-user-ID bits are taken off. Something else under
  the same name is never replaced, and no licence is agreed to for anybody.
- **Scripts as root.** The hourly job on Mac OS X runs published scripts as root, with a clean environment, in a session of their own.

## Fleet server accounts and sign-in (design review, not an audit of the code)

Accounts ([accounts.md](accounts.md)) are the only way in: the admin token that everyone shared is gone, with its switch, its option and its key in `server.json` (an old one is refused, not skipped). They decide who may use the fleet server's admin
API, and who may have the server sign (above). No agent sees an account, a role or a session.

- **One door.** `AccountsApi::admit` checks every `/admin/` request against one table before a handler runs; what is not in the table is
  refused (`tst_accounts_api::everyEndpointAgainstEveryRole`, `everyPathInTheSourcesIsInTheTable`).
- **Passwords.** Argon2id (64 MiB, 3 passes) on one worker with a queue of 16, at most 4 for one address, so sign-ins can neither
  exhaust memory nor hold up other requests. An unknown name, a disabled account and a wrong password take the same path and get the same answer.
- **Guessing.** Limits per address, per account and per known device, taken before the work and given back on success. The account limit
  alone would let a crowd lock its owner out, so an address that took no part keeps three tries and a known device ten. All such newcomers
  together get 100 tries an hour, and an IPv6 /48 has a limit of its own. The price: a very large crowd can keep the owner off a **new** device while
  it lasts, never off a known one, whose hashing also has reserved places and goes first.
- **Code steps** are at most five per account, and each has a row among the account's sessions under a method that opens nothing, so whatever ends
  those ends it, also from the local command's process.
- **Codes.** TOTP steps and recovery codes are used up by one conditional statement, so two requests cannot share one.
- **Sessions.** 32 random bytes, stored as SHA-256, only in the `Authorization` header, refused over plain HTTP except from loopback (by
  the socket's address; `X-Forwarded-For` counts only from a proxy in `trusted_proxies`, and `X-Forwarded-Proto: http` from one is refused). A web page cannot sign in: a request with an `Origin` is refused. The console's polling does not keep a session alive (`tst_session_quick::anUnattendedConsoleSignsOut`).
- **Switches fail closed.** If the database cannot say whether company sign-in only or a required second factor is on, the strict answer counts.
- **No way to lock everyone out.** Each change runs in a transaction that first writes a guard row and is undone if it would leave no enabled
  admin with a password. The same code serves the API and the local command.
- **No token without a session** opens anything, also on a server that has no accounts yet (`tst_accounts_api::aTokenWithoutASessionIsRefused`). The first admin is made on the server's machine. `updraftctl` takes a session from `UPDRAFT_FLEET_SESSION`; it ends like every other.
- **One fleet server cannot use a sign-in meant for another.** A hostile server could pass each step on to a real one. The redirect path carries a tag
  of the server's address, which the provider enforces: it sends the browser there and nowhere else, and redeems the code only for the same redirect.
  The verifier carries a digest of the address too, and the client checks the challenge and redirect in the address it opens. Those two checks alone are
  not enough: the hostile server can send a page of its own that passes them and then sends the browser on with other values
  (`tst_sign_in_client::aHostileServerGetsNoSessionElsewhere` plays all three ways). It depends on the provider comparing the redirect when a code is redeemed, as RFC 6749 section
  4.1.3 requires. Registering it exactly also keeps a hostile server from redeeming a code itself.
- **Company sign-in.** The server redeems the code: a client secret stays on it. PKCE ties a sign-in to the program that started it, `state` works
  once, and the listener on 127.0.0.1 answers only the request that carries it. The key, not the token, decides the algorithm (RS256, ES256), and
  the signature is checked before the claims are parsed, with OpenSSL. People are matched by issuer and `sub` only.
- **Losing access at the provider** takes at most `session_minutes` (default 15): after that the session opens nothing until the provider
  confirms the person. The refresh token is sealed under a key made from the session's token itself. (At first the key came
  from the token's SHA-256, which is what the database stores, so a copy of the database opened it. An independent review found that; `tst_sso::aCopyOfTheDatabaseDoesNotOpenTheRefreshToken`.)
- **What the client keeps** is in the system's secret store or in memory, never in a settings file.

Accepted, or open:

| Severity | What | Note |
|---|---|---|
| Medium | Authenticator secrets are readable in the database. | The server needs them to check codes, and a key beside them would protect little. The SQLite file is now limited to the server's account (0600); a copied database or backup gives an attacker the second factors, not the passwords. |
| Low | Of the real providers, company sign-in has met only Keycloak 26.8.4. | Tried: roles from groups, a refused group, a code used twice, a changed redirect address, another verifier, new signing keys (RS256 and ES256), renewal after a changed group and for a disabled person, renewal with one-use refresh tokens, sign-out. Not tried: a second factor there, a client secret, other providers. |
| Low | Behind a proxy that is not named in `trusted_proxies` all outsiders share one address limit. | One stranger can use up everybody's tries, and then only known devices get in. The server can't know the proxy by itself. |
| Low | Google does not register loopback redirects. | A hostile fleet server that knows the client id may redeem a code at Google itself and learn who signed in; it gets no session here. Not tried. |
| Info | On Windows the server asks for its port exclusively (`SO_EXCLUSIVEADDRUSE`), so no other program can share it. | The server suites pass on Windows; no attempt to share the port was made. |
| Low | Two or more IPv6 /48s, or a few IPv4 addresses, can keep the password queue's general places full. | A person on a new device is told the server is busy until they stop. One /48 gets at most 8 of the 12 general places; 4 more are kept for known devices. |
| Low | Limits, half-finished sign-ins and company sign-ins under way are kept in memory. | A restart forgets them, which gives a guesser a fresh allowance. |
| Low | An admin session can make another admin. | Changing one's own password or second factor asks for the password again; managing other accounts does not, but making, promoting or resetting an admin takes a fresh code. |
| Info | Passwords pass through JSON values that are not wiped. | Only the copy given to Argon2 is. |
| Info | Credential Manager and Secret Service code, and the tables on PostgreSQL, are written but were not run. | |

## AI clients and access keys (design review, not an audit of the code)
- **Drafts are no commands.** What an AI proposes has no signature and no serial, under an account name no key belongs to. The console and `updraftctl` read a draft with the parser the machines use and refuse one that
  holds anything they don't show; whoever signs makes a new command. A server that lies can put up drafts of its own, as it always could show anything: what is shown is what is signed.
- **Off by default** (`--mcp`), and over https or on the server's own computer only. A request with an `Origin` is refused, so no web page reaches it through somebody's browser.
- **A key is a password that lasts.** Whoever steals one can do what was ticked until it ends. It has an end date, is stored as a hash, starts with `updraft_key_` for scanners of leaked secrets, needs the password to
  be made, and can't make another key, account or session. The role is read at each request: a demoted or disabled person's keys follow at once.
- **`approve` makes the server sign for a program** (decided by the owner): off unless ticked, admins only. Stolen, it moves machines between released versions and changes unprotected settings, as a stolen admin session does. It runs no script and adds no software.
- **One way in.** A tool is turned into a request of the console API and goes through the same table of rights, checks and record. An argument becomes one path segment, so it can't lead to another address. A test fails for an endpoint that is neither a tool nor left out with a reason.
- **What is not solved:** text that others wrote (names, notes, help requests, output) can talk an AI into something. The limits are the ticks, not the AI's judgement. Commands need a person's signature, except from an automation account.
- **Automation accounts** (decided by the owner) give up that a stolen server runs nothing: whoever has the account's key can run scripts, as the agent, on the machines the root named for it, if their owners turned on `automation.enabled`, until it is
  revoked or 30 days are over. Machines enforce the limits, not the server: seven actions, named machines, no schedule, no second signature. They are in the shared parser and verifier, so the clients for old systems have them too.
  Without such an account nothing changes. A running script can still leave something behind on the machine, which revoking does not undo.
- **The server signs with one** only for an access key that an admin ticked `run` for. An admin's stolen session can't run anything with it, but can turn automation on again after a stop, and with the password make such a key. The limits per hour and
  per command, the vouches and Stop are the server's own: they hold against a client that went wrong, not against somebody on the server. Output opened by the server is shown as that; nobody else can check it.
- **Signing in on a page of the server** (`--mcp-sign-in`, off by default) gives a program less than a key can have: never `run`, 15 minutes at a time, and only at `/mcp`. The request, the consent and the store each refuse `run`.
  - The page has no scripts, can't be framed, and escapes everything. A step needs a word from the page and a cookie of the same browser, and a request from another site is refused; a stolen session can't consent, because the page wants a sign-in of its own.
  - It drives the sign-in the console uses, so limits, second factor and company sign-in are the same code. Its session stays on the server and ends with the answer.
  - Tokens are stored as hashes. A code works once, for 60 seconds, with the verifier of who asked; a second use, or a refresh token shown again, ends the connection. The company's refresh token is encrypted under the program's own, so a copy of the database can't use it.
  - The program's description is fetched only for somebody who signed in, over https, from public addresses only (checked at the socket, so a name can't change its mind), without redirects or a proxy. An address inside the network gets the same answer as one that doesn't exist.
  - **What stays:** a person can be talked into allowing a hostile program that has a harmless name. The page shows the host it comes from and where it goes back to; there is no list of allowed hosts. A program on the person's own computer can claim to be any other there.
- **An added signature counts for nothing.** An envelope may carry more signatures than needed. One of an automation account on a person's command is dropped, or it would be named as a signer and get the script's output.

## Pushing again (design review, not an audit of the code)
- **A repeated command is a new one.** The server gives back the old envelope; the console checks its signature over the raw bytes against the keys this computer
  knows, and its id against the one asked for, before it reads anything. So a server can hold a command back, but not put another in its place. The new
  command has its own serial, expiry and signature, and is asked about. A push to everyone or to a group goes to
  whoever that is now, and the question says so.
- **Reading an envelope needs the operator role** and is recorded, because a script's text is in it. Encrypted scripts can't be repeated.
- **`fleet init`** turns nothing optional on but the machine's name in its reports, and never writes over a file. **`fleet doctor`** only reads what the server has; it names the owner's setting but cannot change it.

## Updraft's own parts (design review, not an audit of the code)
- **Which programs are Updraft's is in the code** (`agent::OwnParts`): their folders, what has to be closed and which check follows. No manifest, policy or server can name another folder for them.
- **The same gates as for other software:** a grant by a person for each package, an approved policy and release, signature, size and hash. On a Mac the app's own code signature is checked, too, and an app with another identifier in that place is left alone.
- **A part is never put where it is missing** because a policy names it: somebody chooses or assigns it.
- **The window closes on the agent's word.** The word comes over the agent's own socket, and only makes a hidden, idle window end. The agent starts the program from its own folder again, with the rights of whoever is at the screen, never with its own.
- **A server set up in the console is updated by the person who owns it.** The agent, as root, never writes into that person's folder. The program is copied into a folder only that person can write to.
- **Copies of the server's database** have the same content as the database, so the same access: only the server's own account. The two last ones are kept, so data that was deleted since is still in them until two more updates.
- **On Linux the packaged server has an account of its own** that the system makes (`DynamicUser`), and its data in a folder only that account can read.
- **What stays:** whoever may approve releases and holds a grant for these packages decides what the agent runs as root. That is the same power as before, with the package `updraft`.

## Installers without the agent (design review, not an audit of the code)
- **The setup program in an `.exe` runs as administrator from the folder with downloads.** It loads DLLs from the system's folder only, and its C library, which Windows doesn't protect, by its full path before anything else (`apps/updraft9x/plain/Start.cpp`).
  Tried on Windows 11 with ten planted DLLs. It puts nothing executable into the folder for temporary files, except on Windows 95 to Me, where nothing is protected.
- **The file is untrusted input:** the list of files is read strictly and fuzzed (`tst_fuzz_plain_setup`). A path can't leave the folder, lead through a link or name a device, and the SHA-256 of all contents is checked before anything is written.
  The check finds damage, not forgery: only a code signature says who made an installer, and this one has none of its own.
- **The uninstaller trusts the list beside it**, which only an administrator can change in `Program Files`. In another folder it is as safe as that folder.
- **The program can't make keys** (`check_no_keys.py`), and nothing of Updraft but the uninstaller stays on the computer.
- **`.msi`:** `wixl`, `msibuild` and `msiinfo` of msitools are started with separate arguments in a private folder, and only for files the person chose. They are neither linked nor shipped.

## Files of machines (design review, not an audit of the code)
- **This is the agent's power over a disk, given to a person.** Mostly that is root's: reading reaches password files, writing can take the machine over. So it is off, `enabled`, `change` and `folders` are protected settings, and no service account or AI tool may send `files` or `file-job`. Automation may send `file-job` into [one folder](#builds-design-review-not-an-audit-of-the-code) and nothing else.
- **One class says what may be touched** (`files::Reach`), for the window, for commands and for the clients of old systems. Updraft's keys, settings and records are out of reach by the identity of the file, not only by its path, so a hard link or another spelling leads nowhere.
- **Links are never followed.** On POSIX each folder is opened from the one before without following links. Below a listed folder `files::Reach` refuses a way through a link, too: until 0.48 the client for old Mac OS X followed one that lay in there. On Windows and in the old clients it is checked by path, so whoever may change a folder on the way can swap it in that moment. They gain what the operation does, as the agent.
- **A file gets its name only when it is whole** and its SHA-256 fits. A new one is never executable. A replaced one keeps owner and permissions.
- **The server holds only what it can't read.** The content is encrypted once with a random key; the key, names and paths are in a letter for each machine, bound to the command and that machine. Each part is bound to its place, so parts can't be swapped or left out. The server can lose or hold back a file, and it sees sizes and times.
- **Names from a machine are untrusted:** cleaned of what this computer can't have, never opened by themselves, marked as from elsewhere, and shown as plain text.
- **What stays:** whoever may send `file-job` with `change` can do about what `run-script` can. Give the rights to the same people. And the sender's computer has in clear what it got.

## Builds (design review, not an audit of the code)
- **VMs without a person, inside a pool that a person approved** (decided by the owner). `vms.pools` is protected; template, network, size, number and time are all in it, and nothing outside of it is made. Automation accounts still may not use `vm`.
- **A job is a stranger's code.** It runs as a user without rights, in a VM that is deleted after it, on a network that reaches nothing at home but one address at most. The VMs of one network see each other. What is left is a flaw in KVM, and what the job does on the internet from your address.
- **Repositories decide who may run code there.** Updraft can't see whether a runner group is open to public ones; the guide says to leave it closed.
- **The GitHub key** may only manage runners. It is in the host's own file and never leaves it; a build VM gets a registration for one job, by way of Proxmox's guest agent, not in an argument or a log. Whoever is root on the host has the key and can add runners to the organization.
- **The pool deletes only what its record names**, by number and hardware UUID; a record that can't be read stops everything.
- **An old machine as a step:** whoever has the access key with `run`, or the fleet server, runs scripts on the machines granted for it. The folder limits files, not scripts. The key works outside of `/mcp` only where such a step needs it, and sees of commands only those that automation approved.

## Checked and fine
- Policies and manifests are signature-checked before they are parsed, and an unverified policy is never used as a fallback. Older serials, and changes made under the same serial, are rejected.
- Package size and hash from the signed manifest are checked after download, on a cache hit, and after a delta rebuild. An unverified delta base is harmless because the output is checked.
- Asset names reject `/`, `\` and `..`. Cache paths are built from config values and a version that matched the semver regex.
- The token is dropped on cross-origin URLs and redirects, https→http redirects are refused, there is no `ignoreSslErrors`, `github_api` must be https, and response sizes are capped.
- Package reader: entry paths are validated (no absolute paths, `..`, `\`, drive letters or control characters, no duplicates), links and special tar entries are refused, files are extracted `NewOnly` into a 0700 temporary directory, and there are total-size, entry-count and script-size limits.
- `Exec` uses argv through `QProcess` and never a shell. `EnvSet` snippets are single-quoted. launchd plists are written with `QXmlStreamWriter`. Firewall ops take an integer port and a protocol enum.
- `RMDir /r` refuses symlinks. `CopyFiles` refuses symlinked sources. Interpolation is single-pass.
- `cert root` and `cert request` refuse to overwrite a key and write the secret key with mode 0600. The token is not logged.
- The macOS osascript and Linux pkexec argument quoting is correct.
