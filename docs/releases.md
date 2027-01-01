# Releasing a version

`tools/release/release.sh` builds the version on `main` for every platform on one Mac, has Claude write the notes and puts the release on GitHub as a draft. You read it and publish it.

```
tools/release/release.sh            # notes, builds, checks, draft. Says so if this version is released already
tools/release/release.sh publish    # after you looked at the draft
```

Raise the version first ([versions.md](versions.md)). Each step also runs alone:

| | |
|---|---|
| `build [PLATFORM...]` | builds and tests. What is built from this commit already stays, so run it again after a failure |
| `check` | see below |
| `notes` | writes `notes.md` anew; the one before becomes `notes.before.md`. `--since v0.27.0` says since when |
| `draft` | makes or replaces the draft. Only who may write to the repository sees it, and there is no tag yet |
| `publish` | compares GitHub's files with the checked ones, then makes the draft and its tag `v<version>` public |
| `approve` | approves it for the computers that keep Updraft up to date by themselves. It shows the files and asks first |
| `renew` | every 90 days: renews the approval key, the policy, the grants and what is released. It asks for the main key |
| `keys` | the keys behind `approve`, made in windows, once. `keys publish` after that |
| `status` | what there is, and what is approved until when |

`--without windows-x64,linux-x64` releases without them, and the notes say so. `--no-tests` leaves the tests out. `--commit REF` tries a commit that isn't on `main`; it can't be released.

## Where things are

All of it is in `build/release/` of the main checkout:

| | |
|---|---|
| `<version>/<platform>/` | the files of a release |
| `<version>/notes.md` | the notes. Edit them before `draft`; the table of downloads is added by itself |
| `logs/` | what the builds said |
| `src/`, `work/` | the released commit in a checkout of its own, and the build folders. Safe to delete; the next build then takes longer |

## Platforms

| Platform | Built | Needs | Tests |
|---|---|---|---|
| `mac-arm64` | here | Qt (`UPDRAFT_QT`), Homebrew's libraries, with `md4c` and `fpc` for the help | run |
| `linux-arm64` | Docker, Debian 13 | Docker | run |
| `linux-x64` | the same, emulated | Docker | run, but for seven cases that can't work emulated (`linux-build.sh`) |
| `windows-arm64` | the Windows VM ([windows.md](windows.md)) | the VM; it is started and stopped by itself; `mac-arm64` first, which makes its help | run |
| `windows-x64` | the same VM, with its compiler for x64. Also the `.msi` for Windows 2000 to 8.1, whose programs are built here first | the VM, `build/windows-toolchain`, Docker for the old help; `mac-arm64` first | not run |
| `old-systems` | here ([old-systems.md](old-systems.md)) | `build/windows-toolchain`, Retro68 in `build/macos9-toolchain/toolchain` (`RETRO68`), `build/riscos-toolchain`, Docker; `mac-arm64` first | not run |

GitHub's own machines are not used.

## What is checked

- Every file is there, from one commit, with the right name, and nothing else.
- Windows programs are for the processor their name says; the Mac's need nothing of Homebrew.
- The installers for old systems hold the right clients, whole, in this version.
- **Qt:** only parts under the LGPL. Virtual Keyboard, HTTP Server, Quick 3D, Charts and others are GPL or commercial, and Qt's own tools can put them into a package unasked. The list is `QT_MAY` in `check.py`.
- The help is in them: a Help Book in the Mac's programs, a `.chm` in Windows', a `.hlp` for old Windows.
- Updraft's licence and those of others are in it: `installer/licences`, which `tools/release/licences.py` writes. Run that again when a library is added or `LICENSE` changes.

What is under the LGPL comes as files of its own, never linked in: people have to be able to replace it. That is Qt, and libidn2 with libunistring and libintl.
Windows programs have their libraries linked in, so they do without libidn2: Windows' own ICU turns host names into ASCII (`WindowsIcu`).

## Notes by Claude

Claude Code writes them (`claude`, signed in: `claude auth login`). It gets the commit messages since the last release, **which go to Anthropic**, no code, and has no tools. What it is told is in `tools/release/notes-prompt.md`; `UPDRAFT_NOTES_MODEL` names another model.
It can be wrong: read them.

## Approving it for computers without a fleet

`release.sh approve`, after `publish`, approves the agent, Updraft, Updraft Fleet and the server with the approval key of `release.sh keys`. The clients for [old systems](old-systems.md#the-client-itself) go with the agent; where the package of one is missing, nothing is approved. It adds a manifest for each to the release and pushes the branch `updates`. **They install by themselves from then on.**

**Once**, before the first time, on the Mac that releases are made on:

```
tools/release/release.sh keys
```

Windows lead through it. It makes two keys:

- **The main key** goes into a file where you say, best on a USB stick, with a second copy elsewhere. It doesn't stay on the Mac. Whoever has it decides what Updraft installs.
- **The approval key** stays in the Mac's keychain, apart from those of your fleets.

Then put the text of `build/release/keys/root.pem` between BEGIN and END, on one line, into `UPDRAFT_HOME_ROOT` (`cmake/UpdraftHome.cmake`), and run `release.sh keys publish`: it puts who may approve on the branch `updates`.
Only versions built after that offer to keep themselves up to date.

**Every 90 days:** `release.sh renew`. It asks for the main key's file once, and then all of it is good for another 90 days:

- a new approval key, and the policy approved with it
- which packages may be installed. Between two renewals `approve` leaves these alone
- the released versions the policy names, now and before. The main key's owner vouches for them, so nothing is built or approved anew; a manifest that isn't what was approved ends it all

From 30 days before the end, every `release.sh` says so. If it is interrupted after the key was made, run it again: it goes on from there and doesn't ask again.
After the end it still works, but `updraftctl` shows the policy and the catalogue and asks once whether they are what you approved. Until then computers stay on the version they have.

**The repository is public** since 2026-12-29, so computers need no token, and all of its history can be read: never commit a key, a token or personal data, not even for a moment.

The `.deb` of the agent is approved with the packages, because agents that came as a `.deb` [update by it](self-update.md#an-agent-from-its-deb). Keep old releases on GitHub: a machine's way back may be fetched from there.

## Approving it for a fleet

A GitHub release is for people. Agents install only what a person approved: take the `.upkg` files from `build/release/<version>` and go on with [self-update.md](self-update.md).

## Still open

- **Macs:** the apps have no Developer ID, so macOS warns the first time. They are signed with the certificate that `git config updraft.codesign "Apple Development"` names on the Mac releases are made on, so that macOS doesn't ask about the keychain again after an update; `UPDRAFT_CODESIGN_IDENTITY` names another. The name in the certificate can be read in every release. Notarizing isn't built.
  They need the macOS version that this Mac's Homebrew builds for. The table of downloads says which.
- **Windows:** the installers have no code signature, so SmartScreen warns.
- Mac OS X 10.4 to 10.8 isn't built: it needs Apple's old SDK.
- `release.sh approve` leaves the old systems out: without a fleet, their clients update from an approved folder of yours, or with a newer installer.
