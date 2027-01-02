# Certificates, accounts and the trust file

Who may tell a machine what to do. What each part is worth to a thief: [stolen.md](stolen.md). A machine is set up with one thing, the fleet's **root certificate**; everything else it trusts follows from that.

| Certificate | Private key is kept | Issued by | Good for |
|---|---|---|---|
| Root | offline, with a backup | itself | issuing the next two, signing the trust file; nothing else |
| Service account (fleet server, build system) | on that server | root | narrow rights, without a person at the key |
| Personal account | on that person's computer | root | what needs a person: scripts, terminals, new software |
| Machine | on that machine | its fleet server | saying which machine it is; never a signature for others |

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
 "kept": {"release": ["<sha256 of a manifest>"], "grant": ["<sha256 of a grant>"]}}
```

- **Every member is required except `label`, `require_cosign`, `revoked` and `kept`.** An unknown member is an error.
- `certificates`: one, or two while the account is being renewed. `key`, `from` and `until` repeat what the certificate says, for clients that can't read X.509. An agent that can compares them and refuses the whole file when they differ.
- `may`: a list of rights (below). A right this program does not know is kept and grants nothing, so a newer file still reaches an older agent. Its shape is checked.
- `machines`: `"all"`, or machine ids. Never groups or categories: a server could change those and widen its own reach.
- `revoked`: ids that may not be used again. An account that is not listed is not trusted, so this list takes nothing away; it keeps an old command serial from meaning somebody else.
- `kept`: hashes of release manifests and of grants that stay good although the certificate that signed them is gone. Never for commands, policies or settings.
- A machine takes a file only with a **higher serial**. The same serial with other bytes is refused.

Refused as a whole: a key listed twice, the root's own key as an account's, a third certificate, two labels that look the same, a service account with rights outside its kind,
and [automation](#automation) for all machines, with any other right than its seven, or with a certificate of more than 30 days.
Not refused, only warned about where files are made: an action in `require_cosign` that fewer than two people may approve. Otherwise such a slip could hold up an urgent revocation.

## Rights

| Right | Allows | Service account | Person | [Automation](#automation) |
|---|---|---|---|---|
| `policy` | approving `channels.json` | fleet server | yes | no |
| `settings` | [everyday settings](#settings) of machines | fleet server | yes | no |
| `software` | approving the [software catalogue](software-portal.md) | fleet server | yes | no |
| `release` | approving release manifests | build system | yes | no |
| `enroll`, `protected-settings` | vouching for machines, settings that could run code | no | yes | no |
| `grant` | [letting software in](software-portal.md#grants) | no | yes | no |
| `activation` | licence answers for setup programs (phase 4) | activation server | no | no |
| `command:<action>` | approving that command | no | yes | seven of them |
| `unlimited-time` | with the right for the command: sessions of more than 480 minutes, and administrator rights for more than 7 days or for good. The machine checks it | no | yes | no |

A service account holds a subset of {`software`, `policy`, `settings`}, or exactly {`release`}, or exactly {`activation`}. There is no right that means everything. One table in the code (`fleet::Rights`) lists every action with its right and who may hold it; a test fails for an action that is not in it.

## Automation

An account of the kind `automation` approves commands without a person, for AI clients and for looking into faults. Its key lies on a fleet server, so whoever takes over that server has it, too. That is why it is kept small,
by the trust file **and** by each machine:

- Named machines only, never `"all"`, and at most 50 over all automation accounts together. Every machine refuses a trust file with more. The console names those that lead to others: the fleet server's own computer and hosts of virtual machines.
- Only `check-now`, `install`, `rollback`, `restart`, `run-script`, `packages`, `job` and `file-job`. A trust file that gives it anything else is refused as a whole. **Versions before 0.48 refuse one with `file-job`:** update every machine before you grant it.
- A certificate lasts 30 days at most (31 are taken, for clocks that differ). It is never renewed along with the others: a person picks it, or it ends.
- It approves alone, once and at once: no script with a schedule, never as one of two people. An action in `require_cosign` stays closed to it. An approval it adds to somebody else's command counts for nothing.
- Scripts of people that wait for a second approval are not encrypted for it.
- **`automation.enabled`** in the machine's settings has to be on. It is off by default, protected (the fleet server can't set it) and can be locked. Otherwise the machine refuses with `automation-off`, for good: turning it on later runs nothing that was refused before.
- **`file-job`** reaches the one folder in `automation.build_folder`, which is protected and empty from the start. It may send into that and get out of it, and nothing else, and `files` has to be on, too. What it is for: [an old machine as a step of a build](build-pool.md#an-old-machine-as-a-step).
- In the mode `people` it loses its rights.

Grant it in the console under **Keys** with the kind *Automation*, or with `updraftctl cert issue bot.csr --fingerprint … --automation --may command:run-script --machine ID`. `cert allow ID --may … --machine ID` changes both later. `cert revoke` ends it for good.

### On the fleet server

`automation: {"account": "bot-berlin", "keys": "<folder>"}` in the fleet server's settings, or `--automate-as` and `--automate-keys`. It needs `updates` and `root`, and an account and a folder of its own, apart from
[the server's approver](#the-servers-approver), whose rules for the folder and the fingerprint hold here too. A key that was granted to an account of another kind approves nothing.

- **Who can cause a command:** only an [access key](mcp.md#what-a-key-may-do) that an admin ticked `run` for. No session. An AI client uses it at `/mcp`, a build with `updraftctl fleet push --automatic`.
- It approves one command at a time with a reason, for at most 20 machines and 4 hours (15 minutes unless said otherwise), and at most 60 in an hour. It refuses what the machines would refuse, accepts no licences, and controls only the work of its own commands.
- **It reaches only machines that a person [vouched for](#machines), key and name**, with every action and not only scripts: whoever asks picks a machine by what it calls itself. One that has another name or key since, or is shut out, gets nothing until a person looked at it.
  Only the work of automation's own commands can be stopped, paused and resumed anywhere.
- A script is encrypted for its machines, for automation, and for everybody who may approve scripts, so that people can read what ran. If they are more than 64, it approves none.
- Files it sends were locked by a key that the server knows, so the server can read them. What a machine sends back is locked for the run of `updraftctl` that asked.
- **Stop automation** (console: at each such command, and under **Keys, Everyday work**; `updraftctl fleet automation stop`; or an AI client): from the role operator. It holds across a restart, works also when the option was removed since, and takes back for good what no machine has fetched yet. What already runs goes on.
  Only an admin turns it on again. Stopping is a matter of the server: whoever took that over is stopped only by `cert revoke`, or by the machines' owners.
- The record names the person, their key and the reason. In the lists of commands it is marked **Automatic**.

`GET /admin/automation` says what it may do, on which machines, and what it waits for.

**Update all machines first**, agents and the clients for old systems. One from before this refuses a whole trust file that lists the kind `automation`, and with it every later revocation.

## Signatures
What the windows and `updraftctl` call an approval is, in the files, a signature made with a person's approval key (or the server's own). This chapter and the ones on certificates use the technical word.

One form for files and commands. A `.sig` file:

```json
{"format": 1, "signatures": [{"key": "<sha256 of the public key, hex>", "signature": "<base64, 64 bytes>"}]}
```

What is signed is `updraft-<kind>-v1`, a line feed, and then the raw bytes. Kinds: `trust`, `root`, `policy`, `release`, `command`, `request`, `machine`, `proof`, `vouch`, `settings`, `session`, `output`, `nearby`, `package`, `activation`. So a document signed as one kind can never be offered as another, although one key signs several.

A command travels as `{"payload": "<base64>", "signatures": [...]}` with one to four signatures. Its payload names the signer's `account`. The signature is checked first, over the raw bytes; then the payload is parsed, and `account` has to be one that signed.

**Serials** of commands are counted for each account, and apart for commands two people sign: one waiting for its second signature would otherwise be overtaken by the same person's next command.

## What an agent checks, in this order

1. The trust file: root's signature, serial, then its content and every certificate (issued **directly** by the root, right kind, account id, dates and key as listed).
2. For anything else: a signature of a listed, unexpired certificate over this kind of document; then the account's right; then its scope; only then the content.

If today is before `issued`, or before a certificate's `from`, the clock is wrong, and that is what the agent says.

## X.509 profile

| | Root | Service | Person | Machine |
|---|---|---|---|---|
| Subject CN | the fleet's name | account id | account id | machine id |
| Basic constraints | CA | CA, path length 0, for a fleet server; else not CA | not CA | not CA |
| Extended key usage | – | `<base>.1` | `<base>.2` | `<base>.3` |

`<base>` is `2.25.164267968751687244820210641082084361560`: an identifier made from a random UUID (ITU-T X.667), which needs no registration.

A fleet server's certificate can issue machine certificates and nothing else: an account's certificate that is not issued directly by the root is refused, or a server could make itself a person.

## Machines

Every machine has a key of its own. It makes the key itself, keeps it in its state folder, and signs each request to the fleet server with it. There is no token that all machines share.

**Joining.** An admin or operator makes a code, for one machine or several, with an end date. On the machine: `updraftd enroll --code CODE`, which [finds the server](finding-servers.md) on the same network (from elsewhere with `--server` and `--root`), or `enroll_code` in its config, which is used once and then forgotten.

- A code has two halves of 128 bits. The machine sends the first; the server knows only its hash. **The second never goes to the server.** The machine makes a check value with it over its new key, and only the person who made the code can
  verify that: the secret half is worked out from that person's own key, so nothing has to be kept.
- So a console can tell whether the key the server shows is really the machine's. It then **vouches**: a statement *this key is that machine's, and this is its name*, signed with the person's key (right `enroll`), which every other console can check.
  Without the code, compare the fingerprint that `updraftd fingerprint` shows on the machine.
- **Another name** than the one vouched for, or a first one, is shown as a warning until somebody vouches for it: the name comes from the fleet server, which could swap two of them. Rename a machine, and it takes one click under **Machines, Joining** (`updraftctl fleet vouch ID --name NAME`).
  Machines vouched for before 24 December 2026 have to be vouched for once more. A console that asks you to compare each of them right after that update is no attack.
- A machine that nobody has vouched for works: it reports, and gets updates and settings. It is only not proven to be the one it says.
- A known machine can't join a second time unless an admin allows it (**Let join again…**), so a code doesn't let anybody take a machine's place.

**Every request** has `Authorization: Updraft-Machine …`: a signature (kind `proof`) over method, path, the body's hash, a name of this server, a number for this start of the agent, and a counter. So it counts once, here, and for this body only.
A machine can report only about itself and is told only what is for it.

- **A copied disk.** Two machines with one key take turns with their start numbers. That is noticed, and both have to join again.
- **A machine set back to a snapshot** has a counter that was used before. The server tells it where to go on.
- **Shut out** counts from the next request on.

**Renewing.** After 60 days the machine makes a new key by itself, signed by the old one too, so what was vouched for goes on being vouched for. A server with a signing account also gives each machine an X.509 certificate, for 90 days at most;
who a machine is goes by the key.

**Old systems** have no random numbers fit for a key: theirs is worked out from the code's secret half. They have no TLS, so requests travel in a sealed envelope, `POST /v1/old` on a port of its own: `{"format": 1, "from": "<machine's key>", "to": "<server's key>",
"box": "…"}`, encrypted with a key that only the two can work out. The answer comes back the same way and brings the randomness for the next request and for a new key. `GET /v1/old` tells the server's key, which the client looks up in the trust file.
Whoever gets hold of **one** of the two private keys can read what was recorded before.

On the command line: `updraftctl fleet enroll-code`, `enrolled`, `vouch`, `shut-out`, `let-in`, `join-again`. On the server: `POST /v1/enroll`, `POST /v1/renew`, `GET /admin/enrollment`, `/admin/enrollment/codes`, `POST /admin/machines/<id>/vouch` and `/access`.

## Settings

The console decides, a machine's owner can say no. What the fleet sets for all machines, for a value of a machine category (in the order of the categories), for a group and for one machine is put together in this order; the later one wins, setting by setting. The result is signed **for that one machine**, with a rising number,
and laid over its `agent.json`.

| | Approved by | Examples |
|---|---|---|
| Everyday | the fleet server, for a signed-in admin | schedule, install mode, groups, what is reported, whether scripts, terminals, services and logs or vendors' installers are allowed at all; of the operating system `system.firewall`, `system.screen_lock` and `system.updates`, which only make a machine stricter |
| Protected | a person with the right `protected-settings` | anything that names a program, a path, a host or where software comes from: `products`, `source.*`, `terminal.shell`; `desktop.unattended`; `accounts.enabled`; `automation.enabled`; what people may [do with more rights](self-service.md) (`self_service.services`, `self_service.admin`); `system.apply` and what it writes of its own: services, files, registry values, preferences ([the operating system's settings](system-settings.md)) |
| Software | the fleet server, for the same admin (right `software`) | which software of the catalogue is [assigned](software-portal.md#assigning) there, and which requests were denied. Made from assignments, never set by hand |
| Only in the machine's own file | nobody | `root_certificate`, `locks`, `report.url`, `machine_id`, `state_dir`, `scope`, proxy, tokens, `netboot`, programs for VMs |

`SettingsSchema` in `libs/model` is the only list; a test looks at each entry. Switching scripts on does not run any: each script still needs a person's key.

- **`locks`** in `agent.json` keep single settings or groups of them as that file says: `["scripts", "terminal.shell"]`, or `["*"]`. The console shows them as locked.
  The agent's window does the same with **Keep own value** and **Give back to the fleet**: [at the computer](#at-the-computer).
- **On trial.** An agent restarts itself with new settings when nothing is running. If it then doesn't reach its server, after three starts or half an hour, it goes back to the ones before and says so. What the new ones did to [the operating system](system-settings.md) is undone, too.
  The same ones are tried twice at most.
- The software part counts at once: no restart and no trial. The lock for it is `assigned`.
- What a machine can't use (a setting it doesn't know, a value its own file doesn't fit) is left out or refused as a whole, and the console shows which and why.
- Without an approving account on the server, or in the mode `people`, a person approves the everyday ones too.
- The server tells each machine its own `categories` this way, so it knows which software is for it. Nobody can set that one, and an operator can't change values with tags.

`updraftctl fleet settings`, `settings set`, `settings order`, `settings approve`; on the server `GET|PUT /admin/machine-categories`, `POST …/values`, `GET|PUT /admin/smart-groups`, `GET|PUT /admin/machine-settings`, `/machines/<id>`, `/waiting` and `POST …/signed`.

### At the computer

**Settings** in the agent's window shows every setting with its control, and where the value comes from: *Default*, *This computer*, *Fleet* or *Kept here*. Nobody has to open `agent.json`. The clients for old systems have [the same](old-systems.md#settings) in their own controls.

- **Anyone at the screen may look**, changing takes an administrator, asked once for each Save. Tokens and passwords only show as *Set*.
- **Keep own value** takes a setting over from the fleet (it goes into `locks`), **Give back to the fleet** undoes it. The filter *Kept here* lists them. One setting given back out of a locked group leaves the others locked.
- With more than one agent on the computer, a choice at the top says whose settings these are.
- **Join a fleet…** takes the code. For a server on another network it takes the address and the root certificate's file, too, and shows the certificate's fingerprint to compare.
- Settings count once the agent has nothing running. If it can't start with them, the file from before comes back and the page says why. While the agent is stopped, the window can't show its settings.
- `root_certificate`, `state_dir`, `scope`, `ipc_name` and the like show without a control, with the reason.

![Settings](screenshots/agent-settings-light.png) ![Kept here](screenshots/agent-settings-kept-light.png)

`LocalSettings` in `libs/settings` lists what only a machine's own file has, and which keys no window shows, each with its reason. `tst_own_settings` checks that nothing the parsers read is missing.

## How much needs a person

`updraftctl cert mode central|two-people|people`, or the box under **Keys, Everyday work** in the console. It is a starting point: it changes rights in the trust file, and each account can be changed afterwards.

| Mode | Versions, rollouts, recalls | What runs code on a machine |
|---|---|---|
| `central` | a signed-in admin asks, the server approves | one person's key |
| `two-people` | the same | two people's keys for `run-script`, `packages`, `vm`, `netboot`, `macro` and `local-account`. Nobody may open a terminal, a remote desktop, or services and logs to control them: one person in a live session could do alone what needs two |
| `people` | a person's key; the server's account and [automation](#automation) have no rights | one person's key |

Going back to `central` gives the server its rights again. It does not give people back the live sessions; grant those again to whoever should have them.

## Going back to an older version

A machine takes an older version only on a person's word. When a person approved the policy, that is enough, with two exceptions below. When the fleet server approved it, the policy has to carry a **step-back** as well:

```json
"step_backs": [{"document": "{\"format\":1,\"product\":\"app\",\"from\":\"2.0.0\",\"to\":\"1.9.0\",\"issued\":\"…\",\"until\":\"…\"}", "signatures": "…"}]
```

- It is approved by itself (kind `step-back`, right `policy`), so it survives the server approving the policy again. A service or automation account can't approve one, whatever its rights say.
- It lets machines that have `from`, or an older version, go to exactly `to`. It ends by itself, after at most 90 days. A policy carries at most 100; ended ones go with the next approval.
- The rule covers lowered channels, pins, platform overrides, recalls, system packages, and a product that was removed and comes back older: a machine remembers the last version it had.
  Versions that can't be compared count as going back. A machine that never had the product takes what the policy says.
- A person's approval on the policy is not enough where the fleet server chose what it leads to: a version that only a host group from the fleet's settings brings (groups in the machine's own file count),
  or a policy older than one the machine accepted from anybody, also from an account that was revoked since. Then a step-back is needed as well.
- What waits in a queue is asked again when its turn comes: meanwhile another job may have installed something newer.
- For rpm packages the policy names the epoch when the installed package has one (`3:24.0.7-1`). Without it nobody can tell which is newer, so the machine stays as it is and says so.
- It does not cover the rollback after a failed health check, the `rollback` command, or undoing a recent update at the machine.
- **Recall…** in the console approves it with the person's key in the same step; a saved key is used without asking for it. Without a key the version is recalled all the same, so nobody new gets it, and machines that have it keep it. **Recall…** again lets them go back later.
- `updraftctl policy recall app 2.0.0 --server URL` does the same and asks before it approves for the versions the server names (`--yes`: not). `updraftctl policy step-back app 2.0.0 1.9.0 [--for-days N]` is the word alone.

The rule is `GoingBack` in `libs/model/StepBack.h`, for the agent and the clients for old systems.

## The server's approver

`approver: {"account": "server-berlin", "keys": "<folder>"}` in the fleet server's settings, or `--approve-as` and `--approval-keys`. It needs `updates` and `root`. The server makes its private key itself, in that folder.
The folder has to belong to the server's account, with nobody else able to read it, and may not lie in the update folder. Otherwise the server does not start.
It approves nothing until the trust file lists its certificate. Until then it prints its key's fingerprint at each start: type **that** one where the key is granted. A console asks for it and does not show it before, because it has the request from the network.

- The server never approves a document somebody hands it. It is asked for **changes** (`POST /admin/policy {"base": "<sha256 of the policy they were made for>", "changes": [...]}`), makes them itself
  with the same code `updraftctl policy` uses, numbers, approves and publishes the result in one step. A `base` that is no longer published is refused: look again.
- Only an admin signed in with an account of their own can cause an approval. It takes [a second factor](accounts.md#a-fresh-code-for-what-the-server-approves), shown in the last 15 minutes.
- Every approval is in the server's record with who asked and what changed. A limit per person and one for the whole server.
- A month before the policy ends, and after its own key was renewed, the server approves the policy again by itself, without changing it, as soon as the trust file lists the new certificate: but only a policy that still counted when it did.
  A policy that a **person** approved is theirs to approve again: `updraftctl policy approve-again`. The console warns before it is due, as far as it knows the policy from this computer.
- `people` mode: `/admin/policy` answers that the server approves nothing, and consoles approve with the person's key.

`GET /admin/signer` says who the server approves as, until when, and what it waits for.

## Renewing certificates

Every renewal makes a new private key. Certificates last 90 days unless `--days` says otherwise, and a request is prepared from 30 days before the end.
For a person who may run code the console offers **30 days** as well: a stolen key then ends sooner on machines that hear nothing. Renewals stay that short, and are prepared 10 days before the end.

A renewal travels as `{"format": 1, "request": "<PKCS #10, PEM>", "signatures": [...]}`: the request, **signed with the key the account has now** (kind `request`). That is what lets a list of them be granted with
one click: the relay in between can't put a key of its own into somebody's name. A request without that proof (a new account, a lost key) is granted one at a time, and only with the key's fingerprint: at least its first 8 characters, typed as whoever made the key reads them out ([what they are worth](stolen.md#what-the-console-believes)).

- Consoles and servers prepare their own renewal and leave it with the fleet server (`GET|POST /admin/requests`), or it is carried as a file.
- **Renew all** reads them, checks each proof against the trust file, takes the root once, and makes one new trust file. Rights and scope stay as they are.
- **Two requests for one account** that both prove themselves: neither is renewed by *Renew all*, because one of them may be a thief's. Have the owner read out the fingerprint and grant that one, or replace the account.
- A certificate that has just ended can still prove a renewal, as long as the trust file lists it. One that was dropped can't.
- The old certificate ends by itself. It counts until then, so nobody has to wait for machines that are off; the next renewal clears it away.
- Whoever has a new key approves with it from the moment the trust file they know lists it. A machine gets the trust file with the same answer that brings it the command, and reads it first.
- **Grants** outlive their approver the same way as releases: those in the published catalogue are listed.
- **Releases** outlive their approver: at each renewal, manifests in the update folder that count now are listed under `kept`. Their approvals are checked where the root is, not where the folder is.
  Releases on GitHub are not looked through: run `updraftctl release create` again for those still in use, with the new certificate.
- The new trust file is handed to the server (`POST /admin/trust {"base", "file", "signature", "roots"?}`), which takes it only if the root approved it, it is newer, and `base` names the files it was made from.
  So two people who renew at once don't undo each other. Or it is put beside the policy by hand.

Notices come 30 and 7 days before a certificate ends, and once it has, as a notification and on the Overview page. For the root it is 180 days. Nothing is uninstalled when nobody renews: machines go on running, and nothing new can be started.

### With the root on another computer

```
updraftctl cert status --server URL --out round.json                    # what waits, with the trust file it is for
updraftctl cert renew --round round.json --out answer.json \
    --root root.pem --root-key root.key                                 # on the computer with the root; no network needed
