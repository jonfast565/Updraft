# Your key, your certificate, and two people

Every person who approves has a key of their own. The fleet's **root certificate** says whose key it is, and the **trust file** what it may approve: [central-control.md](central-control.md) has the formats and the checks. This page is how to use them. In the windows the root's key is called the **main key**.

## Setting up a fleet
On macOS and Linux the console does all of this at once: [**Set up a fleet…**](fleet-console.md#a-new-fleet). By hand it goes like this.

```
updraftctl cert root "Acme"                                    # root.pem and root.key. Keep root.key offline, with a copy
updraftctl cert request alex                                   # on Alex's computer: a key in its key store, and alex.csr
updraftctl cert issue alex.csr --fingerprint 1a2b3c4d --may policy,release,commands --label "Alex from IT" \
    --root root.pem --root-key root.key --trust trust.json     # writes trust.json and trust.json.sig
```

- Publish `trust.json` and `trust.json.sig` beside `channels.json`. **Without them a machine does nothing it is told.**
- Machines get `root.pem` and nothing else: `updraftctl fleet init --root root.pem` puts it into `agent.json` as `root_certificate`. The fleet server takes it as `--root root.pem`.
- For another person, `cert request` is **Keys, New key…, Me, to approve** in the console on their own computer: the key is made and kept there, and the request goes to the server.
- Tell each console which fleet it works for: **Keys, Main key, Choose root certificate…**, or `updraftctl fleet trust root.pem`. Take the file from a person, never from the server. The accounts then come from the server by themselves.
- **To let the fleet server approve versions and rollouts**, start it with `--updates DIR --root root.pem --approve-as server-berlin --approval-keys DIR2`. It makes a key, leaves a request and prints the key's fingerprint when it starts. Read it there, then grant the key in the console (**Accounts, Approvals, Grant…**), which asks for at least its first 8 characters, or with
  `updraftctl cert issue server-berlin --fingerprint 1a2b3c4d --service --may policy,settings,software --server URL …`. Then nobody needs a key for those; a signed-in admin is enough.
- **A key that nothing proves** is granted only with its fingerprint: `cert issue`, `cert replace` and a renewal without proof take `--fingerprint`, at least the first 8 characters. Have whoever made the key read them out, by phone for example: `cert request` and `updraftctl key show` print them.
  What waits on a server is shown without them, because a server that was broken into would show its own key's. A key made on this computer needs none.
- A build system is a service: `cert issue build.csr --fingerprint … --service --may release`. Give it its key in `UPDRAFT_APPROVAL_KEY`.

Rights are `policy`, `release`, and one for each command, such as `command:run-script`; `commands` stands for all of today's. An action added later is nobody's until somebody grants it. `--machine ID` limits an account to some machines.
`--automation` instead makes an account that approves without a person: [what it can and can't do](central-control.md#automation).

## Looking after it

```
updraftctl cert show trust.json            # who may do what, and until when
updraftctl cert allow alex --may ...       # change it
updraftctl cert status --server URL        # and which requests wait there
updraftctl cert renew --server URL         # all that prove themselves: about four times a year
updraftctl cert renew alex.csr             # one, from a file; without proof it takes --fingerprint, too
updraftctl cert drop alex FINGERPRINT      # end the first, once everything is approved with the second
updraftctl cert revoke sam                 # end an account at once, for good
updraftctl cert replace alex new.csr       # its key was stolen: another account in its place
updraftctl cert mode two-people            # how much needs a person
```

Those that change something take `--root`, `--root-key`, and `--server URL` or `--trust FILE`, and make a file with a higher serial. A machine takes it at its next check. An account has one certificate, or two while it is being renewed.

**In the console** this is **Keys**: who waits, people, services, and **Renew all**. Your own renewal is prepared 30 days before the end and left with the server by itself, when you are signed in as an operator or an admin. Limits to single machines are set with `--machine` only, and the root is changed in the terminal only.

![Who may approve](screenshots/accounts-11-signing-light.png)

A certificate that has ended approves nothing more; what is installed stays and machines go on running. The server approves its policy again by itself. A policy a person approved needs `updraftctl policy approve-again` by then. Releases in the server's update folder stay good at each renewal; others need `release create` again. After `cert drop` and `cert revoke` the policy has to be approved again too.

## Keeping the key on your computer

The console, the packager and `updraftctl` share one saved key, in the macOS Keychain, the Windows Credential Manager or, on Linux, the Secret Service. `cert request` puts it there. A key you have in a file:

- **In the console:** leave **Remember on this computer** ticked in the first dialog that asks, or use **Keys, Your approval keys, Choose key file…**
- **On the command line:** `updraftctl key import FILE`

```
updraftctl key show [--json]              # fingerprints, never a key
updraftctl key remove FINGERPRINT --yes
updraftctl key backup FILE                # one file that only a recovery code opens
updraftctl key restore FILE
```

Saving another key retires the first: it approves nothing more, but still opens files and output that were encrypted for it. A key made with `cert request` while one is in use waits as **Next**, and takes over by itself once the trust file has its certificate.

**In the console and the packager a saved key is used without asking.** A key field appears only when none is saved, when it can't be read, or when it did not do: for example as the second approval on what you approved yourself. To approve with another key from now on, save that one in Settings.

**Which key `updraftctl` uses:** the file you give (`--key FILE`), then `UPDRAFT_APPROVAL_KEY`, then the saved one. A file that can't be read is an error; the saved key does not step in.

| Sent on the click | Asked about first |
|---|---|
| start, resume, suspend a VM; take a snapshot or a picture of its screen; pause or resume a job; wake one machine | everything else: pushes, scripts, rollout rings and recalls, stopping, deleting, reverting, second approvals |

Even those on the left are asked about when they need two people or come with a warning.

**Anything that runs in your account can approve for your fleet while you are logged in.** If that is too much, don't save the key, or make dangerous actions need two people.

On a Mac, one entry of the Keychain (*Updraft keys and sign-ins*) opens all that is saved, which is encrypted in `~/Library/Application Support/updraft-fleet/secrets`. So macOS asks once, not once for each key, and not at all for the console, the packager and `updraftctl` where they were installed when the entry was made: choose **Always Allow**, because *Allow* is good for one time only.
macOS knows a new version as the same program by its signature. A program without a certificate has another one after every build, and macOS asks again; `-DUPDRAFT_CODESIGN_IDENTITY="<your certificate>"` signs each build with yours. A computer without a secret store can't save a key; choose the file each time.

### The GitHub token

Publishing to GitHub needs a token. It is saved beside the key, one for each GitHub address, and approves nothing: `updraftctl key github [--api URL]` asks for it, unseen; `--forget` removes it. `--token-file` and `GITHUB_TOKEN` come first.

## Two people

`updraftctl cert two-people install,run-script,...` names the commands that need the approvals of two different people, each allowed that command. Two keys of one account are one person, and a service is never one.

| Action | Recommendation | Why |
|---|---|---|
| `run-script` | two | runs anything as the agent's user |
| `install`, `rollback` | two | installs software; a vendor installer can be named with a licence |
| `packages`, `netboot`, `vm` | two | root through a package; reinstalling machines; new machines on the owner's networks |
| `fetch` | one, or two where a script runs what it brings | fills a folder; runs nothing by itself |
| `job` | one | only stops, pauses or resumes work that was already approved, and stopping has to be quick |
| `check-now`, `pause`, `resume` | one | `pause` holds updates back, so give it to few people |

`desktop` and `terminal` are live sessions and can't wait for a second person. Where any action needs two, a machine opens no [terminal](terminal.md) at all, because one person with a shell could do alone whatever needs two.

**Take every action that can run code, or it is worth little:** the agent often runs as root, and a script or package that one person may approve alone can rewrite `agent.json`, root certificate included. Plan three people for each such action, so that one lost key does not stop you.

### Approving as the second person

```
updraftctl fleet push ... --action run-script --script fix.sh --group lab --two-people
updraftctl fleet pending --server URL
updraftctl fleet approve cmd-1a2b3c4d5e6f7a8b --server URL
updraftctl fleet deny cmd-1a2b3c4d5e6f7a8b --server URL
```

The second person sees every field and the full text of the script, read from the bytes the first person approved, and approves those same bytes. Characters that would hide or reorder text show as `<U+202E>`. It cannot be approved when the first approval is not genuine, belongs to no account or to one that may not approve the action, when the bytes hold anything the program does not show, or by the same person.

While it waits, commands one person approves go on as usual. Two things end the wait:
- **It expires.** The time counts from the first approval; 24 hours is the default.
- **A newer one for two people runs first** on the same machine, if the same person approved it first. The older one is then refused there, because a relay must never be able to run commands out of order. The review says so when older ones wait.

On the server: `GET|POST /admin/pending`, `POST /admin/pending/<id>/cosign`, `POST /admin/pending/<id>/decline`. It needs `--root`.

## What a machine says when it refuses

| Code | Meaning |
|---|---|
| `unknown-key` | approved by a key of no account |
| `certificate-ended` | the approver's certificate has ended, or was dropped |
| `clock-wrong` | the machine's date is before the trust file or the certificate was made |
| `bad-signature` | a signature is not the named key's for these bytes |
| `not-allowed` | that account may not approve this, or not for this machine |
| `cosign-missing` | the action needs a second person |
| `serial-ahead` | the command's serial is more than a day ahead of the clock |
| `automation-off` | no person approved it, and this machine's owner has not turned on `automation.enabled` |

A result says who approved, by fingerprint; the console puts the names from the trust file to them. `updraftctl fleet doctor MACHINE` says which trust file a machine has.

## When a key is lost or stolen

- **Lost:** make a new one with `cert request`, then `cert renew alex.csr --fingerprint …` and `cert drop` the old one. It has no proof, so its owner reads out the fingerprint. The last certificate of an account can't be dropped.
- **Stolen:** make a new one under another id, then `cert replace alex new.csr --fingerprint …`, and publish at once. The old id can't be used again.
- **Stolen, as well:** machines that can't reach the update source go on believing it until they can, or until its certificate ends. So deny what waits, end the sessions of the account if somebody was signed in on the same computer, and look through the results for that key's fingerprint.
- **The root's key lost:** nothing new can be trusted once the present certificates end. Keep the copy.
- **The root's key stolen:** whoever has it can issue anything. Machines have to be set up again with a new root. `cert change-root` is for a root that is getting old, not for a stolen one: whoever has it could approve the change too.
