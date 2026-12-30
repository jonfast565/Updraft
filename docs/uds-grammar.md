# UDS, the Updraft installer script language (M2 subset)

NSIS-inspired, line oriented. A script is **compiled per target platform**
(`updraftctl package --platform macos-arm64`; the [old systems](old-systems.md) are `windows9x-x86`, `windowsnt-x86`, `macosx-ppc`, `macosx-x86`, `macos9-ppc`, `macos9-m68k` and `riscos-arm`): `${IsWindows}`, `${Arch}`, `.windows`-style
suffixes and `File` globs are resolved at compile time, so dead branches vanish from the IR and
a macOS package never contains registry ops. `updraftctl lint` compiles for all three OSes.

## Lexical rules
- UTF-8 (BOM accepted), LF or CRLF.
- Comments: `;` or `#` at the start of a token (outside quotes) to end of line, and `/* ... */`.
- A trailing `\` joins the next line.
- Words are separated by whitespace; `"..."`, `'...'` and `` `...` `` quote a word (quotes are not nested).
- **Backslash is never an escape** (Windows paths). Escapes live in `$`-sequences inside
  string arguments: `$$` `$\"` `$\'` `` $\` `` `$\n` `$\r` `$\t`.
- Variables: `$NAME` (letters, digits, `_`; case-insensitive). Built-ins: `$INSTDIR $OUTDIR $TEMP $HOME
  $PROGRAMFILES $PROGRAMFILES64 $APPDIR $APPDATA $LOCALAPPDATA $PROGRAMDATA $DESKTOP $SMPROGRAMS $EXEDIR $PREV_VERSION
  $INSTALL_MODE $NAME $VERSION $PRODUCT $ACTIVATION`, general registers `$0-$9 $R0-$R9`, plus `Var`-declared names.
- **`$APPDIR`** is where this kind of application goes on the machine running the install, so one `InstallDir "$APPDIR/Acme Notes"`
  works everywhere. It follows `RequestExecutionLevel` like `$SMPROGRAMS`:

  | | `admin` | `user` (the default) |
  |---|---|---|
  | Windows | `%ProgramFiles%` (64-bit) | `%LocalAppData%\Programs` |
  | macOS | `/Applications` | `~/Applications` |
  | Linux | `/opt` | `~/.local/opt` |

  `InstallDir.windows`, `.macos` and `.linux` still override it. A script that mentions `$APPDIR` is format 3.
