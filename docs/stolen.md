# Who has what: when something is stolen

What somebody can do who gets hold of one part of a fleet, and what to do then. An approval is a signature made with an approval key; machines check it themselves and don't ask the server who somebody is.

| Stolen | Can | Can't |
|---|---|---|
| **The fleet server**: its keys, database and answers | • bring out versions that somebody approved, forward only<br>• change everyday settings<br>• assign software a person granted<br>• read what machines report, and what automation ran<br>• hold back or invent what the console shows as the server's word<br>• use [automation](central-control.md#automation), if it has it | • run a script, open a terminal or a screen<br>• take machines back to an older version<br>• bring out a release or software nobody approved<br>• set protected settings<br>• read scripts and output that people approved<br>• speak for a machine that somebody vouched for<br>• change who may approve |
| **An admin's session** | manage machines, rules and alerts on the server, and shut others out | make the server approve anything, or let somebody else do that, without [a fresh code](accounts.md#a-fresh-code-for-what-the-server-approves) |
| **An access key** | what its ticks say, for its owner and never more: with `approve` what the server can, with `run` what automation can | make keys or accounts, or approve with a person's key |
| **Automation's key** | run its few actions on its machines, 50 at most in the whole fleet, where the machine's owner turned it on | reach any other machine, show a screen, change accounts |
| **A person's approval key** | everything that account may, on the machines it is for. To send it, they also need a way into the server | do alone what [two people](central-control.md) must approve, or go on once it is revoked |
| **A machine** | read what was sent to it, and lie about itself | read what other machines get or say, or give orders |
| **A GitHub repository** that releases are fetched from, or its token | hold new releases back, and read what is private there | bring out a release: it needs the approval of somebody who may |
| **The root's key** | everything: decide who may approve, for every machine | nothing is out of reach |

## What to do

- **The server.** Revoke its account with the root's key: `updraftctl cert revoke ID`, and automation's, too. Until machines have the new trust file, the console's Overview names those that don't. Set up a new server with new keys.
- **A session or an access key.** End a session under Accounts, an access key under Keys. A changed password ends them all.
- **A person's key.** [Replace it](central-control.md#replacing-a-stolen-key): `updraftctl cert replace alex new.csr --fingerprint …` ends the account and gives its rights to a new one.
- **A machine.** Shut it out under Joining. It keeps what it was told; change the secrets that were in its scripts.
- **The root's key.** Set up every machine again with a new root. `cert change-root` is for a root that is only being replaced: whoever has the old key could do the same. That is why this key belongs offline.

## What the console believes

A stolen server can answer anything. So every answer is one of these, and the table in `libs/accounts/src/EndpointTable.cpp` says which for each address:

- **Proven.** The console and `updraftctl` check the approval, the machine's key or the vouch. A changed answer is refused, or marked.
- **Read out.** Nothing can prove a new key. So whoever grants one types its fingerprint as the key's owner reads it out, and neither the console nor `updraftctl` shows it before that fits.
- **Only shown.** Nothing is approved because of it that a person hasn't read. What they read is what they approve, so `updraftctl fleet drafts approve` and `settings approve` always ask.
- **Machine names.** Before something goes to a machine whose name nobody vouched for, the question says so. Vouch for it under Joining, and it goes without.
- **Which machines.** Who is in a group or has a tag is the server's word. A ring of commands and a script go only to the machines that were shown; when the list has changed since, nothing is approved. Settings say that whatever is not listed is taken away.

**What eight characters are worth.** They stop a server that puts any key of its own there. They don't stop somebody who first tries some four billion keys until one begins the same way, which takes hours to days on ordinary computers. So the console shows the whole fingerprint once the first characters fit: compare the rest before you grant the key. `updraftctl` goes ahead at once, so give it the whole one where much depends on it. All that is typed is compared.

What stays: a stolen server chooses what a host group holds, unless the machine locks its groups. So a command to a group, other than a script, reaches whoever the server puts there. Name the machines where that matters.

`tests/fleet_server/TstStolenServer.cpp` and `aServerThatLies` in `tests/gui/fleet_ui/TstConsoleCore.cpp` try it with a server that lies.
