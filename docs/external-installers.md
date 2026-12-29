# Vendor installers (MSI, setup.exe, .pkg, .dmg, Qt Installer Framework)

An artifact in an approved manifest may be a vendor's installer instead of an `.upkg`. The agent downloads and verifies it like any
package, then runs it unattended. Because that runs someone else's code as the agent's user (often root or SYSTEM), **a person
has to grant it for each product**, unless a machine's settings [do without](#without-a-grant).

## Publishing
```
updraftctl external add Setup.msi --platform windows-x64 -o win.json                       # hosted by you: hashed, uploaded with the release
updraftctl external add Notes.dmg --platform macos-arm64 --signer-team ABCDE12345 -o mac.json   # an application on a disk image
updraftctl external add --url https://vendor.example/qt.run --platform linux-x64 \
    --type qtifw --license-name LGPL-3.0 --license-url https://... -o linux.json            # pinned to the vendor: downloaded once to hash it
updraftctl release create --product qt --version 6.11.0 --external win.json --external linux.json --to dir:/srv/updates
```
The [packager](packager.md) does the same from a window, and works out most of it by itself.

Type is sniffed (`msi`, `pkg`, `dmg`, `nsis`/`inno` from the file's strings) or given with `--type`; `.sit` is only for the clients for
[old Macs](old-systems.md). `--arg` (repeatable, an argv array, never a shell string), `--success-code`, `--reboot-code`, `--timeout-min`, `--root`, `--signer-team` / `--signer-subject`
fill the `installer` block. Placeholders: `{file}` and `{root}` only.

Default silent arguments per type: msi `msiexec /i {file} /qn /norestart`; nsis `/S`; setup programs of [our own](packager.md#installers-without-the-agent) are `custom`, so give them `--arg /S` (the packager does it by itself); inno `/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /SP-`;
pkg `installer -pkg {file} -target /`; qtifw `--accept-licenses --accept-obligations --default-answer --confirm-command install [--root {root}]`.
Explicit `args` replace the defaults.

A script is published the same way: `.bat`, `.cmd`, `.sh` and `.applescript` files are recognised as `custom`. The agent starts a `custom` file directly, so on macOS and Linux
its first line must name what runs it, for an AppleScript `#!/usr/bin/osascript` (not tried). The clients for [old systems](old-systems.md) need no such line.

## Applications on a disk image (`.dmg`, macOS)
Nothing on the image is started. The agent copies the one application on it into the applications folder:

- **Where to:** the product's `install_dir`, else `/Applications`, or `~/Applications` for a per-user agent.
- **One application** at the top of the image. None or several: refused. For an image with a `.pkg`, publish the `.pkg`.
- **Only the same application is replaced** (same bundle identifier), in one step. Something else under that name stays, and the install fails.
- **Its signature** must be whole. If the manifest names a Team ID, the application must be signed by that team **and** notarized by Apple.
- **No licence is accepted for anyone:** an image that shows one before it opens is refused, and so is an encrypted one.
- **Not while it is open.** The update waits, with reason `in-use`; the agent window says so. The agent looks every minute and
  installs once the application is closed. It never closes it.
- **Going back** needs no `uninstall`: the image stays in the cache, and the older one is installed again. An application that was there before the agent
  is kept once, in `applications/<product>/replaced` in the agent's state folder.
- An application whose **file name** changes with its version is installed beside the old one.

**Order when you start using it:** update `updraftfleetd` first (an older one doesn't know the reason `in-use`), then the agents, then publish the first
`.dmg`. An agent that doesn't know the type refuses the whole manifest.

For your own software an `.upkg` stays the better choice: smaller updates, a journal, and rollback of everything it did.

## Who allows it
A person with the right `grant`, once for each product; there are no lists on the machines ([software-portal.md](software-portal.md#grants)):

```
updraftctl catalog --server URL grant qt --vendor-installer --vendor-host download.qt.io --license LGPL-3.0
```
- Without `--vendor-installer` only an Updraft package of that product installs.
- `--vendor-host`: a pinned download, and every redirect hop, must stay on these hosts. The update source's `Authorization` is never sent to them. A name may be written in Unicode (`bücher.de`); it is kept and compared in its ASCII form (`xn--bcher-kva.de`), and a
  name that is not valid under IDNA 2008 (for example one with a zero-width character) is refused.
- `--license`: an installer naming a licence the grant does not list is refused (the error shows the licence text URL).
- A machine's owner can turn all of them off: `"external_installers": {"enabled": false}`, and lock it.

### Without a grant
`"external_installers": {"without_grant": true}` is off unless somebody switches it on. In the console it is a protected setting, so a person approves it. Then:

- **The products that the machine's own settings name** (`products`) need no grant for a vendor's installer: the approved release and the approved policy are enough. Going back needs none either.
- **Software from the catalogue** still needs its grant.
- **A grant that somebody withdrew still counts:** that installer doesn't run until there is a new grant. A machine learns of it with the catalogue, so one that can't fetch it doesn't know.
- **Licences are not asked about.** Whoever publishes the release accepts them.
- A pinned download, and every redirect, has to stay on the server that the approved manifest names, or on those of a grant. A vendor that redirects to another server needs a grant that names it.

Whoever may approve releases, a build system included, can then run any program on these machines, often as root or SYSTEM, once the policy names that version.

## What the agent does
1. The approved manifest's SHA-256 and size are the root of trust; the file is verified after download and **again immediately before launch**.
2. If the manifest names a `signer`, macOS checks it (`pkgutil --check-signature` for `.pkg`, `codesign` otherwise) against the Team ID. The signature has to be
   valid, not only name the team.
   Windows checks the Authenticode signature inside the file: valid, trusted, not revoked (asked online, so the machine must reach the
   certificate authority), and signed by exactly `--signer-subject`: the common name or the whole subject
   `(Get-AuthenticodeSignature FILE).SignerCertificate.Subject` prints. A Team ID alone is refused there, a subject alone on macOS.
   On Linux a declared signer cannot be checked, so the installer is **refused**, not run unchecked.
   The clients for old systems check it in their own ways ([old-systems.md](old-systems.md#who-signed-an-installer)).
3. It starts without a shell, with a scrubbed environment (no `DYLD_*`/`LD_PRELOAD`, fixed `PATH`), a private working directory, the manifest's
   timeout and cancel support. Exit codes: `success_codes` succeed, `reboot_codes` succeed and log a restart warning, anything else fails with the
   output's tail.
4. A vendor installer is **not journaled**: a failed install is reported as failed, not rolled back. The cached file is deleted after a success
   (installers are large) unless the uninstall or going back needs it. It cannot be used for the updater itself.

## Rollback (needs an `uninstall` in the manifest, except for a `.dmg`)
`updraftctl external add ... --uninstall` (msi: `msiexec /x {file} /qn /norestart`) or `--uninstall-program /abs/path --uninstall-arg ...`
(`{root}` and `{file}` are filled in; the program must be an absolute path, never looked up on PATH) records how to remove that version.
Rolling back (`agent rollback`, an undo, or the automatic rollback after a failed health check) then **uninstalls the installed version and runs
the older version's installer**, both under the same gates, timeout and exit-code rules. If the uninstall fails the older installer is **not** run
and the installed version is left as it was; if the uninstall works but the older installer fails, nothing is recorded as installed.
Without an `uninstall`, rollback is refused up front with the reason. An msi's uninstall needs the cached `.msi`, so it is kept (and re-hashed
before use); if the cache pruned it, the rollback fails safely. The older installer is fetched again, so a pinned vendor URL must still serve it.
The uninstall command is unverified on Windows and for Qt's MaintenanceTool (its exact arguments depend on the Qt release): test it first.

## Attended installers (Qt's online installer, anything that asks questions)
`updraftctl external add ... --attended` marks the installer as not silent. The agent downloads and verifies it, then **holds** it ("ready",
reason `attended`). The per-user agent window shows **Run installer** (CLI: `updraftctl agent launch PRODUCT [VERSION]`), which re-verifies the
file and starts it in your session with only the manifest's own `args`. A system-scope service refuses: it must never open a window as root.
Updraft cannot see how a vendor GUI ends, so it **never records the version as installed**; the log says the installer was started.
Credentials (a Qt Account) are typed by you into the vendor's installer, never put in a manifest.

## Licences from the console
`updraftctl fleet push install ... --accept-license LGPL-3.0` (and the "Licence accepted" field under **Send…**) puts the licence name into
the approved command. Agents with a grant for the product's vendor installer then accept that licence for that product until they
restart. The publisher is accepting on behalf of the fleet: only do it for licences you may accept.

## In the console
With `report.state` on, the agent flags products installed by a vendor installer (`delivery: "vendor"`, nothing else about the installer), and the Software page shows "Vendor installer" (or "on N" machines) under the product.

## Not covered
- **`.dmg` as root into `/Applications`** was tried in a virtual machine with System Integrity Protection off, where macOS kept nobody from it. Elsewhere it may ask for its "App Management" permission before a background agent may replace
  an application that another program installed.
- **Qt's online installer needs a Qt Account sign-in**, which cannot be unattended: publish it as attended. Use a Qt installer you are allowed to redistribute or pin an offline one;
  whether Qt publishes one for open-source use, and its redistribution terms, should be checked with Qt before relying on this.
- On Windows 11 an agent installed a setup program made by the [packager](packager.md#installers-without-the-agent), updated it, and went back after a recall. **Agents before 0.33.0 can't install an `.msi`:**
  they give Windows Installer a path it doesn't open (error 1619). 0.33.0 writes it as Windows wants it, and Windows Installer took the file under such a path; the agent itself has not been tried with it since.
- Vendor installers on Linux are written but not verified there. The Authenticode check was tried on
  a Microsoft program, not on a vendor's `.msi`.
- Qt's online installer still needs a person: attended mode only gets the verified file in front of them.
