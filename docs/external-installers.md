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
- `hosts`: a pinned download, and every redirect hop, must stay on these hosts. The update source's `Authorization` is never sent to them.
- `licenses`: an installer naming a licence the owner has not listed is refused (the error shows the licence text URL).

## What the agent does
1. The signed manifest's SHA-256 and size are the root of trust; the file is verified after download and **again immediately before launch**.
2. If the manifest names a `signer`, macOS checks it (`pkgutil --check-signature` for `.pkg`, `codesign` otherwise) against the Team ID.
   On other systems a declared signer cannot be checked, so the installer is **refused**, not run unchecked.
3. It starts without a shell, with a scrubbed environment (no `DYLD_*`/`LD_PRELOAD`, fixed `PATH`), a private working directory, the manifest's
   timeout and cancel support. Exit codes: `success_codes` succeed, `reboot_codes` succeed and log a restart warning, anything else fails with the
   output's tail.
4. A vendor installer is **not journaled and cannot be rolled back or undone** from Updraft; a failure is reported as failed. The cached file is
   deleted after a success (installers are large). It cannot be used for the updater itself.

## Not covered
- **Qt's online installer needs a Qt Account sign-in**, which cannot be unattended and whose credentials must never be put in a manifest. An
  attended mode ("agent verifies, the user runs it") is not built. Use a Qt installer you are allowed to redistribute or pin an offline one;
  whether Qt publishes one for open-source use, and its redistribution terms, should be checked with Qt before relying on this.
- The Windows paths (MSI, Authenticode) and Linux are written but not verified on those systems.
- Licence acceptance is a machine-config setting; a Push-wizard checkbox signed into the command is not built.
