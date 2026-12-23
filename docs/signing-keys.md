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
