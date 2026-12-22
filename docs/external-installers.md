# Vendor installers (MSI, setup.exe, .pkg, Qt Installer Framework)

An artifact in a signed manifest may be a vendor's installer instead of an `.upkg`. The agent downloads and verifies it like any
package, then runs it unattended. Because that runs someone else's code as the agent's user (often root or SYSTEM), **it is off
until the machine's owner turns it on**.

## Publishing
```
updraftctl external add Setup.msi --platform windows-x64 -o win.json                       # hosted by you: hashed, uploaded with the release
updraftctl external add --url https://vendor.example/qt.run --platform linux-x64 \
    --type qtifw --license-name LGPL-3.0 --license-url https://... -o linux.json            # pinned to the vendor: downloaded once to hash it
updraftctl release create --key release.key --product qt --version 6.11.0 --external win.json --external linux.json --to dir:/srv/updates
```
Type is sniffed (`msi`, `pkg`, `nsis`/`inno` from the file's strings) or given with `--type`; `.dmg` is refused. `--arg` (repeatable,
an argv array, never a shell string), `--success-code`, `--reboot-code`, `--timeout-min`, `--root`, `--signer-team` / `--signer-subject`
fill the `installer` block. Placeholders: `{file}` and `{root}` only.

Default silent arguments per type: msi `msiexec /i {file} /qn /norestart`; nsis `/S`; inno `/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /SP-`;
pkg `installer -pkg {file} -target /`; qtifw `--accept-licenses --accept-obligations --default-answer --confirm-command install [--root {root}]`.
Explicit `args` replace the defaults.

## Agent config (all off by default)
```json
"external_installers": { "enabled": true, "products": ["qt"], "hosts": ["download.qt.io"], "licenses": ["LGPL-3.0"] }
```
- `products`: only these product names may use a vendor installer.
- `hosts`: a pinned download, and every redirect hop, must stay on these hosts. The update source's `Authorization` is never sent to them. A name may be written in Unicode (`bücher.de`); it is kept and compared in its ASCII form (`xn--bcher-kva.de`), and a
  name that is not valid under IDNA 2008 (for example one with a zero-width character) is refused.
- `licenses`: an installer naming a licence the owner has not listed is refused (the error shows the licence text URL).

## What the agent does
1. The signed manifest's SHA-256 and size are the root of trust; the file is verified after download and **again immediately before launch**.
2. If the manifest names a `signer`, macOS checks it (`pkgutil --check-signature` for `.pkg`, `codesign` otherwise) against the Team ID.
   Windows checks the Authenticode signature inside the file: valid, trusted, not revoked (asked online, so the machine must reach the
   certificate authority), and signed by exactly `--signer-subject`: the common name or the whole subject
   `(Get-AuthenticodeSignature FILE).SignerCertificate.Subject` prints. A Team ID alone is refused there, a subject alone on macOS.
   On Linux a declared signer cannot be checked, so the installer is **refused**, not run unchecked.
3. It starts without a shell, with a scrubbed environment (no `DYLD_*`/`LD_PRELOAD`, fixed `PATH`), a private working directory, the manifest's
   timeout and cancel support. Exit codes: `success_codes` succeed, `reboot_codes` succeed and log a restart warning, anything else fails with the
   output's tail.
4. A vendor installer is **not journaled**: a failed install is reported as failed, not rolled back. The cached file is deleted after a success
   (installers are large) unless the uninstall needs it. It cannot be used for the updater itself.

## Rollback (needs an `uninstall` in the manifest)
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
`updraftctl fleet push install ... --accept-license LGPL-3.0` (and the "Licence you accept" field in the Push wizard) puts the licence name into
the signed command. Agents with `external_installers.enabled` and the product listed then accept that licence for that product until they
restart. The publisher is accepting on behalf of the fleet: only do it for licences you may accept.

## In the console
With `report.state` on, the agent flags products installed by a vendor installer (`delivery: "vendor"`, nothing else about the installer), and the Software page shows "Vendor installer" (or "on N" machines) under the product.

## Not covered
- **Qt's online installer needs a Qt Account sign-in**, which cannot be unattended: publish it as attended. Use a Qt installer you are allowed to redistribute or pin an offline one;
  whether Qt publishes one for open-source use, and its redistribution terms, should be checked with Qt before relying on this.
- MSI installs on Windows and vendor installers on Linux are written but not verified on those systems. The Authenticode check was tried on
  a Microsoft program, not on a vendor's `.msi`.
- Qt's online installer still needs a person: attended mode only gets the verified file in front of them.
