# Windows over the network

A boot server ([netboot.md](netboot.md)) installs Windows 11 the same way it installs Linux: once per signed `netboot`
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
| The downloads folder | The guest tools as a `.zip` and the agent as `updraft-agent-windows-<arch>.zip` | the profile |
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
- `build.cmd` copies the source, configures the `ci` preset with `-DUPDRAFT_WINDOWS_SUPPORT=ON`, builds, runs the std
  test suites, and writes `out\updraft-agent-windows-arm64.zip`, with the MSVC runtime beside `updraftd.exe` (a fresh
  Windows has none). When `C:\updraft-build\qt.cmd` exists it also builds the tray app and adds it with
  `windeployqt`. That file sets `QT_ROOT_DIR`, `QT_HOST_PATH` and `WINDEPLOYQT`. Qt for Windows arm64 is cross-compiled,
  so it needs the x64 host Qt too; windeployqt runs from the host Qt with the target's `qtpaths`.
  The tray app is built before anything is copied, so the zip's `updraft_*.dll` files match it.

The build VM's answer file runs `bootstrap.cmd` after the done call-back, because the Build Tools take longer than a
netboot command should wait. Its first-logon command holds the share password, which Setup copies to
`C:\Windows\Panther`, so give the build VM a share account of its own.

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
- **Through the agent on the build VM:** a signed `packages install` installed `Python.Python.3.12` with winget, and a
  signed `run-script` installed Qt 6.8.3 with aqt (its `exit-code` check passed). The build VM then built the tray app.
- **Tests on Windows arm64:** 61 of the 80 std suites pass. Most of the rest assume POSIX: `sh` scripts, the `TZ`
  variable, absolute paths such as `/srv`, and Linux packaging.
- **Not verified:** physical machines, amd64, Secure Boot on, activation, and guest tools seen from inside the guest
  (`machine.guest_tools` reads `absent` on UTM, which has no QEMU guest agent). winget packages report their version as
  `unknown`. The tray icon was not seen on screen: Windows 11 puts a new app's icon in the hidden overflow, and the VM's
  taskbar showed no notification icons at all. Clicking the Start menu item, and a window that once opened partly off
  screen at first logon, are unchecked. On Windows the setup wizard (`updraft-setup`) and the `tst_ui` and
  `tst_qt_ipc` suites do not compile yet.
