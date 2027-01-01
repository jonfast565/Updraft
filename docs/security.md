# Security: what whoever runs Updraft should know

How it is built and what was found is in [SECURITY-AUDIT.md](SECURITY-AUDIT.md). Nobody outside the project has reviewed it yet: [outside-review.md](outside-review.md) is for whoever does.

## What it rests on

- **A machine believes one certificate,** the fleet's root. The root says in the trust file whose key may approve what: [central-control.md](central-control.md). Keep its key offline.
- **Approvals are checked on the machine,** over the exact bytes and before anything is read: policy, releases, packages, settings, commands. The fleet server and the web server with the updates only pass them on. [What a stolen server can do](stolen.md).
- **A policy only moves forward.** Its number grows, and a machine refuses an older one, or the same one with other content.
- **A download counts once its size and hash fit** the approved manifest. Until then it has another name.
- **Tokens stay where they belong:** they are never sent along with a redirect, written to a log or kept with a download.

## Keys

**One stolen key can approve whatever its account may,** until it is revoked or its certificate ends. For commands you can ask for two people, not for policies and releases. [When a key is lost or stolen](approval-keys.md#when-a-key-is-lost-or-stolen).

## A policy ends

After 90 days, unless `updraftctl policy expire DAYS` (or `never`) says otherwise. From then on nothing new starts: no install, no update, no move off a recalled version. What is installed stays, recalls still hold, and approved commands still work.

Any approval renews it, also `policy renew`. The console says so a month before. A fleet server that approves renews its own.

## Older versions

A machine goes back only on a person's word: [central-control.md](central-control.md#going-back-to-an-older-version). At the machine itself:

- Nobody can install or go back to a version that was recalled.
- An older version needs a release made with `--allow-downgrade`. Recalls that a person approved, and going back after a failed install, always work.
- **The last update can be undone without that,** when the version before is the one this machine had right before, the update is less than `undo_window_hours` old (72), its release wasn't made with `--no-undo`, and whoever asks is an administrator or the agent's own user.
  When any of it is unknown, the answer is no, and it says why.

## On the machine

- The agent's folder belongs to its user or root, and nobody else may write there. The agent sees to that, and doesn't start otherwise. It refuses a settings file that others can write.
- Anyone who can reach the agent may ask for its status, products and history, and have it look for updates. Everything else takes an administrator or the agent's own user.
- The daemon's files are readable by all users (`umask 022`), so the software it installs works for them.
- The switches that give away most: `scripts`, `terminal`, `desktop.unattended`, `desktop.microphone`, `manage.control`, `accounts`, `automation`. All are off from the start, and `locks` keeps them so: [agent-settings.md](agent-settings.md).

## Packages outside of an agent

A setup program that somebody double-clicks checks the package only when it knows a root:

- `updraftctl approve-package FILE.upkg` writes `FILE.upkg.sig`, and `updraftctl sfx` puts it into the installer.
- Build `updraft-setup` with `-DUPDRAFT_SETUP_ROOT=root.pem`. It then refuses everything that this fleet didn't approve, and takes no other `--root`.
- Without a built-in one, `--root FILE` turns the check on, and `--sha256 HEX` pins one file. **With none of these a package isn't checked,** and silent runs say so.

Setup works on a private copy, so the file can't be changed in between.
