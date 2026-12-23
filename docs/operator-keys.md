# Operators' keys and second signatures

By default a machine takes fleet commands signed with one key, the publisher's (`public_key`). Whoever holds a copy of it
can do whatever the machine's owner turned on, a script as root included. This page is about the two settings that change
that. Both are in the agent's own config; no command can change them, and neither can the fleet server.

```json
"command_keys": [
  {"key": "<base64 Ed25519 public key>", "label": "Alex from IT", "actions": ["install", "rollback", "check-now", "run-script"]},
  {"key": "<base64 Ed25519 public key>", "label": "Sam",          "actions": ["install", "run-script"]},
  {"key": "<base64 Ed25519 public key>", "label": "Night desk",   "actions": ["check-now", "pause", "resume", "job"]}
],
"require_cosign": ["install", "run-script"]
```

- **`command_keys`** lists each operator's public key (the `.pub` file `updraftctl keygen` writes), what to call them, and
  the actions that key may sign. There is no "all actions" word: an action added in a later version is nobody's until
  the owner lists it.
- **`require_cosign`** lists the actions that need two valid signatures from two different keys, each allowed that action.
- With neither set, nothing changes: the publisher key signs commands as before.

**Once `command_keys` is set, `public_key` signs policies and manifests only.** It signs commands if, and only if, it is
in the list like any other key.

The config is refused as a whole, with the reason, when it is wrong or could never work: a setting of the wrong type, an
empty list, an unknown field or action, a key listed twice (also in another spelling), a key that may sign nothing, a
cosigned action that fewer than two keys may sign, or a label that is not what it looks like. A label is one line of at
most 60 characters with no control, invisible or text-direction characters, and no two may differ only by case, accents'
encoding or the kind of space. Letters from different alphabets that look alike are not caught. A label may be left out.
A refused config stops the agent from starting, so check it on one machine first.

## Which actions to cosign

| Action | Recommendation | Why |
|---|---|---|
| `run-script` | cosign | runs anything as the agent's user |
| `install`, `rollback` | cosign | installs software; a vendor installer can be named with a licence |
| `packages`, `netboot`, `vm` | cosign | root through a package; reinstalling machines; new machines on the owner's networks |
| `fetch` | one signature, or cosign where a script runs what it brings | fills a folder; runs nothing by itself |
| `job` | one signature | only stops, pauses or resumes work that was already signed for, and stopping has to be quick. Any key allowed `job` can stop work another operator started |
| `check-now`, `pause`, `resume` | one signature | `pause` holds updates back, so give it to few keys |

`desktop` and `terminal` are live sessions and can't be cosigned. Where any action is, the machine opens no
[terminal](terminal.md) at all, because one person with a shell could do alone whatever needs two.

**Cosign every action that can run code, or it is worth little:** the agent often runs as root, and a script or package
that one person may sign alone can rewrite `agent.json`, this list included.

## Signing a command as the second person

