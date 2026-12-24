# Signing keys on your computer

Machines run only what is signed with a key they trust. The console, the packager and `updraftctl` can keep that key for
you, so that you choose its file once.

## Saving a key

- **In the console:** the first dialog that needs a key asks for its file. Leave **Remember on this computer** ticked. Or use
  **Settings, Signing keys, Save a key…**
- **On the command line:** `updraftctl key import signing.key`

The key goes into the macOS Keychain, the Windows Credential Manager or, on Linux, the Secret Service. All three programs
share it. The file you chose is neither changed nor deleted: **keep a copy somewhere safe and offline.** Without the key nobody
can update your machines.

A key saved for *commands* signs releases too, unless you save another for *releases*. A releases key never signs commands.

## What still asks

| Sent on the click | Asked about first |
|---|---|
| start, resume, suspend a VM; take a snapshot or a picture of its screen; pause or resume a job; wake one machine | everything else: pushes, scripts, rollout rings and recalls, stopping, deleting, reverting, second signatures |

Even those on the left are asked about when they need two signatures or come with a warning.
**Use another key…** in a dialog signs that one thing with a file.

## Which key is used

1. The file you give: `--key FILE`, or **Use another key…**. One that can't be read is an error; the saved key does not step in.
2. On the command line, `UPDRAFT_SIGNING_KEY` (the key itself, for CI).
3. The saved key.

If the system refuses to hand the key out, the dialog comes back with the reason. The console does not ask the system again until
you click **Use the saved key**.

## Looking after them

```
updraftctl key import FILE [--for commands|releases]
updraftctl key show [--json]              # fingerprints, never a key
updraftctl key remove FINGERPRINT --yes
```

Saving another key for the same purpose retires the first: it signs nothing more, but still opens files and output that were
encrypted for it. Machines must trust the new key before you do this: [how one key follows another](key-chain.md).

## A new key every 90 days

In **Settings, Changing the signing key, Set up…** (publishing has to be set up first). You are asked once for:

- **A recovery code**, which you write down. It opens the backup of your keys, and it is saved nowhere.
- **A folder for the backup**: one encrypted file, written again before each new key is used.
- **The GitHub repositories your releases are in.** Releases in the update folder are found without this.
- **Whether any machines never report**, such as [old systems](old-systems.md).

From then on it happens while the console is open:

1. A new key is made and backed up, and the machines are told about it. The old key still signs.
2. When every known machine trusts the new key, the published policy is signed with it, and so is everything after that.
3. When every machine has taken that policy, the old key is retired. Releases it signed stay installable.

Settings lists each machine that holds this up, and why. **Nothing goes on because time went by.** Bring the machine back, or use
**Forget machine…** or **Go on without them…**. A machine that never learns the new key has to be installed again. If there are
machines that never report, the old key is retired only when you say so.

- **Update every agent first.** One that can't follow a [change of keys](key-chain.md) holds it up.
- **One computer changes the keys.** On the others, save the new key when they say that theirs is retired: `updraftctl key import`, or
  **Restore a backup…**. The same goes for the key in a CI system.
- Put the new public key into new installers, `agent.json` and netboot files (**Copy the public key**).
- A separate key for *commands* is not changed. It is in the list of whoever owns the machines.
- It is no help against a **stolen** key: see [when a key is lost or stolen](operator-keys.md#when-a-key-is-lost-or-stolen).

Without a console, run it from a timer, once a day:

```
updraftctl key rotation setup --server URL --to dir:PATH|github:OWNER/REPO --backup FILE --silent-machines yes|no [--repo OWNER/NAME]...
updraftctl key rotation run                 # 0: nothing to wait for, 3: waits for machines, 1: a problem
updraftctl key rotation status | now | off
updraftctl key rotation go-on --skip ID...
updraftctl key restore FILE                 # asks for the recovery code
```

If this computer is lost: restore the backup on another one, then set this up there again. It goes on where it was.

## The GitHub token

Publishing to GitHub needs a token. It is saved beside the keys, one for each GitHub address, and signs nothing:

```
updraftctl key github [--api URL]         # asks for it, unseen
updraftctl key github --forget
```

`--token` and `GITHUB_TOKEN` come first. Settings, Publishing and the packager save the same one.

## What you should know

**Anything that runs in your account can sign for your fleet while you are logged in.** If that is too much, don't save the key, or
make dangerous actions need [two people](operator-keys.md).

On a Mac, macOS may ask once for each program whether it may read the key another one saved. A program you built yourself has a new signature after every build, so it may ask again after each. Configure with `-DUPDRAFT_CODESIGN_IDENTITY="<your certificate>"` to sign each build with the same certificate.

A computer without a secret store can't save a key; choose the file each time.