- Path arguments accept `/` or `\` as separators; both are normalised.
- `$SMPROGRAMS` is the Start Menu's Programs folder: the current user's, or all users' (`%ProgramData%\Microsoft\Windows\Start
  Menu\Programs`) under `RequestExecutionLevel admin`. On macOS it is `/Applications`; on Linux the user's (or, under admin,
  `/usr/local/share/applications`) menu folder. `$PROGRAMDATA` is `%ProgramData%`, `/Library/Application Support` on macOS and
  `/var/lib` on Linux.

## Preprocessor (`!` lines), resolved before parsing
`!define N [value]`, `!undef`, `!ifdef/!ifndef/!if a ==|!= b/!else/!endif`, `!include "f"` (relative to the
including file, must stay inside the include root), `!macro name p1 p2 ... / !macroend`,
`!insertmacro name args...` (params referenced as `${p1}`), `!error "msg"`, `!warning "msg"`.
Predefined: `${OS}` (`windows|macos|linux|haiku|riscos`), `${ARCH}` (`x64|arm64|x86`), plus `-D NAME=value` from the CLI.
**Resolution order for `${X}`:** logic keywords (`If ElseIf Else EndIf While EndWhile ForEach EndForEach`),
then built-in predicates (`IsWindows IsMacOS IsLinux IsHaiku IsRiscOS FileExists DirExists Silent`), then `!define`s.
Anything else is an "undefined constant" error.

## Header
`Product "id"`, `Name "Display"`, `Version "1.2.3"`, `InstallDir "path"` (+ `InstallDir.windows|macos|linux|haiku|riscos`),
`RequestExecutionLevel admin|user`, `Var [/GLOBAL] name`, `Page <welcome|license|directory|components|instfiles|finish|custom> [args]`
(shown by the setup wizard; nothing runs before a button says so, so a script that starts with `instfiles` gets a Welcome page first).

**Wizard branding** (all optional; each falls back to neutral art, so an installer never shows Updraft's own brand):

| Directive | What it sets |
|---|---|
| `WizardIcon "art/icon.png"` | the wizard's window icon and the logo in the header of its pages (square art works best, 128 px or more) |
| `WizardImage "art/side.png"` | the tall panel beside the Welcome and Finish pages; scaled to fill 150×380 (taller when the window is) and centre-cropped; use 300×760 or more for sharp Retina output |
| `WizardColor "#0F766E"` | the accent for the primary buttons, progress bars, focus frames and, without a `WizardIcon`, the neutral package in the header. It is made lighter or darker where it could not be read on the light or dark window, and so is the text on the buttons |

Image paths are literal, relative to the payload, and must stay inside it (`.png`, `.jpg`, `.jpeg` or `.bmp`). When the
payload is at hand (`updraftctl compile/package`) a missing file is a compile error. Each accepts an OS suffix
(`WizardImage.windows "…"`). Silent installs ignore them.

**macOS bundle id.** `MacBundleId "com.acme.studio"` (reverse DNS) is the `CFBundleIdentifier` that
`updraftctl macapp` writes into the setup app's `Info.plist` (`--bundle-id` overrides it).

## Prerequisites
```
Requires os "windows>=10.0.19041" "macos>=12" "linux"       ; any one of them
Requires desktop                                              ; not Server Core, Nano Server or a Linux without one
Requires diskspace 500MB [/dir "$INSTDIR"]                    ; B, KB, MB, GB, TB
Requires memory 4GB                                           ; 1 GB is 1,000,000,000 bytes, so a computer sold with 4 GB passes
Requires runtime vcredist-x64 "14.38" /installer "prereq/vc_redist.x64.exe" /args "/install /quiet /norestart"
Requires runtime dotnet "8.0"                                 ; also dotnet-desktop, aspnetcore, vcredist-x86/-arm64
Requires runtime "acme-engine" "2.1" /detect "acme-engine --version" [/installer ... /args ...]
Requires command "python3>=3.10" [/detect "python3 --version"]
Requires os "windows>=10.0.17763" /section SEC_FLEET           ; only for that part: elsewhere it can't be ticked, the rest installs
Requires check CheckGpu                                       ; a Function, read-only like a page's /validate
```
**When.** Setup checks them before the first op of a silent run and on the wizard's Welcome page, which lists every
unmet requirement (and every runtime it will install) and keeps **Next** disabled while one cannot be met. A silent
run with an unmet requirement installs nothing and exits with code **6**. `Requires check` functions may only read
(the compiler refuses one that writes, like `/validate`); when it fails, its error (for example from `Abort "message"`) is
what the user sees, otherwise "rejected by <Function>".

**Runtimes.** Known runtimes are detected without help: `vcredist-*` from the registry
(`HKLM\SOFTWARE\[WOW6432Node\]Microsoft\VisualStudio\14.0\VC\Runtimes\<arch>`), `dotnet*` and `aspnetcore` from
`dotnet --list-runtimes` (same major version, at least the minor). Any other runtime needs `/detect`, a command whose
output holds the version. The bundled `/installer` (inside the payload) runs only when detection says the runtime is
missing or older, as the first thing the install does. It is journaled as irreversible, like `Exec`, so a rollback
reports it instead of pretending to remove it; exit code 3010 or 1641 sets `$REBOOT_REQUIRED` to 1. Without an
`/installer`, a missing runtime is an unmet requirement.

**Sandbox.** In `updraftctl run --sandbox` nothing real is probed: `<sandbox>/sys/prereqs.json` describes the machine
(`{"os":{"version":"14.2"}, "free_bytes":…, "memory_bytes":…, "runtimes":{"dotnet":"8.0.3"}, "commands":{"python3":"Python 3.11.2"},
"installer_exit":{"vc_redist.x64.exe":3010}}`), and installers are only logged (`[sandbox] would run …`).

## Structure
`Section "Name" [ID] [/o] [/required]` ... `SectionEnd`; `Function name` ... `FunctionEnd`.
Callbacks: `.onInit .onInstSuccess .onInstFailed .onUpgrade .onDowngrade .onModifySuccess un.onInit un.onUninstall un.onUninstSuccess`,
and `un.<section id>` (see [Changing and repairing](#changing-and-repairing-an-installation)).
Order (install): `.onInit` → `.onUpgrade`/`.onDowngrade` (by `$INSTALL_MODE`) → selected sections → `.onInstSuccess`.
On any failure the journal is rolled back, then `.onInstFailed` runs. Uninstall: `un.onInit` → `un.onUninstall`
→ automatic removal driven by the install log → `un.onUninstSuccess`.

## Control flow
`${If} cond` / `${ElseIf}` / `${Else}` / `${EndIf}`, `${While} cond` / `${EndWhile}`,
`${ForEach} $v from to` / `${EndForEach}` (inclusive, step +1), `Goto label`, `label:`, `Call fn`, `Return`,
`Abort ["msg"]` (fail + roll back), `Quit` (stop now, keep what was installed).
Conditions: `a == b`, `!=`, `<`, `<=`, `>`, `>=` (numeric when both sides are integers), `V==`, `V!=`, `V<`, `V<=`, `V>`, `V>=`
(semver compare), `${IsWindows}`, `${IsMacOS}`, `${IsLinux}`, `${IsHaiku}`, `${IsRiscOS}`, `${FileExists} p`, `${DirExists} p`, `${Silent}`,
prefix `!`, combined with `&&` (binds tighter) and `||`.
Conditions that are constant at compile time are folded and dead branches are not emitted (they are still checked).

## Commands (M2)
| Group | Commands |
|---|---|
| Vars/strings | `StrCpy $v str`, `StrCmp a b [eqLabel [neLabel]]`, `IntOp $v a + - * / % b`, `Sleep ms` |
| Files | `SetOutPath d`, `File [/r] [/x pat] [/oname=n] src...`, `Delete p`, `RMDir [/r] p`, `Rename a b`, `CopyFiles [/r] src dst`, `CreateDirectory p`, `Chmod p octal`, `Symlink target link`, `MacApplication image folder`, `IfFileExists p [yes [no]]` |
| Text | `FileWrite p text [/append]`, `FileReplace p from to`, `WriteINIStr f sec key val`, `ReadINIStr $v f sec key`, `DeleteINIStr f sec key`, `JsonSet f path val`, `JsonGet $v f path` |
| Process/env | `Exec cmd [/words]`, `ExecWait cmd [$code] [/words]`, `ExecCapture cmd $out [$code] [/words]`, `ReadEnvStr $v NAME`, `EnvSet scope NAME val`, `EnvDelete scope NAME`, `EnvPathAppend|EnvPathPrepend|EnvPathRemove scope dir` (scope `user|system`) |
| UI | `DetailPrint msg`, `MessageBox type "text" /SD IDxxx [IDxxx label ...]` (**`/SD` is mandatory**: headless mode cannot answer) |

| System rules | `FirewallAllow program-or-name [/port N] [/proto tcp|udp]`, `FirewallRemove name`, `ScheduledTask name command [/trigger daily|logon|boot] [/at HH:MM] [/args "…"] [/user name]`, `ScheduledTaskRemove name` |

Firewall rules and tasks are journaled and undone on failure/uninstall. Native effect: Windows `netsh advfirewall` / `schtasks`
(behind `UPDRAFT_WINDOWS_SUPPORT`, untested); macOS `socketfilterfw` + a launchd plist; Linux `ufw` or `firewall-cmd`, and
systemd `.service` + `.timer` units. In a sandbox only the records/unit files are written and "would run" is logged.

## Custom wizard pages and languages
```
Var Edition
Var Telemetry
Page custom "options" "Choose your options"
  Field combo Edition "Edition" "pro" /options "free|pro|team"
  Field check Telemetry "Send anonymous usage data" "0"
  Field text  License "License key" /required /pattern "^[A-Z0-9-]{10,}$"
