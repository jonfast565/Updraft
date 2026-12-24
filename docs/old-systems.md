# Updraft on old systems

Three small clients for computers the agent cannot run on. They share the signed formats, the policy rules and most of their code
(`libs/lite`) with the agent. Each has a window of its system's own controls; what it shows and allows is the same everywhere (`lite::Contents`).

| System | Folder | Program | Platform | Runs | State |
|---|---|---|---|---|---|
| Windows 95 to 7 | `apps/updraft9x` | `updraft9x.exe`, window `Updraft.exe` | `windows9x-x86` | `.exe` and `.msi` installers, `.bat`; from NT 4 on also `.cmd` | tested on Windows 95 (4.00.950 B). **98, Me, NT 4, 2000, XP, Vista and 7 not tried** |
| Mac OS 9 (PowerPC) | `apps/updraft-macos9` | `Updraft` | `macos9-ppc` | applications in StuffIt archives (`.sit`), installers as MacBinary (`.bin`), `.applescript` | tested on 9.2 in QEMU |
| Mac OS X 10.9 and later (Intel) | `apps/updraft-macosx` | `updraft-client`, window `Updraft.app` | `macosx-x86` | `.pkg`, applications in `.sit` and `.dmg`, `.sh`, `.applescript` | tested **only under Rosetta** on a new Mac |
| Mac OS X 10.4 to 10.8 (PowerPC, Intel) | the same | the same | `macosx-ppc`, `macosx-x86` | the same | written, **not built yet**: needs Apple's old SDK |

Everything newer runs the agent: Windows 10 and 11, Macs with Apple silicon, Linux.

## What they do

