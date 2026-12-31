# Plan: finding each other, and coming back together

Not built yet, except that the console finds a server on its own computer ([fleet-console.md](fleet-console.md#running-it-by-hand)). This is for deciding.

**The aim:** nobody types a server's address, and a connection that breaks comes back by itself. **The rule:** whoever answers first counts for nothing; only a proof does.

## What happens today

| Connection | When it breaks | What is missing |
|---|---|---|
| App ↔ daemon, on one computer | The app tries again every 3 seconds, and looks for the machine's daemon and the user's own. The system restarts a daemon that crashed. | Nothing |
| Agent → fleet server | The live line tries again after 2 seconds, then later and later, up to 5 minutes. Reports are kept until the server is back. | A server with a new address is never found again. After sleep or a change of network it may wait the full 5 minutes. |
| Fleet app → server | It goes on asking, and the live line comes back the same way. | The address has to be typed the first time, and again when it changes. |
| New machine → fleet | | It needs the server's address, the root certificate and a code. |

The server never opens a connection to an agent, and that stays so: the agent keeps the line open, and commands come over it.

## Who proves what

| Who | Proof | Checked against |
|---|---|---|
| Fleet server | Signs the asker's random number, its own address and its TLS key with its service account's key | The trust file, which the fleet's root signed |
| Agent | Signs every request with the machine's own key (as today) | The server's register of machines |
| Fleet app | The person signs in, as today, and only after the server has proved itself | The server's accounts |
| New machine, which knows no root yet | The join code, see below | The code's two halves |

## A search, step by step

1. **Question**, by UDP to the local network: a random number, and a tag made from it and the fleet's root. Only somebody who knows the fleet's root can tell which fleet is meant. No machine name, no id.
2. **Answer**, only from a server of that fleet: its address, its TLS key's fingerprint, the random number, and the signature over all of it.
3. The asker drops everything that is too late, answers another number, or is not signed by an account the root allows. What is left is an address to **try**.
4. It connects there over HTTPS and goes on as always. Only when that worked is the address remembered.

What an attacker on the network can do:

| Attempt | Result |
|---|---|
| Answer with a made-up address | No valid signature: dropped |
| Repeat an old answer | Another random number: dropped |
| Pass on the real server's answer | It names the real server's address: harmless |
| Pretend to be at that address | The TLS key is not the signed one: refused |
| Flood the server with questions | A question is as long as the answer, answers are limited per second, and only local addresses get one |
| Ask as a stranger who knows the root | Learns the server's address, nothing else |
| Block the search | Possible. The address can still be typed |

## A new machine: the code is enough

The join code has two halves. The server knows only a hash of the first; the second is known only to the machine and to the person who made the code.

1. The machine asks with a tag made from the first half. The server that issued the code proves that it knows the hash.
2. The server hands over the root certificate, with a check value that the console made with the **second** half when the code was made. The server can't make that value, so it can't slip in a root of its own.
3. The machine joins as today.

So the root is still vouched for by a person, never by the server. Entering the code is all there is to do.

A fleet app that knows no root yet lists what it finds with the fleet's name and fingerprint, marked as not checked. A person picks one and compares the fingerprint, as when the root file is chosen today.

## When does it search?

- **Agent:** when it has no address, or when its server has not answered for 10 minutes; then every 10 minutes. The address in its settings is always tried first. After waking up or a change of network it tries again at once.
- **Fleet app:** when it opens signed out, and when its server stops answering.
- **App on a machine:** the daemon opens it when something needs the screen, not otherwise: who quits it does not see it come back for nothing.
- **Old systems:** they can ask the same way and check the answer with the code they have. Their connection is the sealed one, which already names the server's key. It comes last, and is tried on Windows 95.

## Limits

- UDP stays within one network. Behind a router, a VPN or a VM's private network the address is still typed, or comes with the installer.
- The server's computer has to let the port in: UDP 8445, one rule in its firewall. macOS may ask once whether the fleet app may look at the local network.
- A server without a service account can't prove itself, so it is not found.
- A server set up for its own computer only answers on that computer.

## Parts, in this order

1. **Question and answer** (`libs/discover`, standard C++): the format, the proof, the checks, with fuzz tests. No network yet.
2. **Server:** answers, with limits; a switch in its settings.
3. **Fleet app:** found servers in the sign-in window.
4. **Agent:** finds a server that moved; tries again at once after sleep.
5. **Join with only a code:** console, server, agent.
6. **Setup assistant:** "Other computers can join" without a certificate file, if decision 1 is yes.
7. **Old systems**, then a trial with the Windows VM and Windows 95.

Each part gets tests with a false server, a repeated answer and a moved server, next to those that work.

## To decide

1. **May a server's signed TLS key replace a bought certificate?** Recommended: yes. The root's word is worth more here than a public authority's, and otherwise a new fleet needs a certificate file before a second computer can join. HTTPS stays; only what is checked changes.
2. **May the server's service account sign these answers?** They would be a new kind of signature, good for nothing else. Until now the rule is: `policy`, `settings`, `software` and nothing more.
3. **May an agent go to an address it found itself?** Until now only the machine's own file sets it. Recommended: yes, for machines in a fleet, with a switch the owner can turn off and lock. The file is not changed.