PageEnd
```
`Page custom "id" ["Title"] [/validate Function]`, then
`Field text|check|dir|combo|radio VAR "label" ["default"] [/required] [/pattern "regex"] [/options "a|b"] [/if CHECKVAR]`. Every variable must be
declared with `Var`. The wizard renders the page (install mode only) and checks each field as it is edited, with the problem under it; silent/headless runs use
the defaults, accept `--set NAME=VALUE` or `/PAGE.<page id>.<VAR>=value`, and fail with the field's message when a required or invalid value is given.

A field's default is script text (`"$INSTDIR/data"` expands); an answer the user typed or passed is data, and a `$` in it is
kept literally. Ops that write unit files, `.desktop` entries or shell shortcuts (`ServiceInstall`, `ScheduledTask`,
`CreateShortcut`, `RegisterFileAssoc`) refuse values with control characters and quote every word for the format.

On Linux `ServiceInstall` with `/start auto` also enables a new unit, so that it starts with the computer; one that is there already stays enabled
or disabled as its owner has it. `/account localservice` gives it an account that systemd makes (`DynamicUser`), which may write only in
`/var/lib/private/<name>`. `ServiceStop` puts a service that ran back to work when the install fails later.

`/validate Function` runs shortly after an edit and when the user leaves the page (and on silent installs, after the field checks). The function sees the
answers as `$VARS`; `Abort "text"` keeps the page open and shows the text, `Return` (or reaching the end) accepts it. A validate
function, and everything it `Call`s, may only read and compare: the compiler rejects any op that changes the system (files,
registry, Exec...), `MessageBox` and `Quit`, because nothing is journaled yet, it runs again and again, and on the GUI thread.
Checkboxes normalise to `1`/`0`.

`/if CHECKVAR` shows a field only while an earlier checkbox on the same page is ticked (fields can chain). A hidden field takes its
default and is not validated, in the wizard and in silent runs alike. `examples/integrated-app/` is a worked "Desktop
integration" page whose answers decide the shortcuts, the default app and a `config.json`, on all three OSes.

`LangString NAME lang "text" [lang "text"]...` defines a per-language constant read as `$NAME` / `$(NAME)`. The wizard expands `$(NAME)` in custom page titles and field labels; elsewhere in scripts `$NAME` is an ordinary variable. The run picks the
exact language (`pt-br`), then its base (`pt`), then `en`, then the first one defined. Language comes from `--lang xx` / `/LANG=xx`
or the system locale. Texts are literal (no variables; `$$` is a dollar sign). The wizard's own text is translated through Qt catalogs
(`de`, `fr`, `es`; machine-seeded, not reviewed by a native speaker).

## Shortcuts and file associations
`CreateShortcut link target [args] [/icon path] [/desc text]`: a `.lnk` on Windows (its folder is created and removed again when
empty), a `.desktop` entry on Linux, and on macOS a symlink when the target is a `.app` bundle (a `.command` script otherwise).

`MacApplication image.dmg folder` (macOS) copies the one application on a disk image of the package into a folder, because a
package can't hold the links inside an application. One with the same identifier that is there is replaced, unless it is open;
anything else of that name stops the install. Its own signature has to fit what it holds. Uninstall removes whatever version is
there by then, if it is still that application.

`RegisterFileAssoc .ext "command" [/desc text] [/icon path] [/progid Name] [/machine] [/mime type] [/bundleid id] [/default] [/policy]`

| | What it registers | `/default` |
|---|---|---|
| **Windows** | ProgId (default `<Product>.<ext>`, or `/progid`) with `DefaultIcon` and `shell\open\command`; `.ext\OpenWithProgids`; `Software\<Product>\Capabilities\FileAssociations` and a `RegisteredApplications` entry, so the app is listed in **Default apps**; HKCU, or HKLM with `/machine`. The shell is notified. `.ext`'s own default is set only when it is empty or already ours | Windows 10/11 let only the user choose a default app: the Finish page shows **Choose default app…**, which opens `ms-settings:defaultapps?registeredAppUser=<name>` (`registeredAppMachine=` with `/machine`); silent runs log the same advice |
| **Windows** `/default /policy` | IT mode, needs `RequestExecutionLevel admin`: writes `%ProgramData%\<Product>\DefaultAssociations.xml` (merged per extension) and points `HKLM\SOFTWARE\Policies\Microsoft\Windows\System\DefaultAssociationsConfiguration` at it. Takes effect at the next sign-in. **Refused** if the policy already names another file, so an organisation's own policy is never replaced | |
| **Linux** | a `.desktop` entry and, with `/mime`, the MIME type | sets `[Default Applications]` in the user's `~/.config/mimeapps.list` (always per user); the previous value is restored on uninstall |
| **macOS** | needs `/bundleid` and a `.app` target; registers it with LaunchServices. The app's own `Info.plist` must declare the type (`CFBundleDocumentTypes`); the compiler cannot check that | asks macOS to make it the default for the extension's type. Recent macOS shows the user a confirmation first: if they have not answered within 20 s the install goes on and the log notes that the change happens once they confirm. The previous handler is restored on uninstall (which may ask again). Apps in temporary folders are ignored by macOS |

Everything is journaled: a failed install rolls it back, and uninstall removes it (including ProgIds named `Updraft<EXT>File` by
older packages). Only a default the install set is undone; one the user changed since is left alone.

## License activation
```
Var LICENSE_KEY
Var EDITION
Page custom "license" "License"
  Field text LICENSE_KEY "License key" /required /pattern "^[A-Z0-9-]{16,}$$"