updraftctl cert publish answer.json --server URL
```

In the console the same is **Root on another computer**: *Save requests…* and *Open its answer…*

### With the root kept on this computer

**Keep it on this computer for 30 days** in the console's dialog puts the root's key into the system's key store. Renewals that prove themselves are then granted while a console with an admin signed in is open. It is off unless you tick it: the root is then
no longer offline, and whatever runs in your account can issue anything. It is never part of a key backup, and **Forget** removes it.

After 30 days it is forgotten by itself; until then the Overview says that it is here. The only copy is never forgotten: a fleet founded in the console starts with its root's key on that computer and nowhere else, and the Overview asks for a copy until there is one. Its 30 days begin again if they were over by then.
**Save a copy…** writes the file and reads it back before it counts. A copy that was made earlier in another way isn't known to the console, so save one there.

## Replacing a stolen key

- The account is **revoked**, and a new one with **another id** takes its rights, scope and label: `updraftctl cert replace alex new.csr --fingerprint …`. A new id, because whoever had the key may have used up the old one's serials.
- It counts at once, and nothing that only the old key approved is kept.
- For the server: **Replace this server's key…** (`POST /admin/signer {"replace": "<new id>"}`) makes the new key there; it is then granted in the old account's place.
- A machine that can't reach a newer trust file goes on believing the old key until its certificate ends. The console and `updraftctl` name that day when a key is taken away.

### Which machines know it
- **Keys, Trust file** in the console counts the machines that are behind and names them; `updraftctl cert status --server URL` does, too. It needs `report.state` on the machines, otherwise they count as "don't say".
- An [alert](alerts.md) comes when a machine refuses a trust file, and when one still reports an old one more than a day after the new one was published. A machine that is off raises none of these.
- **Limit:** these figures come through the server, and a stolen one can hide them. It can't move the day the certificate ends.

## Changing the root

`updraftctl cert change-root --new-root new.pem --new-root-key new.key --root root.pem --root-key root.key --server URL`. This is done in the terminal only. A new fleet can be [set up in the console](fleet-console.md#a-new-fleet).

`roots.json`, beside the trust file, is a chain of steps:

```json
{"format": 1, "steps": [{"step": "<base64 of {\"format\": 1, \"from\": \"<sha256 of the old root's key>\", \"certificate\": \"<base64 DER of the new root>\"}>", "signatures": [{"...": "..."}, {"...": "..."}]}]}
```

- One line without forks. Each step is signed by the old root **and** the new one (kind `root`).
- A machine whose trust file is not signed by the root it knows looks for steps that lead from its root onwards, at most 32, never back to one it had. It moves to the new root **only together with** a newer trust
  file signed by that root: the chain alone changes nothing. By hand, publish `roots.json` first, then the trust file with its signature.
- The new root's trust file goes on counting from the old one's serial. The certificates keep their dates.
- The new root issues new certificates for the keys the accounts have. So nobody has to make a new key because the root changed.
- A machine's id stays: it was made from the root it was set up with, which stays in its settings.
- Every change is kept in the chain, so a machine that was off for several can follow. A machine set up with the new root needs none of them.
- **Keep the old root safe, or destroy it.** A machine that has not heard of the change yet still believes it.
- For a **stolen** root this is no help: whoever has it can sign a step too. Machines then have to be set up again.

## Setup programs and license activation

They run on computers that belong to no fleet, perhaps years later, and can't ask a server who counts. So these signatures bring along what is needed to check them (`CarriedProof`):

```json
{"format": 1, "signed": "2026-12-24T10:00:00Z", "text": "...", "signatures": [...], "trust": "<trust.json>", "trust_signature": "<its .sig file>", "roots": "<roots.json, if there is one>"}
```

- What is signed is the time, a line feed and the text; kind `package` or `activation`. Checking starts from the root certificate built into the setup program (CMake `UPDRAFT_SETUP_ROOT`, or `--root` when none is).
- The account has to have been allowed to sign it **at that time**, for every machine: `release` for a package, `activation` for an activation server.
- **What it can't know:** an account ended later. An installer from last year still installs, which is the point, and a key stolen since can sign with a date from before it ended.
- `updraftctl approve-package` signs a package this way, and refuses to when an installer would refuse it. The activation server gets a service account of its own ([uds-grammar.md](uds-grammar.md)).
- A setup program without a root certificate checks neither.

## Machines among themselves

A machine that fetches a package from one nearby ([nearby.md](nearby.md)) shows its certificate and signs the request (kind `nearby`). The other one checks that a fleet server in its own trust file issued it.
