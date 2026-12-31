# Packager

Makes a file or folder installable by agents. It is a part of the [fleet console](fleet-console.md) (**Software**, **Add…**) and an app of its own,
`updraft-packager [FILE]`. Both are the same form (`libs/packager_ui`) on the same code (`libs/packager`).

![Packager](screenshots/packager-2-program-light.png)

1. **Drop it** or choose it. The packager works out what it is and fills in name, ID, version, system and, on a Mac, who signed it. It reads the
   file and never starts it.
   Of several files dropped at once only the first is taken, and it says so.
2. **Look it over.** What is wrong is said at its field; the line beside the button names what is still missing.
   For an application you packaged before, your corrections (name, ID, arguments, who clicks) are filled in again and named above the form; **Use the suggestion** drops them.
   **Make** says what comes out where there is a choice; what you chose for an application is filled in the next time, too.
3. **Make package** saves a file in a folder. With **Approved release** it goes, approved, into an update folder, to GitHub or to a fleet server instead.
   The line beside the button says where it goes. A file that is there already is replaced only when you say so. While it works you see how far it is, and **Cancel** leaves nothing behind.
   **Start over** clears the form, **What's new** too.

## What becomes of a file

| File | Result |
|---|---|
| `.msi`, `.pkg`, setup programs by NSIS, Inno Setup or WiX | published as it is, installed without questions |
| another setup program | published as it is, and **someone has to click through it** (`attended`), unless you know its silent arguments: give them and untick the box |
| `.dmg` with one application | published as it is |
| `.dmg` with a `.pkg` | the `.pkg` inside |
| Mac application, also from an archive | a `.dmg` with the application on it (made on a Mac only) |
| program (Windows, Linux, Mac) | an `.upkg` that copies it, and adds it to the Start menu, the applications menu or `PATH` |
| script (`.sh`, `.command`, `.applescript`, `.bat`, `.cmd`, `.ps1`) | an `.upkg` that copies it and runs it once; if it fails, so does the package |
| `.deb`, `.rpm` | an `.upkg` that hands it to the system's package manager |
| `.zip`, `.tar.*`, `.7z` (7-Zip has to be installed) | what is inside: an installer or application on its own, otherwise like a folder |
| folder | an `.upkg` that copies it; **Then run** starts one of its files afterwards |
| any other file | an `.upkg` that copies it |
| `.upkg` | itself; for approving a release |
| `.sit` | published as it is, for the clients for [old Macs](old-systems.md) |

Refused, with the reason: an empty file, an application whose signature is broken, an image with more than one application, an archive with
links that lead out of it. An `.upkg` can't hold links, so a folder with links is refused too. `.DS_Store`, `__MACOSX` and the like are left out.