PageEnd
Activation "https://licensing.example.com/v1/activate" /page license /key LICENSE_KEY /out "EDITION|SEATS" [/timeout 20] [/offline deny|allow]
```
The URL must be `https://` (plain `http://` only for `localhost`/`127.0.0.1`); `/page` names a custom page, `/key` a text field on it
(not one with `/if`); `/out` variables must be declared; `/timeout` is 1–120 seconds.

**When.** The wizard checks the key when the user leaves its page ("Checking your license…"); a refusal keeps the page open with
the server's message, an unreachable server offers **Retry**. Silent runs (`--set LICENSE_KEY=…`) check it before the first op;
a failure installs nothing and `updraft-setup` exits with code **5**. With `/offline allow` an unreachable server (not a refusal)
lets the install go on with `$ACTIVATION` set to `offline`; after an approval it is `online`.

Activation runs for installs only. Updates applied by the agent and uninstalls do not ask the server again, so `/out`
variables and `$ACTIVATION` are empty there: guard anything that writes them with `${If} $INSTALL_MODE == install`.

**Protocol.** `POST` JSON `{product, version, key, machine_id, platform, language, nonce}`; `machine_id` is a SHA-256 of the
machine id and the product, so the same computer cannot be matched across products. The answer is `200` JSON
`{ok, message, nonce, values:{NAME: "value"}}`, which must repeat the request's random `nonce`. A setup program with a root certificate
(built in, or `--root`) takes it only as the text of an approved proof ([central-control.md](central-control.md)), by an account with the right `activation`. Only `/out` names are taken from `values`, and the
server's values replace anything given with `--set`. Redirects are not followed; answers over 6 MB, HTTP errors, unreadable or
not approved answers are refused.

