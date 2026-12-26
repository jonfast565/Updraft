# Windows over the network

A boot server ([netboot.md](netboot.md)) installs Windows 11 the same way it installs Linux: once per approved `netboot`
command, unattended, and done when the installed system calls back. iPXE starts WinPE through
[wimboot](https://ipxe.org/wimboot). WinPE loads the network driver, maps the owner's SMB share, which holds the ISO's
contents, and runs Setup with the profile's answer file. Setup reboots into the installed system, which installs the
guest tools and the agent at first logon and then calls `{{done_url}}`.

There is no ISO to boot and no physical media: everything but the share is served over HTTP by the boot server.

## What goes where

| Where | What | Pinned by |
|---|---|---|
| The downloads folder | `wimboot.arm64` / `wimboot` (amd64), from the [wimboot releases](https://github.com/ipxe/wimboot/releases) | the owner's `netboot.windows` |
| The downloads folder | WinPE's `bcd`, `boot.sdi` and `boot.wim`, taken from the ISO by `updraftctl fleet netboot windows-files` | the profile |
| The downloads folder | The network driver's files (`.inf`, `.sys`, `.cat`, and any `.exe` or `.dll` its `.inf` names) | the profile |
| The downloads folder | The guest tools as a `.zip` and the agent as `updraft-agent-windows-<arch>.zip` or its `.msi` | the profile |
| The SMB share | The ISO's contents, so `\\host\share\sources\setup.exe` exists | nothing: Setup reads it, Updraft does not serve it |

```sh
updraftctl fleet netboot windows-files ~/Downloads/26100...A64FRE_en-us.iso --dir ~/Downloads/updraft --name win11-24h2-arm64
updraftctl fleet netboot example --kind windows --arch arm64 --hypervisor qemu --dir lab   # profiles.json + lab01.autounattend.xml
```

`windows-files` attaches the ISO read-only (macOS `hdiutil`; elsewhere, give the folder it is mounted on), copies the
three WinPE files to `PREFIX-bcd`, `PREFIX-boot.sdi` and `PREFIX-boot.wim`, and prints their pins for the profile.

### Network drivers

Windows on arm64 has no inbox driver for either hypervisor's network card, so WinPE gets one from the profile's `drivers`
(up to 64 files). The same files reach the installed system through the answer file's `DriverPaths`.

| Hypervisor | Network card | Driver files |
|---|---|---|
| UTM (QEMU) | virtio-net | virtio-win's `NetKVM\w11\ARM64`: `netkvm.inf`, `.sys`, `.cat`, `netkvmco.exe`, `netkvmp.exe` (drvload fails with 0x80070002 without the last two). Release 0.1.271 is the one tested. |
| VMware Fusion | vmxnet3 | `vmxnet3.inf`, `.sys`, `.cat` from Fusion's `isoimages/arm64/drivers-arm64.zip` |

### Guest tools

`{{guest_tools}}` downloads the profile's `tools` zip from the boot server and unpacks it in `%TEMP%`. On VMware it runs
the VMware Tools `setup.exe /S /v"/qn REBOOT=R"` from the zip. Otherwise it installs every driver in it with
`pnputil /add-driver *.inf /subdirs /install`. virtio-win has no arm64 guest agent or installer, so for UTM on arm64 the
zip holds virtio-win's `ARM64` driver folders. Without a `tools` zip the placeholder is `rem no guest tools`.

## The owner's settings

In the boot server's agent config, next to the rest of `netboot`:

```json
"netboot": {
  "...": "...",
  "windows": {
    "wimboot_arm64": {"name": "wimboot.arm64", "sha256": "..."},
    "share": "\\\\192.168.64.1\\win",
    "share_port": 4450,
    "share_user": "lab",
    "share_password": "..."
  }
}
```

| Key | Meaning |
|---|---|
| `wimboot_arm64`, `wimboot_amd64` | wimboot for each architecture, pinned. A profile for an architecture without one is refused (`windows-source`). |
| `share` | `\\host\name`, the share holding the ISO's contents. |
| `share_port` | When the share is not on 445. WinPE 24H2 (build 26100) and later accept `net use /TCPPORT:`. |
| `share_user`, `share_password` | A read-only account for that share only. Plain words: no spaces and none of `"'%^&|<>!` or backquote, since they go into a batch file. |

The share's account travels in the clear on the lab network: it is in `updraft.cmd`, which the boot server serves to
WinPE over HTTP. Make it a read-only account that opens nothing else. It is never put in the answer file, because Setup
copies that to `C:\Windows\Panther`.

## The profile and the answer file

A windows profile has `bcd`, `boot_sdi`, `boot_wim`, `drivers` and `tools` in place of `kernel`, `initrd`, `iso` and
`cmdline`, which it refuses. The starter answer file is a working Windows 11 Pro install:

- **Disk.** WinPE fills in `{{disk}}` with the largest disk, so a VM's iPXE boot disk is never the target. Setup wipes it
  and makes EFI, MSR and Windows partitions.
- **Edition.** Windows 11 Pro with Microsoft's generic install key, unactivated. Put a real key there to activate.
- **The lab account.** A local administrator `lab`, logged on once automatically to run the first-logon commands. Replace
  both `REPLACE-ME`s with its password. The answer file is served over plain HTTP, like every answer file.
- **First logon:** `{{guest_tools}}`, `{{agent_install}}`, then `curl.exe -X POST {{done_url}}`.

Values the boot server puts in (host name, URLs) are XML-escaped. `{{agent_install}}` downloads `agent.json` and the
agent's zip under the profile's token and unpacks the zip into `%ProgramFiles%\Updraft`. `updraftd prepare-state` then
locks `%ProgramData%\Updraft` down to SYSTEM and Administrators and writes the config there, readable by its owner
only. Last, `updraftd install-service` registers the `UpdraftAgent` service: it starts automatically, runs as
LocalSystem, is restarted when it fails, and is started at once. The owner's `state_dir` is left out of a Windows
machine's config, so the agent keeps its state in `%ProgramData%\Updraft`.

A profile's `agent` may instead name the agent's `.msi` (`UpdraftAgent-<version>-<platform>.msi`). `{{agent_install}}`
then downloads it and runs `msiexec /i … /qn CONFIG=<the downloaded agent.json> ADDLOCAL=ALL`, logging to
`%WINDIR%\Temp\updraft-agent-msi.log`. The package's own steps do the rest, as above, and Windows Installer owns the
files from then on.

When the zip has the tray app (`updraft.exe`, built by the build VM once Qt is there), `install-service` also registers
it to start at every logon (`HKLM\...\CurrentVersion\Run`) and adds an `Updraft` item to the all-users Start menu
that opens its window; `uninstall-service` removes both. The first-logon command then starts it. Windows rejects
an answer file with a first-logon command over 1024 characters, which is why the agent does this, not the command.
The tray app runs once per user: a second start shows the running one's window. Started before the taskbar is ready,
it shows its window and adds the tray icon when the taskbar appears (it checks for five minutes).

The trust store is the machine's own. A fleet whose TLS relay uses a private CA puts a `certutil -addstore Root`
first-logon command before `{{agent_install}}`.

### Lab VMs only: Windows 11's hardware checks

Neither UTM nor Fusion can give a VM a virtual TPM from a script, and iPXE and wimboot are not signed for Secure Boot. So
for a profile that names a hypervisor, `updraft.cmd` sets Setup's `LabConfig` keys (`BypassTPMCheck`,
`BypassSecureBootCheck`, `BypassRAMCheck`, `BypassStorageCheck`, `BypassCPUCheck`), and Fusion VMs are made with Secure Boot off. A profile without a hypervisor (a
physical machine) gets no bypass, so Setup checks the hardware as usual. Microsoft does not support Windows 11 without a
TPM, and such a system may not get every update: use it for lab machines only.

## What happens

1. The machine boots iPXE (a VM's boot disk, or DHCP). The boot server answers its MAC with `kernel wimboot.arm64` and an
   `initrd -n` for each of BCD, `boot.sdi`, `boot.wim`, `winpeshl.ini`, `updraft.cmd`, `autounattend.xml` and the driver
   files. wimboot puts all but the first three in `X:\Windows\System32`.
2. `winpeshl.ini` runs `updraft.cmd`, which runs `wpeinit` and loads each `.inf` with `drvload`. It then waits for the share's
   host to answer ping and maps the share as `S:`, trying for a minute, because the network answers ping before SMB
   connects. Next it sets the lab bypass, picks the disk, and runs `S:\sources\setup.exe /unattend:`. When something
   fails, it says what in the WinPE window and leaves a command prompt open.
3. Once WinPE has its files (the boot server sees `autounattend.xml` fetched), the machine's next boot is a local-disk
   boot, so Setup's restarts go on from the disk even where the firmware tries the network first.
4. At first logon the installed system calls back, and the command is applied. A machine that never does makes it fail
   with `timeout`.

## Windows VMs

`fleet vm example --hypervisor utm|fusion --guest windows` writes a VM with 4 CPUs, 4096 MiB and 64 GiB (Windows 11's
minimums, which `vm` commands check), its profile and its answer file.

- **UTM:** the disk is NVMe, and the display is `virtio-ramfb`, because a VM made by AppleScript otherwise has none that
  Windows can use.
- **Fusion:** guest type `arm-windows11-64` (or `windows11-64`), a vmxnet3 network card and `uefi.secureBoot.enabled =
  FALSE`. Fusion's NAT network cannot reach UTM's, so the share and the boot server must be on Fusion's network too.
  On Apple silicon that network's host side is a `bridge10x` interface (172.16.31.1 here was `bridge101`), not `vmnet8`,
  and it exists only while a VM on it runs. The boot server refuses a netboot command (`interface`) until then, so
  start the VM first and send the netboot command once the bridge is up. The VM's boot disk keeps asking.

## Building the agent for Windows in a VM

`tools/windows-build/` turns a Windows VM that Updraft installed into a build machine for the Windows agent:

- `bootstrap.cmd HOST PORT USER PASSWORD`, run once at first logon, installs:
  - Visual Studio Build Tools 2022 with the ARM64 and x64 C++ tools and CMake (which brings Ninja);
  - Git for Windows arm64;
  - vcpkg.

  It then registers `watch.cmd` as a SYSTEM task that starts with Windows.
- `watch.cmd` maps the `src` share (read-only: a copy of the checkout) and the `out` share (writable). Each time
  `out\request.txt` holds a new number, it runs `build.cmd`, writes `out\build-N.log`, and finishes with `out\done-N.txt`.
- The source changes under Samba, which cannot take back what a client has cached. Set `oplocks = no` and `smb2 leases = no`
  for that share's server, or the VM can build an old copy of a file you just changed.
- `build.cmd` copies the source, configures the `ci` preset with `-DUPDRAFT_WINDOWS_SUPPORT=ON`, builds, runs the std
  test suites, and writes `out\updraft-agent-windows-arm64.zip`, with the MSVC runtime beside `updraftd.exe` (a fresh
  Windows has none). When `C:\updraft-build\qt.cmd` exists it also builds the tray app and adds it with
  `windeployqt`. That file sets `QT_ROOT_DIR`, `QT_HOST_PATH` and `WINDEPLOYQT`. Qt for Windows arm64 is cross-compiled,
  so it needs the x64 host Qt too; windeployqt runs from the host Qt with the target's `qtpaths`.
  The tray app is built before anything is copied, so the zip's `updraft_*.dll` files match it.
- With Qt there, `build.cmd` also builds the six installers (the `.exe` and `.msi` for the agent, the fleet console and
  the fleet server) and copies them to `out\`. The `.msi` files need WiX 7 in `C:\updraft-build\wix`: the .NET 8 SDK
  from Microsoft's `dotnet-install.ps1` into `C:\updraft-build\dotnet`, `dotnet tool install wix --tool-path
  C:\updraft-build\wix --version 7.*`, and `wix eula accept wix7` as SYSTEM, the account the builds run as. Accepting
  that licence is the owner's call: bootstrap does not do it.

The build VM's answer file runs `bootstrap.cmd` after the done call-back, because the Build Tools take longer than a
netboot command should wait. Its first-logon command holds the share password, which Setup copies to
`C:\Windows\Panther`, so give the build VM a share account of its own.

## How Updraft behaves on Windows

- **Text and paths.** Every Updraft program carries a manifest (`cmake/utf8.manifest`):
  - UTF-8 is its code page, so the UTF-8 strings the code passes everywhere reach Windows unchanged;
  - it may use paths longer than 260 characters, where the machine allows them (`LongPathsEnabled`, which is off by
    default; the build VM's bootstrap turns it on).

  Paths are written with forward slashes (`C:/ProgramData/Updraft`), as on the other platforms. Text from Windows
  itself, such as environment values and command-line arguments, keeps its backslashes. A backslash is read as a
  separator, `//server/share` is a UNC root, and an absolute path is what Windows makes of it: drive letter in capitals,
  `..` above a root and trailing dots and spaces dropped. Windows cannot hold such names, nor names with a control
  character or one of `< > : " | ? *`, so a script that makes one fails at that step.
- **Files in use.** Updraft reads files sharing them for deletion, so another Updraft program can replace a file while
  it is read. A replace waits up to a second for any other program (a virus scanner) that holds the file, then fails.
- **Private files.** A file written as private, or a folder made private, gets a protected ACL that grants only SYSTEM,
  Administrators and the current user. This is the Windows form of mode 0600 and 0700. Replacing a file keeps the ACL
  it had unless the write asks for private.
- **Programs.** A file counts as runnable when its extension is `.exe`, `.com`, `.bat`, `.cmd` or `.ps1`, because
  Windows has no execute bit. A program named without an extension (`cmd`) is found as `.exe`, `.com`, `.bat` or
  `.cmd`, as the shell finds it.
  So a package built on Windows records no execute bit for an extensionless file such as `bin/app`: build packages
  for Linux and macOS on those systems.
- **Scripts.** `run-script` writes PowerShell scripts with a UTF-8 byte order mark. Without one, Windows PowerShell
  5.1 reads them in the ANSI code page.
- **Time zones.** Local times come from the C++ time zone database. `TZ` holds an IANA name such as `Europe/Berlin`;
  without it the zone is the system's.
- **Symlinks** are refused: a script's `Symlink`, and a macOS menu entry (a link to the bundle), fail with "symlinks
  are not supported on this platform".
- **Services from scripts.** `ServiceInstall NAME 'COMMAND'` takes a command line: only its first word is a path
  (relative ones are under `$INSTDIR`), and the service's command quotes it, so a folder with a space such as
  `Program Files` cannot start `C:\Program.exe` instead. Write `'"$INSTDIR\bin\app.exe" --flag "$0\x.json"'`.
  `/account localservice` or `/account networkservice` runs the service as that built-in account (default LocalSystem).
  Services are restarted when they fail (after 5 s, 30 s, then every minute), like the systemd unit's `Restart=on-failure`.
- **Script output.** Windows PowerShell 5.1 prints in the console's old code page, so letters such as é arrive damaged. Start a script
  with `[Console]::OutputEncoding = New-Object Text.UTF8Encoding $false` to get them right. Python does the same when it writes to a pipe: `sys.stdout.reconfigure(encoding="utf-8")`.
- **Upgrading.** Run the newer `.exe` or `.msi`. The `.exe` stops the service, points it at the new files and starts it again; if a
  later step fails it puts the old one back. A service of the same name that runs another program is left alone, and the install fails.
- **One or the other.** The `.exe` and the `.msi` of a product don't install over each other, because Windows Installer keeps its own
  record of the files. Each says so and stops; uninstall the one that is there first. Settings in `ProgramData` stay.
- **Uninstalling.** A service is stopped, waited for and deleted. Files still in use, such as the uninstaller itself and the
  MSVC runtime it loaded, are renamed and removed at the next restart, and so are the folders that hold only those. The `.msi`
  packages have no such leftovers.
- **Libraries.** vcpkg's libraries are linked in statically (triplet `arm64-windows-static-md` or
  `x64-windows-static-md`). The self-update helper and the single-file setup stub then run from wherever they are
  copied, on a Windows with nothing else installed: those two also have the MSVC runtime linked in
  (`cmake/UpdraftStaticRuntime.cmake`; the `*_standalone` tests check their imports). Everything else uses the runtime
  DLLs, because Qt needs them, and the agent, console and server installers ship them beside the programs.

  `updraftctl sfx` wraps `updraft-setup-static` by default, and the installer targets use it. The setup wizard
  (`updraft-setup`) needs Qt's DLLs beside it, so an installer made from it does not start on its own.

## What is verified

- **UTM:** Windows 11 Pro 24H2 arm64 (26100.4349), installed through Updraft end to end: a `vm` command made the VM
  with its iPXE boot disk, and a `netboot` command took it through wimboot, WinPE with NetKVM, the share on port 4450,
  Setup, a reboot to disk and first logon to the done call-back. That took about six minutes, and the guest-tools step
  ran from the zip. A second VM installed the same way became the build VM.
- **Fusion 13:** the same install with vmxnet3, the VMware Tools zip and Secure Boot off took about seven minutes.
- **The agent on Windows** (UTM, built by the build VM): a fresh VM installed through a `netboot` command got the
  agent and enrolled itself. It reports `platform` windows-arm64, `machine.hypervisor` qemu, `os.package_manager`
  winget, and `os.version` Windows 11 Version 24H2. The tray app started at first logon, alone in the session, and
  Windows registered its tray icon (it survived Explorer restarting). An earlier run showed its window "Connected" to
  the service over its named pipe. `updraft.exe` carries the brand icon, and the Run key and Start menu item were in
  place.
- **Through the agent on the build VM:** an approved `packages install` installed `Python.Python.3.12` with winget, and a
  approved `run-script` installed Qt 6.8.3 with aqt (its `exit-code` check passed). The build VM then built the tray app.
- **Tests on Windows arm64:** all 120 suites pass (`ctest -E native`, std and Qt; Qt 6.8.3). Cases that need what
  Windows refuses by design are skipped there, and check the refusal first: the network boot server (it runs on macOS
  and Linux), symlinks and macOS menu entries, `sh` scripts as fake `apt-get` and `dpkg`, and Linux maintainer scripts.
  Two Qt parity checks leave out inputs where Qt differs on Windows only (a backslash in a wildcard or a name, and
  names Windows cannot hold), and Qt's Schannel backend does not serve an EC key, as Secure Transport does not on macOS.
- **The Qt Quick app** (QEMU, Windows 11 24H2 arm64, 2026-12-25): installed as a service with the tray app; it joined a fleet with a code, was
  vouched for and controlled from the console (`docs/desktop.md`). Found and mended on the way: `windeployqt` sees only the
  program and not our libraries, so it gets them all from `cmake/DeployQt.cmake`; and Windows did not start the tray app at logon
  while its Run entry had forward slashes.
- **Not verified:** physical machines, amd64, Secure Boot on, activation, and guest tools seen from inside the guest
  (`machine.guest_tools` reads `absent` on UTM, which has no QEMU guest agent). winget packages report their version as
  `unknown`. The tray icon was not seen on screen: Windows 11 puts a new app's icon in the hidden overflow, and the VM's
  taskbar showed no notification icons at all. Clicking the Start menu item, and a window that once opened partly off
  screen at first logon, are unchecked. The setup wizard builds and its suite passes offscreen; it was not seen on
  screen.