- **Versions** have three numbers. Others are cut or filled up, and the packager says so. One it found only in the file's name is marked "From its name".
- **An application nobody signed** is given a signature without a certificate, because Apple silicon starts nothing without one. The original stays as it is.
- **Vendor installers and `.dmg` files** are installed only with a grant for the product in the catalogue
  ([external-installers.md](external-installers.md#who-allows-it)); the page says so. An `.upkg` of a product the machine's settings name needs none.
- **On Linux and Haiku** an `.upkg` can't change files that belong to a system package ([packages.md](packages.md#files-of-a-package)). Give a program a folder of its own.
- **On a Mac** the vendor's Team ID goes into the release, so agents check it too. On Windows and Linux the packager can't check a signature and names no signer.

## Installers without the agent

For computers without Updraft, **Make** offers formats of the system's own for a program, a folder or a file. They are made without an `.upkg`
in between (`libs/installers`); `.pkg` and `.dmg` with Apple's own tools, so on a Mac only, and `.msi` with [msitools](https://gitlab.gnome.org/GNOME/msitools), which has to be installed
(`brew install msitools`; Debian: `apt install wixl msitools`) and is only started, never shipped:

| Make | For | Menu | Newer over older | Remove |
|---|---|---|---|---|
| Setup program (`.exe`) | Windows 95 to 11, for the whole computer | Start menu, or `PATH` (not on Windows 95 to Me) for a program without a window | replaces, also removes files that are gone; refuses an older one | Windows' list of apps; silently `uninstall.exe /S` in its folder |
| Windows Installer (`.msi`) | Windows 10 and later, for the whole computer | Start menu, or `PATH` for a program without a window | replaces, also removes files that are gone; refuses an older one | Windows' list of apps |
| Debian package (`.deb`) | Linux | an entry, or a link in `/usr/bin` for a program without a window | the package manager, also files that are gone | `apt remove ID` |
| RPM package (`.rpm`) | Linux | the same | the same | `dnf remove ID` |
| Mac installer (`.pkg`) | macOS | none: applications go to `/Applications`; a link in `/usr/local/bin` for a program | replaces, also removes files that are gone; takes an older one, too | macOS has none: to the Trash |
| StuffIt archive (`.sit`) | System 6 to Mac OS 9, a file or folder | none | unpack it again | to the Trash |
| Disk image (`.dmg`) | macOS | none | drag it again | to the Trash |

- **Publisher** is asked for, because the systems show one. **People start** names the file of a folder that gets the place in the menu.
- They copy files and run nothing: **Then run** and scripts need an `.upkg`.
- Links in a folder are kept if they stay inside it.
- `1.2.0-beta.1` becomes `1.2.0~beta.1`, so that `1.2.0` counts as newer.
- An `.msi` takes versions up to 255.255.65535 and no `-beta`, at most 2 GB, and no links or names that Windows doesn't know. Its product ID says which versions belong together: keep it.
  `msiexec /i FILE.msi /qn` installs it silently. It isn't signed: Windows says "unknown publisher". Sign it afterwards with your own tool if you have a certificate.
- An application in a `.pkg` always goes to `/Applications`, never over a copy that Installer finds elsewhere.
- A `.pkg` or `.dmg` can be signed: **Signature** lists the Developer IDs in this Mac's keychain, and isn't shown when there are none. Without one, macOS 15 and later open a downloaded
  `.pkg` only through System Settings, Privacy & Security, **Open Anyway**. Notarizing stays with you.
- `.deb` and `.rpm` are not signed. `apt install ./FILE.deb` and `dnf install FILE.rpm` take them; `rpm -i` of Fedora 45 wants `--nosignature`.
- An `.exe` begins with a small program of our own (`apps/updraft9x/plain`, under 800 KB) with the application's name, version and picture in it. Nothing of Updraft is installed but the uninstaller.
  - `/S` asks nothing, `/D=FOLDER` as the last argument chooses the folder. An update stays in the folder the application is in.
  - It ends with 0 (done), 1 (failed; `/S` writes the reason to its output), 2 (cancelled) or 3010 (done, restart the computer).
  - All files are checked and unpacked beside the old ones before anything is replaced. If a step fails, or the application is open, the version from before stays as it was.
  - The uninstaller removes what was installed and leaves what people put into the folder. Itself it can only move aside: a `~removed….tmp` beside the folder goes when Windows starts again.
  - It isn't signed. Signing the finished `.exe` with your own tool works; its uninstaller then has no signature.
  - A build of Updraft without this program can't make one and says so: `cmake --build build/win9x --target plain-setup` makes it with the compiler for old Windows ([old-systems.md](old-systems.md)). Releases carry it on every system.
- A `.sit` isn't compressed, and is no installer: StuffIt Expander unpacks it, and people put the folder where they want it. Made on a Mac, it keeps resource forks, types and
  creators, without which an old application doesn't run; other computers have none to keep. Names have at most 31 characters, all of them known to an old Mac.
- Agents take an `.exe`, `.msi`, `.pkg` or `.sit` like a vendor's, with a grant. They don't take the others, so **Approved release** says why it can't be made. They go back from an `.exe` with its uninstaller, as long as it is in the folder the packager chose.

On the command line, `updraftctl installer FILE|FOLDER -o OUT.deb` does the same (`updraftctl installer --help`); the ending says what is made.

Tried on an Arm Mac in containers with Debian 13 and Fedora 45: install, check, upgrade, refuse an older one (`rpm`), remove. Not tried: 64-bit Intel, other distributions,
the menu entry on a desktop. A `.pkg` of the same make was installed, upgraded and replaced by an older one in a home folder. An `.msi` was tried on Windows 11 on Arm: silent
install, upgrade, refuse an older one, remove, with names in German and Japanese, a Start menu entry, an icon and `PATH`. Not tried: its window, 64-bit Intel, Windows 10, making one on Windows or Linux. An `.exe` was tried there too, silently and in its window: install, update, an older one refused, a file in use,
a folder of one's own, remove, `PATH`, and DLLs planted beside it, which it doesn't load. On Windows 95 it installed, updated and removed silently, in an emulator. Not tried: 64-bit Intel, Windows 98 to 10, signing it. Not tried: installing a `.pkg` for the whole Mac,
signing with a Developer ID, which this Mac doesn't have, and a `.sit` in StuffIt Expander: the reader of our own clients for old Macs and The Unarchiver's `unar` unpack it, with both forks.

## Files

- An `.upkg` is complete: `updraftctl run FILE.upkg --sandbox DIR` tries it without touching the system.
- For a vendor's installer there is also a `.json`, for `updraftctl release create --external FILE.json`.

## Approved release

Choose the update folder, and the first time your approval key ([kept on this computer](approval-keys.md) if you like). The packager adds
`releases/<ID>/v<version>` to the folder: the file, `manifest.json` and its approval. Then copy the folder to your server. Make the same version for another system and it joins the release, as long as the key is the same; a system that is
there already is never replaced: give it a new version.

**Release to GitHub** asks before it publishes, then makes a release `v<version>` in the repository you name, with the manifest last. It asks once for a token with write access and keeps it in
the system's secret store. A version that is there already is refused, so one release on GitHub holds one system; use an update folder or `updraftctl release create`
for several. **Cancel** works until the upload starts. If an upload fails half way, delete that release on GitHub and try again.

**Release to a fleet server** asks first, too, then sends it to the update folder of a server that keeps one ([software-portal.md](software-portal.md)). In the console it is the server you are signed in to,
and you need the role operator; your key needs the right `release`. The packager on its own asks for the address and a token, and forgets the token when it closes. **Cancel** works at any time: the next try goes on where it stopped.

**No machine installs it yet.** An approved policy has to name the version first: `updraftctl policy promote`
or a staged rollout. In the console, **Start rollout…** opens one with the product and version filled in.

The key never goes into the release or the app's settings.

## Not verified
Packages for Windows and Linux were made and looked into on a Mac, not installed there: the `.msi`, PowerShell, `.deb` and `.rpm` commands and the menu entries. ([Installers without the agent](#installers-without-the-agent) say for themselves what was tried.)
The app itself was used on macOS only; its tests pass on Windows and Linux.
The Windows installers of the console carry it as `bin\updraft-packager.exe`, without a Start menu entry.

## Whose the installers are

Yours. Updraft's licence doesn't extend to the software in them, whatever its terms: [LICENSE-EXCEPTIONS.md](../LICENSE-EXCEPTIONS.md).