**Freeing the seat.** `Activation … /deactivate auto` (or `/deactivate "https://…/v1/deactivate"`) gives the seat back
when the program is uninstalled. `auto` takes the activation URL with its last `activate` replaced by `deactivate`.
The install record keeps only the key's SHA-256 and the URL, never the key itself; the uninstaller `POST`s
`{product, key_sha256, machine_id, nonce}` and checks the approved answer like an activation. It is best effort: an
unreachable server or a refusal adds a warning to the uninstall, which still succeeds. The server's
`/v1/deactivate` is idempotent (freeing a seat that is already free answers `ok`).

**The key is never logged.** Every log path (the wizard's activity log, `--log`, `--verbose`, error text) shows it as
`ABCD…WXYZ`, even where the script itself prints `$LICENSE_KEY`.

**Server.** `apps/updraft-activation-server` is a working server for this protocol (one executable). It approves with a service account of its own:
```
updraftctl cert request licences --key-out signing.key --out licences.csr      # on the server
updraftctl cert issue licences.csr --fingerprint … --service --may activation ...              # where the root is
updraft-activation-server --port 8443 --data licenses.json --approval-key signing.key --trust trust.json --root root.pem --admin-token-file FILE [--tls cert.pem --tls-key key.pem]
```
`--trust` is the published trust file, with `trust.json.sig` and `roots.json` beside it; it is read again for each answer, so replace it when a new one is published.
Its certificate ends after 90 days like any other: renew it, put the new key in `signing.key` and restart. It refuses to start with a key whose answers installers would refuse.
Keys have an edition, a number of seats, an optional expiry and product, and extra `values`; a computer that activates again
uses no new seat. The admin API (`Authorization: Bearer TOKEN`) adds, lists, revokes and deletes keys
(`/admin/keys[/KEY[/revoke]]`), lists and frees activations (`/admin/activations[/KEY[/MACHINE]]`), resets state
(`/admin/reset`) and, for tests, makes the next answers misbehave (`/admin/fault {mode: reject|delay|drop|http500|garbage|badsig, ms, count}`).

## Changing and repairing an installation
`updraft-setup --modify DIR` (Add/Remove Programs' **Change**) opens the wizard at its Welcome page in *change* mode,
then Components with the sections that are installed now; unchecking one removes it, checking one adds it.
`updraft-setup --repair DIR` installs the same version again with the recorded components and answers, to replace
missing or damaged files. Both also work silently (`/S --modify DIR --sections DOCS,SAMPLES`; without `--sections` a
silent modify keeps the current set). The recorded answers are used again; `--set` and `/PAGE.` answers override them.

- **Removing a section** first calls `Function un.<ID>` (the section's id, or its name when it has none) if the script
  defines one, then removes what that section installed, using the install log (each entry records its section).
  A directory another section still uses is kept. **Adding a section** runs it as an install would.
  `.onModifySuccess` runs at the end. It is all one journaled run: a failure anywhere restores the previous set.
- **Repair** reruns the whole install (`$INSTALL_MODE` is `repair`). Files the script writes are rewritten; files it only
  edited are edited again, so a script that appends must check first.
- **What makes it possible.** Every install keeps a record in `<instdir>/.updraft/`: `program.udsc`, `install-log.json`,
  `activation.json` (when it activated), `state.json` (selected sections, answers without the activation key, version).
  Scripts that offer Change also keep a copy of the package (`setup.upkg`), so no download is needed: that happens
  when an `AddUninstallEntry` has `/modify "command"`. Otherwise `--package FILE` must name it.
- **Registration.** `AddUninstallEntry … /modify "$INSTDIR/setup.exe --modify $INSTDIR"` writes `ModifyPath` and omits
  `NoModify` on Windows (`NoRepair` stays set: Repair is offered inside the Change wizard). On macOS and Linux the
  command is stored with the uninstall record (`"modify"`).
- An installation made by a setup older than this one has no `state.json` and cannot be changed or repaired; the error
  says to reinstall it. A package of a different product is refused.

## Debugging scripts
- `updraftctl run SCRIPT --sandbox DIR --trace` prints one line per instruction with its source location, result and
  number of journal rows it added, and every variable it changed: `hello.uds:12  FileWrite "…/app.txt" "hi" → ok (journal +1)`,
  `If → true`, `→ FAILED: …`. Values of the `Activation` key are masked wherever they appear.
- `--trace-json FILE` writes the same as JSON lines; `--break-on-fail` prints all variables and the journal at the
  failing instruction, before the rollback.
- `updraftctl lint --json SCRIPT` prints the diagnostics of all three platforms as a JSON array (`file`, `line`,
  `col`, `severity`, `message`, `includedFrom`); the exit code is the same as without `--json`.
- `tools/vscode-uds` is a VS Code extension: highlighting generated from the op table
  (`updraftctl grammar --vscode`, kept in sync by a test) and `lint --json` diagnostics on save.

## Locked files
If an overwrite or delete fails (file in use), `File`/`Delete`/`RMDir` rename the old file to `<name>.updraft-old-<n>`, place the new one,
and remove the leftover after a restart (Windows: `MoveFileEx(DELAY_UNTIL_REBOOT)`, untested; elsewhere the agent sweeps the
`pending_delete` log entries). The run result then has `rebootRequired`, and `$REBOOT_REQUIRED` is `1`.

Any op failure aborts and rolls back unless the instruction carries `/nofail` (then a warning is printed and `$LASTERROR` is set).
`Exec*` cannot be undone; the journal records them as irreversible. Registry and service ops are
rejected at compile time on platforms that do not support them.
`$PREV_VERSION`, `$INSTALL_MODE` etc. are runtime values; `${VERSION}` is not a define; use `$VERSION`.

## Environment backends
**Windows**: `EnvSet`/`EnvDelete`/`EnvPath*` edit the `Environment` registry keys (`user` → `HKCU\Environment`,
`system` → `HKLM\SYSTEM\CurrentControlSet\Control\Session Manager\Environment`); `Path` stays `REG_EXPAND_SZ`, entries are
de-duplicated case-insensitively, every write is journaled, and a native build broadcasts `WM_SETTINGCHANGE`.

**POSIX**: a managed snippet per product and scope. Linux system: `/etc/profile.d/updraft-<id>.sh`; Linux user and macOS user:
`~/.config/updraft/profile.d/<id>.sh`; macOS system PATH: `/etc/paths.d/updraft-<id>` (macOS system `EnvSet` is unsupported).
All locations are rooted at the sandbox context so tests never touch the real system.

## Runtime semantics
- **Transactions.** Every mutating op writes its journal row (with undo data and backups) *before* it runs. A failure, `Abort`,
  cancel or crash replays the journal in reverse; undo actions are idempotent, so recovery after a crash can run twice safely.
  After a successful run the journal and backups are deleted. External commands (`Exec*`) are recorded as irreversible and
  reported by the rollback instead of being pretended away.
- **Install log.** Files placed by `File`/`CopyFiles`, created directories, symlinks and env entries are logged for the
  uninstaller. Files that a text op (`FileWrite`, INI, JSON, `FileReplace`) only edited are not logged; those it created are.
  Uninstall removes logged files, then logged directories only if empty (so user files survive), then env entries.
  Failures during automatic removal are warnings; failures in `un.*` callbacks roll the uninstall back.
- **`File`** copies from the package payload only; the run re-checks that sources are inside the payload (no symlinks, no `..`)
  and verifies the compile-time SHA-256 while copying, so a payload swapped after compilation is refused.
- **`StrCmp`** and `==` compare case-sensitively. `Rename` refuses to overwrite. `Delete` of a missing file succeeds; of a directory fails.
  `RMDir /r` and `Rename` refuse `/`, drive roots, `$HOME`, the system's own folders and the folders they are in (`/usr/lib`, `C:\Windows`,
  `Program Files`, `/Library/Application Support`, a person's home): the list is `libs/uds_lang/src/SystemFolders.cpp`.
- **Answers and paths.** What a person typed (a wizard page, `--set`), or what the environment says, is remembered as an answer, also when `StrCpy` and the like
  pass it on. `Delete`, `RMDir` and `Rename` with an answer in the path work only in `$INSTDIR`, in `$TEMP`, on what this run installed, and
  below the folder the script itself wrote before the answer (`"$APPDATA/Acme/$NAME"`).
- **Links.** When an administrator installs, a link that somebody else could have put there is never followed, neither for writing nor for removing.
- **`WriteINIStr`** edits in place (comments, order and line endings are preserved). **`JsonSet`** paths look like
  `a.b[0].c`; the value is a string unless it starts with `json:` (e.g. `json:8080`, `json:true`, `json:{"k":1}`).
  `ReadINIStr`/`JsonGet`/`ReadEnvStr` set `$LASTERROR` to 1 when nothing was found.
- **`ExecWait`/`ExecCapture`**: with a result variable the exit code is stored and never fails the op; without one a non-zero
  exit fails it. `/timeout ms` defaults to 10 minutes. Commands are split like a shell would (quotes, no globbing/pipes).
- **A variable in a command is part of one word**, whatever it holds: `Exec '$INSTDIR/tool --name $NAME'` needs no quotes, and an empty value is
  an empty word. It holds for `Exec*`, `ServiceInstall`, `CreateShortcut`'s arguments, `RegisterFileAssoc`, `AddUninstallEntry` and `ScheduledTask /args`.
  A variable that holds a whole command line needs `/words` (`Exec*` only); never put an answer into one. A `.bat`, a `.cmd` and `cmd` are
  refused a value with `"`, `%`, `!`, `^`, `&`, `|`, `<`, `>` or a line break, because cmd.exe would act on it.
- **Windows tools** given by their bare name come from the system's folder, then from `PATH`; never from the setup's folder or the current one.
- **Flags take variables.** Flag values are expanded like arguments: `/icon "$INSTDIR/app.ico"`, `/modify "$INSTDIR/setup --modify $INSTDIR"`.
- **Format versions.** Scripts that use `Requires` or `Activation` compile to format 2. A setup or agent that only reads
  format 1 refuses such a package ("unsupported script format 2") instead of installing it without its prerequisites or
  its license check. Scripts that use `$APPDIR` are format 3: an older runtime would otherwise fail with "undefined variable"
  half way through a run instead of saying up front that it is too old. `Requires memory` is format 4, `Requires desktop`, `/section` and `MacApplication` format 5. Everything else stays format 1.
- **Sections.** `/o` sections are off unless selected; `/required` sections are always on. `Quit` stops the script and keeps what
  was installed; `.onInstSuccess` is skipped.
- **Dry run** (`--dry-run`) prints mutating ops instead of running them; reads and variable ops still run.
- **`.onInstFailed`** runs *after* the rollback; anything it changes is not journaled for undo (it is a cleanup hook, as in NSIS).
- **Backups and recovery.** Backups live in `RunOptions::backupDir`. With a persistent journal (the agent) the directory is required
  and must be on durable storage — `Journal::backupDirFor(stateDir, jobId)` — because crash recovery needs both the journal rows
  and the backups. A missing backup during rollback is reported as an error, never as a silent success.
