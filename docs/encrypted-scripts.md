# Encrypted scripts

A `run-script` command can be encrypted so that only the machines it names, and the person who signed it, can read the
script. Its output comes back encrypted to the signer. The fleet server passes both on without being able to read them.

## Turning it on
Each machine's owner decides, in the agent's config:

```json
"scripts": {"enabled": true, "interpreters": ["sh"], "encryption": "on"}
```

| `encryption` | Meaning |
|---|---|
| `"off"` (default) | Encrypted scripts are refused with `sealed-off`. |
| `"on"` | Both kinds are taken. The machine's public keys go into its reports. |
| `"required"` | Only encrypted ones are taken. A script in clear is refused with `clear-text`. |

It needs `report.commands`, like every command. The machine's key is the one screen sharing and terminals use
(`<state_dir>/desk.key`), so one fingerprint covers all three: `updraftd desk-fingerprint` prints it on the machine.

## Sending one
- **Console:** the confirmation has an **Encrypt** box. It is ticked when every chosen machine has a key.
- **Command line:** `updraftctl fleet push --action run-script --script FILE --encrypt ...`

A group or "every machine" becomes the list of machines known at that moment (at most 256). One that joins later does not
get the script.

## Reading the output
The key that signed the script opens its output.

- **Console:** the console that sent it shows it at once. Another one does too when the key is
  [saved there](signing-keys.md), a retired one included, and otherwise offers **Open with key…**.
- **Command line:** `updraftctl fleet output ... --key FILE` and `updraftctl fleet results ... --key FILE`; with a saved key, without `--key`.

What it says about the output:

| Note | Meaning |
|---|---|
| Opened with your key | It is what the machine sent, and all of it. |
| Can't tell yet whether the machine wrote it | This computer has not met the machine's key. |
| Part of it is missing | The server left something out, or the agent stopped before the end. |
| Part did not come from the machine | The server's answer was changed. Those parts are not shown. |

## Whose key is it?
The server hands out the machines' keys, so **the first key seen for a machine is taken on trust**. A hostile server could
give its own then. To rule that out, compare the fingerprint shown when you send with `updraftd desk-fingerprint` on the
machine. A key that was compared for screen sharing or a terminal in the console counts as compared here too.

After that the key is remembered, in one file shared by the console and `updraftctl` (`updraft-fleet/machine-keys.json` in the user's
data folder; `UPDRAFT_MACHINE_KEYS` names another for `updraftctl`):

- **A different key** is refused until a person accepts it: **Accept the new key** in the console, or
  `updraftctl fleet machine-keys --forget ID`. That is expected only after the machine was installed again.
- **A machine that had a key and now shows none** blocks sending until you untick Encrypt. Nothing is sent in clear by itself.

`updraftctl fleet machine-keys` lists what is known.

## What the server still sees
- which machines a script is for, who signed it, when, and how large it is;
- whether it ran, its exit code, the names of its checks and which passed (so keep secrets out of check names);
- how much output there was.

It can still withhold a command or a result. An outcome that differs from the one inside the encrypted output is reported as not from the machine.

## What is not encrypted
- **Scripts that need two signatures.** The second person has to read what they sign, so the two can't be combined.
- **Staged rollouts of a script**, and compliance fixes as the server stores them.
- Macros, network boot files, install logs and the output of other actions. Files from `collect` are sealed already
  ([collect.md](collect.md)).

## Losing a key
- **A signing key** that is lost takes the output of its scripts with it. One that leaks opens every script and output signed
  with it that the server, or a backup, still holds. There is no forward secrecy.
- **A machine's key** that leaks opens the scripts sent to that machine.

## How it works
The script object is encrypted once with a random key (XChaCha20-Poly1305), tied to the command's id and the signer's public
key. That random key is sealed (libsodium `crypto_box_seal`) to each machine and to the signer. The signature covers all of it:

```json
"script": {"sealed": "...", "keys": ["one per machine, in the order of machines"], "own": "...", "seal_to": "..."}
```

Each piece of output is signed by the machine over the command, machine, sequence number and stream, then sealed to `seal_to`. The
last piece says how the script ended. Agents from before this refuse such a command.
