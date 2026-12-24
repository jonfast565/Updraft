# Certificates, accounts and the trust file

Who may tell a machine what to do. A machine is set up with one thing, the fleet's **root certificate**; everything else it trusts follows from that.

| Certificate | Private key is kept | Issued by | Good for |
|---|---|---|---|
| Root | offline, with a backup | itself | issuing the next two, signing the trust file; nothing else |
| Service account (fleet server, build system) | on that server | root | narrow rights, without a person at the key |
| Personal account | on that person's computer | root | what needs a person: scripts, terminals, new software |
| Machine (from phase 3) | on that machine | its fleet server | saying which machine it is; never a signature for others |

All are X.509 with Ed25519 keys, so `openssl x509 -text` reads them and `openssl verify` checks them.

## The trust file

`trust.json`, beside the policy, with its signature in `trust.json.sig`. Signed by the root and by nothing else. A certificate says who somebody is; this file says what they may do.

```json
{"format": 1, "serial": 7, "issued": "2026-12-23T12:00:00Z",
 "accounts": [
  {"id": "server-berlin", "kind": "service", "label": "Berlin server", "machines": "all",
   "may": ["policy", "settings", "software"],
   "certificates": [{"key": "<base64, 32 bytes>", "from": "2026-12-23T12:00:00Z", "until": "2027-03-23T12:00:00Z", "x509": "<base64 DER>"}]},
  {"id": "alex", "kind": "person", "label": "Alex from IT", "machines": "all",
   "may": ["command:run-script", "command:terminal", "release"], "certificates": [{"...": "..."}]}],
 "require_cosign": ["run-script"],
 "revoked": ["sam"],
 "kept": {"release": ["<sha256 of a manifest>"]}}
```

- **Every member is required except `label`, `require_cosign`, `revoked` and `kept`.** An unknown member is an error.
- `certificates`: one, or two while the account is being renewed. `key`, `from` and `until` repeat what the certificate says, for clients that can't read X.509. An agent that can compares them and refuses the whole file when they differ.
- `may`: a list of rights (below). A right this program does not know is kept and grants nothing, so a newer file still reaches an older agent. Its shape is checked.
- `machines`: `"all"`, or machine ids. Never groups or categories: a server could change those and widen its own reach.
- `revoked`: ids that may not be used again. An account that is not listed is not trusted, so this list takes nothing away; it keeps an old command serial from meaning somebody else.
- `kept`: hashes of release manifests that stay good although the certificate that signed them is gone. Never for commands, policies or settings.
- A machine takes a file only with a **higher serial**. The same serial with other bytes is refused.

Refused as a whole: a key listed twice, the root's own key as an account's, a third certificate, two labels that look the same, a service account with rights outside its kind.
Not refused, only warned about where files are made: an action in `require_cosign` that fewer than two people may sign. Otherwise such a slip could hold up an urgent revocation.

## Rights

| Right | Allows | Service account | Person |
|---|---|---|---|
| `policy` | signing `channels.json` | fleet server | yes |
| `software`, `settings` | granted software, machine settings (later phases) | fleet server | yes |
| `release` | signing release manifests | build system | yes |
| `grant`, `enrol`, `protected-settings` | letting software in, vouching for machines, settings that run code (later phases) | no | yes |
| `activation` | licence answers for setup programs (phase 4) | activation server | no |
| `command:<action>` | signing that command | no | yes |

A service account holds a subset of {`software`, `policy`, `settings`}, or exactly {`release`}, or exactly {`activation`}. There is no right that means everything. One table in the code (`fleet::Rights`) lists every action with its right and who may hold it; a test fails for an action that is not in it.

## Signatures

One form for files and commands. A `.sig` file:

```json
{"format": 1, "signatures": [{"key": "<sha256 of the public key, hex>", "signature": "<base64, 64 bytes>"}]}
```

What is signed is `updraft-<kind>-v1`, a line feed, and then the raw bytes. Kinds: `trust`, `root`, `policy`, `release`, `command`. So a document signed as one kind can never be offered as another, although one key signs several.

A command travels as `{"payload": "<base64>", "signatures": [...]}` with one to four signatures. Its payload names the signer's `account`. The signature is checked first, over the raw bytes; then the payload is parsed, and `account` has to be one that signed.

**Serials** of commands are counted for each account, and apart for commands two people sign: one waiting for its second signature would otherwise be overtaken by the same person's next command.

## What an agent checks, in this order

1. The trust file: root's signature, serial, then its content and every certificate (issued **directly** by the root, right kind, account id, dates and key as listed).
2. For anything else: a signature of a listed, unexpired certificate over this kind of document; then the account's right; then its scope; only then the content.

If today is before `issued`, or before a certificate's `from`, the clock is wrong, and that is what the agent says.

## X.509 profile

| | Root | Service | Person | Machine (phase 3) |
|---|---|---|---|---|
| Subject CN | the fleet's name | account id | account id | machine id |
| Basic constraints | CA | CA, path length 0, for a fleet server; else not CA | not CA | not CA |
| Extended key usage | – | `<base>.1` | `<base>.2` | `<base>.3` |

`<base>` is `2.25.164267968751687244820210641082084361560`: an identifier made from a random UUID (ITU-T X.667), which needs no registration.

A fleet server's certificate can issue machine certificates and nothing else: an account's certificate that is not issued directly by the root is refused, or a server could make itself a person.

## Changing the root

`roots.json`, beside the trust file, is a chain: each step names the old and the new root and is signed by both. It has to be checked before the trust file, so it cannot be inside it. It comes with rotation (phase 2); until then a machine knows the root it was set up with and no other.