- Read a signed update folder from a disk, a CD, a file server, or over HTTP or gopher: `trust.json`, `channels.json`, `manifest.json` and their signatures. **No TLS, and no commands from the console yet.**
- Go by the fleet's [trust file](central-control.md), checked with the agent's own code (`libs/model/Trust`): who may sign what, until when, for which machines, and who is revoked. They read no X.509 and use the plain keys and dates that the file repeats, under the root's signature. They follow a change of the root (`roots.json`) like the agent.
- Check the signature over the raw bytes before parsing; the policy serial never goes back; expiry, pins, recalls and staged rollouts count.
- Run what the machine's owner allowed by name in `external_installers`, after checking size and SHA-256 on a private copy.
- Remember what happened. An unknown end is never "installed", and an install the computer did not survive shows as interrupted.
- [Join the fleet](#joining-a-fleet) when they can reach the server over HTTP: they report what is installed, and take settings from the console.
- Never make a key by chance: these systems have no random source fit for one. Theirs is worked out from the code they join with. The build fails if other key-making code gets in.

## Publishing

`updraftctl` as for any vendor installer ([external-installers.md](external-installers.md)); scripts, archives and disk images are recognised by their extension:

```
updraftctl external add fix.applescript --platform macos9-ppc -o fix.json
updraftctl external add Demo.sit --platform macos9-ppc -o demo.json
updraftctl external add Editor.dmg --platform macosx-x86 -o editor.json
updraftctl external add Setup.exe --platform windows9x-x86 --type custom --arg /S -o setup.json
updraftctl release create --key release.key --product fix --version 1.0.0 --external fix.json --to dir:/path/to/updates
updraftctl policy promote fix 1.0.0 --file /path/to/updates/channels.json --key release.key
```

Copy the folder to a CD or a file share, or serve it. The old computers only read it.

### Over HTTP and gopher

Any web server can hand out the folder over plain HTTP. `updraft-fleet-server` does it over both, on ports of their own that have nothing else on them:

```
updraft-fleet-server --port 8444 ... --updates /srv/updates --updates-port 8080 --gopher-port 70 --updates-bind 192.0.2.10
```

The clients then use `http://192.0.2.10:8080/updates` or `gopher://192.0.2.10/1/updates`. New agents can take the same folder from the server's own port, over HTTPS: `https://fleet.example.com:8444/updates`.

- **Neither is encrypted.** Nobody can change an update on the way, because the client checks signature, size and SHA-256 as always. Whoever sees the traffic knows what is fetched, and can hold it back.
- **Anyone who can reach these ports can read the updates**, without a token. Do not publish secrets in scripts, and keep the ports inside your network.
- The server hands out policies (`*.json`, `*.json.sig`) and what lies in `releases/<product>/<tag>/`: no list of what there is, no key files, no hidden files, nothing outside the folder. It never writes there: publish with `updraftctl`, on that machine or by copying.
- The clients ask with HTTP/1.0 and send nothing about the computer. They give up on a server that does not answer for 30 seconds, and refuse redirects and packed answers.
- The server's ports were tried on a Mac only, not on Windows or Linux.

### Applications in `.sit` and `.dmg`

The client checks the file as any other, unpacks or opens it in its own folder, and puts what it holds into the Applications folder without asking anything.

- It has to hold **one** application, or one folder with an application right in it, or (Mac OS X) one package, which the system's installer installs. A read-me or a link beside it does not matter;
  two applications are refused.
- What is there under the same name is replaced only if it is the same application (bundle identifier, or creator code on Mac OS 9). The version before goes into the Trash on Mac OS 9 and into
  `work/replaced` on Mac OS X, where it stays until the next one. **A folder is replaced as a whole**, with files somebody put into it.
- `.sit`: StuffIt 1.5 to 5, packed with methods 0, 1, 2, 3, 13 and 15; DropStuff 6 makes such archives. Refused with a reason: passwords, the other methods, `.sitx`, self-extracting archives, and damaged ones as a whole.
  An archive does not say which files may be started; on Mac OS X the client goes by their first bytes.
- `.dmg`: Mac OS X only, opened by the system without showing it. An image that asks to agree to a licence is refused, because nobody is there to agree.

## Joining a fleet

```
updraft-fleet-server ... --updates /srv/updates --root root.pem --sign-as server-berlin --sign-keys /var/lib/updraft/signer --old-clients-port 8081 --updates-bind 192.0.2.10
updraftctl fleet enrol-code --old                                                                        # one code for each computer
updraftctl fleet init --old --server http://192.0.2.10:8081 --code CODE --product fix -o config.jsn      # or the console: Machines, Joining, New code…, Old system
```

Put `config.jsn` beside the program. At its next check the client joins, and takes the code out of the file. The port also hands out the updates.

- **It is not TLS, but nobody can read or change it:** each request is encrypted for the server and signed by the machine ([how](central-control.md#machines)). An onlooker sees that this computer talks to the server, and when.
- It reports at each check: what is installed, what is ready, how installs ended, and with `"telemetry": true` a few facts (system version, free disk space, which client).
- Settings that the console sends count from the next check. Settings these clients don't know show there as **Not possible there**; `"locks": ["external_installers"]` keeps some as this file says. If the server can't be reached with new ones, the old ones come back.
- A client that reads its updates from a folder, a CD or over gopher can report too, if `report.url` names a server it can reach.
- It acts only while it runs: at its start and at each check.
- A copy of the disk is noticed once both have reported, a computer set back from a backup goes on by itself.
- Tried on Windows 95 and Mac OS 9.2 in emulators: joining, reporting, settings from the server and from a person, and installing what they name.

## Settings

`config.jsn` beside the program (Mac OS X: `/Library/Application Support/Updraft`), with the agent's key names. An unknown or unsupported key is an error.

```json
{
  "root_certificate": "<the fleet's root certificate: base64, in one line>",
  "source": {"url": "file:///D:/updates"},
  "external_installers": {"enabled": true, "products": ["fix", "setup"]},
  "products": [{"name": "fix", "install_mode": "auto"}, {"name": "setup"}]
}
```

- `root_certificate`: `updraftctl fleet init --root root.pem` writes it in this form. These clients read only the key in it.
- `source.url`: `file:///D:/updates` or `file://server/share/updates` on Windows, `file:///Macintosh%20HD/Updates` on Mac OS 9 (the disk's name first), `file:///Volumes/Updates` on Mac OS X.
  On all of them also `http://server:8080/updates` and `gopher://server/1/updates` (the 1 is gopher's sign for a folder), with a name or an IPv4 address. `https:` is refused with the reason.
- `report`: `url` (`http://server:8081`), `state` (on) and `telemetry` (off). `enrol_code`: used once. `locks`: settings that the fleet can't change here.
- `install_mode`: `ask` (the default) waits for a person, `auto` installs at the next check, once per version.
- `applications` (Macs only): a full path to use instead of the system's Applications folder. It must be on the client's disk.
- Also: `policy_path`, `min_policy_serial`, `machine_id`, `host_groups`, and per product `channel`.

## Using them

The window has the agent's pages Software, History and Agent as tabs. "Update Now" installs everything that asks no questions, "Install Now" the selected
product. Each looks and works like other programs of its time:

| System | Made of | Keys |
|---|---|---|
| Windows | a dialog with menu bar, list view, tabs and status bar; built to keep the Windows 95 look on XP to 7 (not tried there) | F5 checks, Ctrl+I installs, Ctrl+U updates, Ctrl+Tab changes the tab, Tab and Alt+letter as in any dialog |
| Mac OS 9 | Platinum controls of the Appearance Manager; the list's rows are drawn, since it has no control for them | Command-K, -I, -U; arrows choose, left and right change the tab, Return updates |
| Mac OS X | a header with logo, name and last check above Aqua controls, drawn by whichever version it runs on (seen only on a new Mac so far) | Command-K, -I, -U, and Full Keyboard Access |

Windows' and Mac OS X's controls name themselves to screen readers; this is not tried with one.

- **Windows**: put both programs in one folder, on NT and later one that only administrators can change, such as `C:\Program Files\Updraft`. For a check at every start, put a shortcut to `updraft9x.exe check` in StartUp. Verbs: `check`, `install PRODUCT`, `install-all`, `status`.
- **Mac OS 9**: put Updraft in a folder of its own; it checks when it opens, so an alias in Startup Items is enough.
- **Mac OS X**: `sudo ./setup.sh config.jsn` picks the programs for that Mac, installs the client so that only root can change it, and a launchd job that checks every hour. The window asks for an administrator's password before it changes anything.

## Limits

- Not supported: `install_schedule`, `maintenance_window`, `health_check`, downgrades, rollback, `.upkg` packages, pinned vendor URLs, a `signer` requirement, updating themselves.
- **The computer's clock decides** whether a policy or a certificate has ended. An old computer with an empty clock battery refuses everything until it is set, and says so. A wrong time zone does no harm: certificates start a day early.
- **Windows 95 to Me and Mac OS 9 have no file permissions.** Anyone at the computer can change the settings and records, and copy the key this machine reports with; signatures protect against bad updates, not against that person.
- On Windows 2000 to 7 an administrator gets "Others can change ..." and nothing runs if anyone but administrators may change the folder, the settings or the program, or owns them.
  On XP a new file belongs to the person who made it: give the folder to the Administrators group if several administrators, or a scheduled task, use it. On NT 4 this is not checked.
- No proxy is used, whatever the system's browser has set. Windows 95 needs TCP/IP installed; Mac OS 9 a network set up in the TCP/IP control panel. After a broken connection a download starts from the beginning at the next try.
- One file per installer. Whatever needs files beside it has to be wrapped into one first.
- A time limit stops the program that was started, and from Windows 2000 on and on Mac OS X everything it started itself. On older Windows that goes on.
- Windows 95 to Me: a batch file's own commands (`copy`, `del`) set no error code; `exit` counts as failed; a 16-bit installer is never recorded as installed. The original Windows 95 needs Microsoft's runtime update for `MSVCRT.DLL`.
- Windows: running a `.msi` is written but not tried on any version.
- Mac OS 9: an application never says how it ended, so it has to be published with `--attended` and is never recorded as installed. Names have at most 31 characters; an archive with a longer one is refused.
- AppleScript: on Mac OS 9 the exit code is the script's error number and there are no arguments; on Mac OS X it is 1 for any error, and arguments arrive in `on run argv`. There the hourly job runs scripts as root outside anyone's session, so scripts that drive applications belong in `ask` mode.
- Mac OS X: `.pkg` has to be a flat package (one file), which 10.5 and later install; on 10.4 use a script. One platform name covers 32-bit and 64-bit Intel Macs.
- macOS 10.15 and later refuse downloaded programs nobody signed: sign the client with your own Developer ID. Whether these systems let the hourly job read a file server is not tried.
- Windows' own window font has no curly quotes, dashes or bullets, so release notes show plain ones there.

## Building

Each is a CMake project of its own; the main build has only `libs/lite` and its tests.

**Windows**: `tools/win9x/build-toolchain.sh`, then the commands at the top of `apps/updraft9x/CMakeLists.txt`. One program runs on all versions: the build checks that
Windows 95 has every function it imports, and what only newer ones have (`src/NtSystem`) is looked up while it runs. `-DUPDRAFT_NT_FEATURES=OFF` leaves that out.

**Mac OS 9**: [Retro68](https://github.com/autc04/Retro68) (commit 195f85470, without 68K and Carbon) **with `tools/macos9/patches/retro68-weak-variables.patch`**. Without
it the linker puts some variables on top of others: the first build quit on its own because the C library wrote to its "quit" flag. The build refuses a program with that fault.

**Mac OS X**: `apps/updraft-macosx/build.sh`. The 64-bit Intel part needs only Xcode; Xcode 27's own SDK warns that such old systems are no longer supported, so name an older one with
`SDK=`. The part for PowerPC and 32-bit Intel needs a GCC for them and Apple's 10.4 or 10.5 SDK, which comes with Xcode 2.5 to 3.2 (`cmake/toolchains/macosx-old.cmake`).

## Tests

- `tst_stuffit`: the unpacker, with an archive DropStuff made. `tools/oldsystems/mksit.py` packs archives for the other tests.
- `tst_lite`, `tst_fuzz_lite`: the engine with a made-up computer, and damaged settings, records and archives. `tst_lite` also has what the windows show and when their buttons rest.
- `tst_lite_network`: HTTP and gopher against a made-up server that lies, stops or never ends. `tst_update_folder`: the fleet server's side, and the client installing from it.
- `apps/updraft9x/test/run.sh IMAGE`: the real programs on copies of a Windows 95 disk image in DOSBox-X, with pictures of the window. `QEMU=1` uses QEMU for a disk that was set up there, and also tests HTTP and gopher against the real fleet server.
- `apps/updraft-macos9/test/make-disk.sh DISK`: a disk with the client and test updates; `tools/oldsystems/mac9.py` operates an emulated Mac. `URL=` makes the client get them from a server; QEMU's `sungem` network card works with 9.2. The Mac starts from an install CD, read-only:
  `qemu-system-ppc -M mac99,via=pmu-adb -m 512 -display none -drive file=CD.toast,format=raw,media=cdrom,readonly=on -drive file=DISK,format=raw,media=disk -boot d -monitor unix:MON,server,nowait`.
  After about 50 seconds the keyboard opens the client: `mac9.py MON key:meta_l-w type:Updraft key:meta_l-o wait:2 type:Client key:meta_l-o wait:2 type:Updraft key:meta_l-o wait:20 shot:FILE.png`.
- `tst_old_members`: joining, reports and settings against the real fleet server. With `UPDRAFT_WINDOWS95=IMAGE`, or `UPDRAFT_MACOS9_CD=CD.toast UPDRAFT_MACOS9_DISK=DISK HFS=<Retro68's toolchain/bin>`, its cases `aRealWindows95` and
  `aRealMacOs9` run the real programs in QEMU, each in about 3 minutes (`tools/win9x/run-on-windows95.sh`, `tools/oldsystems/run-on-macos9.sh`). Without them those two do nothing.
- `apps/updraft-macosx/test/run.sh`: the client on this Mac, native or the Intel build under Rosetta, without administrator rights, from a folder and from the fleet server. `setup.sh` and installing a package are not tested.
  `snap` (built with it) draws the window into a picture and can press "Update Now"; the controls look as on this Mac, not as on the old system, and the open tab's name is missing.
