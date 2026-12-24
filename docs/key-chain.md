# One signing key after another

A machine is installed with one public key (`public_key`). `keys.json`, beside the policy, says which key follows it, so that a
publisher can [change keys](signing-keys.md#a-new-key-every-90-days) without touching the machines. Two keys are valid at once while the machines catch up, never more.

## What a machine does

- It asks for `keys.json` before each policy check: from the update source, and from its fleet server, which hands over the one in its
  update folder with the answer to a report (only to machines with `report.commands` on). A source that had none is asked once a day, and at once when a signature fails.
- It follows a chain only from a key it already trusts. Who delivers the file does not matter, and it carries no signature of its own.
- A file that is shorter than what it knows changes nothing. A chain that tells another story is refused and
  reported; the other chains in the file still count.
- What it learned is in its state database. `agent.json` is never written, and the machine's id stays the same.
- If that record is damaged, it accepts nothing new until it is installed again: the key in `agent.json` may have been retired.
- Releases signed by a retired key still install if the publisher listed them when retiring it. Policies and commands do not.
- It refuses to take *itself* back to a version that knows only the retired key.

An operator's key in `command_keys` can be followed in the same way. The next key has exactly the rights and label of the one before,
and **the two count as one person** where two signatures are needed. If the owner lists both, each keeps its own rights.

The [clients for old systems](old-systems.md) follow `keys.json` too. They send no reports, so nobody can see whether they have.

## The file

```
{"format": 1, "chains": [{"root": "<base64 key>", "steps": [
  {"payload": "<base64>", "signatures": [{"key": "<base64 key>", "signature": "<base64>"}]}]}]}
```

A payload is JSON, and the signatures are over its bytes:

```
{"type": "updraft-key-step", "format": 1, "root": "<base64 key>", "sequence": 1, "previous": "<sha256>",
 "action": "add" | "retire", "key": "<base64 key>", "manifests": ["<sha256>", ...]}
```

- `previous` is the SHA-256 of the payload before; for the first step, of `updraft-key-root|` followed by the 32 bytes of the root.
- **add** is signed by a valid key and by the new one.
- **retire** is signed by the other valid key, and only that. `manifests` lists the releases that stay good; `add` has no such member.
- A key never comes back, and is in one chain only. Unknown members make the whole file invalid.
- At most 1 MB, 65 chains, 512 steps and 8000 manifests in a step.

## Limits

- **It does not undo a theft.** Whoever holds a valid key can add one of their own, and a machine that hears them first stays with
  them. See [when a key is lost or stolen](operator-keys.md#when-a-key-is-lost-or-stolen).
- An agent from before this feature knows only its `public_key`. Update every agent before retiring a key.
- A new installer, `agent.json` or netboot file should carry the current key. One with an older key works as long as the machine can
  read `keys.json`.
