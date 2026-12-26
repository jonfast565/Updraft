# Encrypted scripts

Scripts are always encrypted. Only the machines it is for and the people who approve it can read it, and its output comes back so that only the
approvers can. The fleet server passes both on without being able to read them. There is nothing to turn on: an agent refuses a script in clear
(`clear-text`).

It uses existing keys: the machine's own, from when it [joined](central-control.md#machines), and the key of each person's certificate.

## Sending one
Under the script the console says who will be able to read it. On the command line it is the ordinary push:

```
updraftctl fleet push --action run-script --script FILE --machine ID ...
```

- **It goes only to machines whose key somebody vouched for**, or that joined with a code you made yourself. Otherwise the server could offer a key of its own.
  Vouch for the others under **Machines, Joining** (`updraftctl fleet vouch`), or leave them out: a tick in the console, `--leave-out` on the command line.
- **Machines you choose one by one** need a name that was vouched for, too. The fleet server could otherwise swap two names, and your script would run on the wrong one.
- A machine whose key does not follow from the one somebody vouched for gets nothing. It has to join again.
- A group or "every machine" becomes the list of machines known at that moment, at most 256. One that joins later does not get the script.
- **With two approvals** everybody who may be the second approver can read the script, because they have to see what they approve.

## Reading the output
It opens with the key of whoever approved the script; with two approvals, either of them.

- **Console:** the one that sent it shows it at once. Another one does too when the key is [saved there](approval-keys.md), a retired one included, and
  otherwise offers **Open with key…**.
- **Command line:** `updraftctl fleet output ... --key FILE` and `updraftctl fleet results ... --key FILE`; with a saved key, without `--key`.

| It says | Meaning |
|---|---|
| Opened with your key | It is what the machine sent, and all of it |
| Nobody has vouched for this machine | It opens, but it can't be told whether that machine wrote it |
| Only whoever approved the script can read this | None of your keys opens it |
| Part of it is missing | The server left something out, or the agent stopped before the end |
| Part of what the server says did not come from the machine | The server's answer was changed. That part is not shown |
| Opened by the fleet server, which could have changed it | [Automation](#what-automation-approved) approved the script. It is the server's word, not the machine's |
| Not encrypted, and it can't be checked what was sent | Clear text, and nothing shows that the command was a person's and no script (see below) |

## What the server still sees
- which machines a script is for, who approved it, when, and how large it is;
- whether it ran, its exit code, the names of its checks and which passed (so keep secrets out of check names);
- how much output there was.

It can still withhold a command or a result. An outcome that differs from the one inside the encrypted output is reported as not from the machine.

## What automation approved
A script that [the fleet server approved itself](central-control.md#on-the-fleet-server), without a person, was made there: the server can read it and all it prints. Everybody who may approve scripts can read the script, but not the output with their own key; the console
and `updraftctl` show it as the server opened it, and say so: **a server that somebody took over can invent it.** Scripts that people approve stay closed to the server and to its automation.

**Who approved a script is not the server's to say.** When it calls a command automatic, or gives clear text for one, the console and `updraftctl` get the approved command and check it with the trust file they know:
- Only what automation alone approved is read as the server opened it. A command sent from this computer never is.
- Clear text is not shown for a script of a person. For what is no script of a person, such as a packages job, it is shown as before. When that can't be told, it is shown with the note above: without a root
  on this computer (`updraftctl` takes `--root`), or for a job that automation approved.
- **Old output of automation can't be read any more once its certificate left the trust file**: after `cert replace` or `cert revoke`, or when a renewal drops the certificate before. Nothing shows any longer that automation approved it.
  A certificate that only ended still does.
- Whoever has the server also has automation's key, and could approve a script of their own under the id of yours. A console that didn't send yours can't tell. It then shows *Opened by the fleet server*; for a script that a person approved, that note means something is wrong.

## What is not encrypted
Staged rollouts of a script, as the plan is stored on your computer; compliance fixes, as the server stores them; macros; network boot files; install logs; and the
output of other actions; [messages](fleet-console.md#scripts-downloads-and-install-logs), which everybody at the machine sees anyway. A script with a schedule is encrypted on its way; the machine then keeps it opened in its private state folder, because it needs it again. Files from `collect` are encrypted the same way ([collect.md](collect.md)).

## Losing a key
- **A person's key** that is lost takes the output of their scripts with it. One that leaks opens every script and output meant for it that the server, or
  a backup, still holds. There is no forward secrecy. Keys that were replaced by a renewal still open old output, so back them up too.
- **A machine's key** that leaks opens the scripts sent to that machine. After a renewal the machine keeps the key before for 31 days, for commands already on their way.

## How it works
The script is one sealed letter (`SealedLetter` in `libs/model`): its text is encrypted once with a random key (XChaCha20-Poly1305), and that key once for each reader, with a
key that only the letter's one-time key and the reader's own work out (X25519, from the Ed25519 key of the certificate). The letter is tied to the command's id and the approver's
account, and the command's approval covers all of it.

```json
"script": {"sealed": "<base64>"}
```

Each piece of output is signed by the machine over the command, machine, sequence number and stream (kind `output`), then sealed to the approvers. Who they are the agent takes from the
signatures it checked, not from the command. The last piece says how the script ended.

[Old systems](old-systems.md#commands) take and answer the same format. They have no random numbers, so they work the one-time key out from their own secret key and the text.