In the console, choose the keys file in **Settings, Operators' keys**: a JSON file with the same `command_keys` and
`require_cosign` as the machines (the agent's config itself also works, but it holds the report token). It is how the
console knows whose signature is whose and which actions need two; the server is never asked. The CLI takes it as
`--keys FILE` or `UPDRAFT_COMMAND_KEYS`.

```
updraftctl fleet push ... --action run-script --script fix.sh --group lab --key ALEX_KEY --keys keys.json --cosign
updraftctl fleet pending --server URL --token ADMIN --keys keys.json
updraftctl fleet cosign cmd-1a2b3c4d5e6f7a8b --server URL --token ADMIN --key SAM_KEY --keys keys.json
updraftctl fleet decline cmd-1a2b3c4d5e6f7a8b --server URL --token ADMIN
```

The second person sees every field and the full text of the script, read from the bytes the first person signed, and signs
those same bytes. Characters that would hide or reorder text show as `<U+202E>`. It cannot be approved when the first
signature is not genuine, when it is by a key that is not in the reviewer's file ("unknown key") or that may not sign the
action, when the bytes hold anything the program does not show, or with the key that signed first.

**While it waits,** commands one person signs go on as usual and do not get in its way. Two things end the wait:
- **It expires.** The time counts from the first signature, so allow for the second person's reply (24 hours is the default).
- **A newer cosigned command runs first** on the same machine. The older one is then out of date there and is refused,
  because a relay must never be able to run two commands out of order. The review says so when older ones wait: approve
  the oldest first, or push it again.

## What an agent does with a command

1. Reads the envelope, and checks each signature over the raw payload bytes with the key it names. Bytes no listed key
   signed are not read any further.
2. Then the payload: format, expiry, issue time, serial, target.
3. Then the list: is each of those keys allowed this action, and are there enough of them? One key counts once, however
   often it appears.

Refusals about keys are reported once and show in the history with key fingerprints, which the console turns into the
names in its own keys file:

| Code | Meaning |
|---|---|
| `unknown-key` | a signature is by a key this machine does not list |
| `bad-signature` | a signature is not the named key's for these bytes |
| `key-not-allowed` | that key may not sign this action |
| `cosign-missing` | the action needs a second signature |
| `serial-ahead` | the command's serial is more than a day ahead of the clock. Give `--keys` (or set the keys file in the console): without it, a push counts on from the highest serial on the server, even one no machine would take |

A result says who signed (`signers`: fingerprints only; names stay on the machine). The agent's own log has the names.

## The wire format

One signature, unchanged, read by every version:

```json
{"payload": "<base64>", "signature": "<base64>"}
```

Two signatures over the same payload bytes; `key` is the SHA-256 of the raw public key in hex. Their order means nothing:

```json
{"payload": "<base64>", "signatures": [{"key": "<64 hex>", "signature": "<base64>"}, {"key": "<64 hex>", "signature": "<base64>"}]}
```

The payload of the second form says `"v": 2` instead of `"v": 1`. So the need for two signatures is part of what was
signed: rewritten as the first form, it is refused by every agent, whatever the version. Agents count the serials of
the two kinds apart (`after` and `after_cosigned` in the report), each strictly upwards.

On the server: `GET|POST /admin/pending`, `POST /admin/pending/<id>/cosign`, `POST /admin/pending/<id>/decline`.

## Rolling it out to a running fleet

1. **Update the server, the consoles and every agent first.** An older agent does not know `command_keys` and ignores it:
   it would go on trusting the publisher key alone. The same happens if an agent is rolled back to such a version.
2. **Give each operator a key** (`updraftctl keygen`), kept on their own machine. Plan at least three keys for each action
   you cosign, so that one lost key does not stop you.
3. **Set `command_keys` on one test machine**, with the publisher key in the list and every action you use today, and
   restart its agent. Nothing else changes. Then on the rest, with your configuration management.
4. **Have each operator push a `check-now`** and look for `unknown-key` or `key-not-allowed` in the results.
5. **Take the publisher key out of `command_keys`**, and put it away offline.
6. **Add `require_cosign`**, one host group at a time. During this step a command signed once is refused where two are
   needed (`cosign-missing`), and a cosigned one is never sent to a machine without a key list, so push to the groups
   separately.

## When a key is lost or stolen

- **Lost:** nobody else has it. Add the operator's new key, remove the old one, restart the agents. Do both in
  one edit: a cosigned action left with fewer than two keys makes the config one that is refused.
- **Stolen:** at once, on the server, change the admin token (without it nothing new can be sent) and decline what waits.
  Then remove the key from `command_keys` on every machine and restart the agents, and from the operators' keys files.
  Until then the thief can sign alone what that key may sign alone; for cosigned actions they can only ask, so tell the
  others to approve nothing from that key. Look through the results for that key's fingerprint.
  A command it already helped sign can run until it expires, unless the key is gone from the list.
- **The publisher key stolen:** replace `public_key` everywhere, with a key that is **not** in `keys.json`: a machine goes on following
  a [chain](key-chain.md) its key is in, and the thief can add to that one. Then sign the policy and manifests with the new key. Second
  signatures do not cover policies or manifests. Every machine's id in the console changes, because it is made with that key.
- **Two operators' keys stolen:** the same as one stolen publisher key before. Remove both.
