# Making installers

An installer is a script and the files it installs, packed into one `.upkg`. Agents install that as it is; for people there are wrappers in each system's own format.

| You want | Use |
|---|---|
| A package from files you already have, without a script | the [packager](packager.md). It also makes installers that need no Updraft on the computer |
| To write a script with a preview of its pages | the [script IDE](ide.md) |
| To publish somebody else's installer | [external-installers.md](external-installers.md) |
| The command line | this page |

## A script in 30 seconds

```
updraftctl lint      examples/hello-app/hello.uds
updraftctl package   examples/hello-app/hello.uds --payload examples/hello-app/payload -o /tmp/hello.upkg
updraftctl run       /tmp/hello.upkg --sandbox /tmp/sb --instdir /tmp/sb/inst --save-log /tmp/hello.log
updraftctl uninstall /tmp/hello.upkg --log /tmp/hello.log --sandbox /tmp/sb
```

Each step is written down before it runs, so a failure at any point puts everything back. `--sandbox` keeps all of it in one folder, registry included.
The language is in [uds-grammar.md](uds-grammar.md), with [how to debug a script](uds-grammar.md#debugging-scripts). [examples](../examples) has two, and `tools/vscode-uds` colours scripts in VS Code.

## Running a setup

`updraft-setup` is the wizard, a silent installer and the uninstaller.

| Option | |
|---|---|
| `/S` or `--silent` | without a window. `--verbose` prints each step, `--log FILE` writes them down |
| `/PAGE.options.EDITION=pro`, `--set NAME=VALUE` | answers. An unknown page or field is an error |
| `--lang de` | language of the wizard |
| `--modify DIR`, `--repair DIR` | [change or repair](uds-grammar.md#changing-and-repairing-an-installation) what is installed |
| `--uninstall` | |
| `--root FILE`, `--sha256 HEX` | install only a package that this fleet [approved](security.md#packages-outside-of-an-agent), or that has this hash |

| Exit code | |
|---|---|
| 0 | done |
| 1 | failed, everything was put back |
| 2 | cancelled |
| 3 | wrong options |
| 4 | no administrator rights |
| 5 | [activation](uds-grammar.md#license-activation) refused, or its server didn't answer |
| 6 | the computer lacks what the script [requires](uds-grammar.md#prerequisites) |

A terminal shows a bar. `UPDRAFT_PROGRESS=lines` prints a line for every 10 % instead, for logs, and `off` nothing.

## One file for Windows and Linux

`updraftctl sfx PKG -o setup.exe` puts the package behind `updraft-setup-static`, which needs nothing else on the computer.
`--sign-cmd "signtool sign /fd SHA256 /a {file}"` runs your signer afterwards, and refuses the result if the package can't be read any more.

**Not on a Mac:** `codesign` refuses a program with something appended. Use one of the next three.

## Mac

```
updraftctl macapp dist/app.upkg -o Acme.app --sign-cmd "codesign --force --deep --options runtime -s 'Developer ID Application: …' {file}"
updraftctl dmg Acme.app -o Acme.dmg
updraftctl pkg Acme.app -o Acme.pkg --set EDITION=pro --sign "Developer ID Installer: …"
```

- **`macapp`** makes an app of the wizard with the package in it. Its name, version and icon come from the script (`MacBundleId`, `Name`, `Version`, `WizardIcon`). `--deploy-tool macdeployqt` adds Qt.
- **`dmg`** puts it on a disk image beside a link to Applications.
- **`pkg`** is for device management. The app goes to `/Library/Application Support/Updraft/Setup/`, then runs silently with the answers of `--set` and `--sections`. Uninstalling isn't part of a `.pkg`.
- **Notarizing** is yours: `xcrun notarytool submit … --wait`, then `xcrun stapler staple`. `updraftctl` never handles Apple credentials.

## Linux: `.deb` and `.rpm`

```
updraftctl deb app.upkg -o acme.deb --stub updraft-setup-linux-x64 --arch amd64 --maintainer "…"
updraftctl rpm app.upkg -o acme.rpm --stub updraft-setup-linux-x64 --arch x86_64
```

They are written without dpkg or rpm, so on any system. `--stub` is `updraft-setup-static` for that system and processor. The package brings the setup and the `.upkg`, and runs the setup silently: the product ends up where the script says, and an agent can update it as if it had installed it.

| | Setup and package | Log |
|---|---|---|
| `.pkg` | `/Library/Application Support/Updraft/Setup/<App>.app` | `/Library/Logs/Updraft/<id>-setup.log` |
| `.deb`, `.rpm` | `/usr/lib/updraft/setup/<product>/` | `/var/log/updraft/<product>-setup.log` |

- Removing the package uninstalls the product. `1.2.0-beta.1` becomes `1.2.0~beta.1`.
- Once an agent updated the product, `dpkg -l`, `rpm -q` and `pkgutil` still show the version that was packaged.
- `--agent-config FILE`, also for `pkg`, puts [an agent's settings](agent-settings.md) in place when there are none. A file that agents would refuse is refused here.
- The packages have no signature: rpm needs `--nosignature`.

## Delta updates

A delta is what changed between two packages. Agents fetch it in place of the whole package when they still have the old one.

- `updraftctl release create --delta-from OLD.upkg NEW.upkg` makes and adds it, more than once if you like. With `--to dir:PATH`, `--delta-last 3` does so for the last three releases there. It says what each update will download, and leaves out what saves less than 20 %.
- By hand: `updraftctl delta OLD.upkg NEW.upkg -o X.udelta`, then `release create --delta 1.0.0=X.udelta NEW.upkg`.
- The agent rebuilds the package and checks it against the approved manifest. If anything is off, it downloads the whole one.
- Packages over 1 GiB get none, and neither does the first update after a setup installed the product: the agent has no old package then.

## Updraft's own installers

How they are built is in [releases.md](releases.md) and [building.md](building.md#windows-installers).
