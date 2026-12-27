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
| `status` | what there is |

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
| `mac-arm64` | here | Qt (`UPDRAFT_QT`), Homebrew's libraries | run |
| `linux-arm64` | Docker, Debian 13 | Docker | run |
| `linux-x64` | the same, emulated | Docker | run, but for seven cases that can't work emulated (`linux-build.sh`) |
| `windows-arm64` | the Windows VM ([windows.md](windows.md)) | the VM; it is started and stopped by itself | run |
| `windows-x64` | the same VM, with its compiler for x64 | the VM | not run |
| `old-systems` | here ([old-systems.md](old-systems.md)) | `build/windows-toolchain`, Retro68 in `build/macos9-toolchain/toolchain` (`RETRO68`); `mac-arm64` first | not run |

GitHub's own machines are not used.

## What is checked

- Every file is there, from one commit, with the right name, and nothing else.
- Windows programs are for the processor their name says; the Mac's need nothing of Homebrew.
- **Qt:** only parts under the LGPL. Virtual Keyboard, HTTP Server, Quick 3D, Charts and others are GPL or commercial, and Qt's own tools can put them into a package unasked. The list is `QT_MAY` in `check.py`.
- The licences of others are in it: `installer/licences`, which `tools/release/licences.py` writes. Run that again when a library is added.

Qt comes as files of its own, never linked in: the LGPL wants people to be able to replace it.

## Notes by Claude

Claude Code writes them (`claude`, signed in: `claude auth login`). It gets the commit messages since the last release, **which go to Anthropic**, no code, and has no tools. What it is told is in `tools/release/notes-prompt.md`; `UPDRAFT_NOTES_MODEL` names another model.
It can be wrong: read them.

## Approving it for a fleet

A GitHub release is for people. Agents install only what a person approved: take the `.upkg` files from `build/release/<version>` and go on with [self-update.md](self-update.md).

## Still open

- **Macs:** the apps have no Developer ID, so macOS warns the first time. `UPDRAFT_CODESIGN_IDENTITY` names a certificate; notarizing isn't built.
  They need the macOS version that this Mac's Homebrew builds for. The table of downloads says which.
- **Windows:** the installers have no code signature, so SmartScreen warns. There are no `.msi` files: WiX's licence is the owner's to accept.
- **Windows, licences:** libidn2, libunistring and libiconv (LGPL) are linked into our programs there. Before a release goes to others, they have to become DLLs, or what is needed to link again has to come along.
- Mac OS X 10.4 to 10.8 isn't built: it needs Apple's old SDK.
