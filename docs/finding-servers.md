# Finding the fleet server

Nobody has to type a server's address on the server's own network, and a server whose address changes (DHCP gives it another one, or it moves to another computer) is found again. Agents, the clients for [old systems](old-systems.md), the console and `updraftctl` all do it.

**Who answers first counts for nothing.** What is found is an address to try, and only after a proof.

## What you can do with it

| | |
|---|---|
| Add a machine | `updraftd enroll --code CODE`, or **Join a fleet…** in its window with the code alone. On an old system: `join-code CODE`, or a `config.jsn` with nothing but `{"enroll_code": "CODE"}` |
| Sign in | The console's list of servers shows those on this network. One of your fleet is called that; any other says **Not proven** |
| On the command line | `updraftctl fleet find` lists them, `updraftctl fleet find --server URL` finds where that one is now |
| Set up a server for others without buying a certificate | **Other computers can join** in the [setup](fleet-console.md): the server makes its own, and the fleet vouches for it |

## When it looks

- **An agent** when its server hasn't answered for about 10 minutes, soon after its own start, and again every 10 minutes. After sleep or a change of network it tries the server again at once. The address in its settings is always tried, too.
- **An old client** at a check, when the server doesn't answer. It acts only then.
- **The console** while the list of servers is open, when the server it signs in to doesn't answer, and 5 seconds after the one in use stopped answering, then every 2 minutes.

Where a server was found is kept once it has answered there. The settings file isn't changed: whoever reads it sees the address a person gave. The proof is kept with the address and checked again at each start.

## Switches

- On a machine: `report.find`, on from the start. `false` in its own file turns it off; the fleet can't change it.
- On the server: `--no-find` turns it off. `--find-port` (UDP 8445) is for tests: machines ask at 8445 and nowhere else. `--find-url` is the address it gives out, for a server behind a proxy that has a certificate of its own.

The server's firewall has to let UDP 8445 in, besides its own port.

## How it is proven

1. **The question** goes to everybody on the network, as one UDP packet: 16 random bytes, and a tag made from them and the fleet's root. Only who knows the root can tell which fleet is meant. It names no machine. With a code the tag is made from the code's hash.
2. **The answer** has the server's address, the SHA-256 of its TLS key, the random bytes, and a signature over all of it by the server's service account. An answer to another question, or by an account that the [trust file](central-control.md) doesn't list as a server, is dropped.
3. The asker connects there. Where the answer names a TLS key, the server has to have exactly that one. The fleet's word takes the place of a certificate authority's.

**With only a code** a machine knows no root yet. The server sends the fleet's root and trust file (`POST /v1/fleet`), with a check value that the console made from the code's **secret half** when the code was made. The server never sees that half, so it can't pass off another root. Then the answer is checked against that trust file.

A code for an old system can hold a second check value, over the server's account and key. The console and `updraftctl` add it when the trust file says nothing of that server, and the machine then believes the server until the trust file says otherwise (`Trust::vouchFor`).
A code made by an older console, or on a computer that doesn't know the root, has no such value: it needs the address and the root certificate, as before.

**A person's program that knows the root and no trust file** gets it the same way, by proving that it knows the root.

| Somebody on the network … | |
|---|---|
| answers with an address of theirs | no valid signature: dropped |
| repeats an old answer | other random bytes: dropped |
| passes on the real answer | it names the real server |
| sits at the real server's old address | has another TLS key, or can't sign: nothing is believed |
| asks a lot | a question is as long as the longest answer, and the server answers only so many a second, and only to addresses of its own networks |
| asks without knowing anything | learns that there is a fleet server, its address, the fleet's name and the root's fingerprint |
| blocks it all | then nothing is found. Addresses can still be typed |

Signing its own address is the one thing the server's service account does besides `policy`, `settings` and `software`. It is a kind of signature of its own, good for nothing else.

## Limits

- UDP stays within one network. Behind a router, over a VPN or from a virtual machine with a network of its own, a machine needs the address, the root certificate and the code.
- IPv4 only.
- A server without `--approve-as` can't prove itself, and isn't found. One that listens only on its own computer answers only there.
- **A certificate the server made itself** works only for machines that can find the server, since the fleet's word for it comes with the answer. For machines elsewhere give it a bought one. With `report.find` off, a machine keeps the one it joined with and isn't told of another.
- On macOS such a certificate has to have an RSA key of 2048 or 4096 bits or an EC key of 256 or 384. The ones the server makes have.
- macOS may ask once whether Updraft may look at the local network.
- System 6 to Mac OS 9 ask through MacTCP or Open Transport, Windows through Winsock 1.1.

- A server that was found is asked past any proxy: it is on this network, and a proxy is for what isn't.

## Tried

- **Linux:** two machines and a server with a certificate of its own, in a network of containers. Both joined with nothing but the code. Then the server got another address: one machine followed right after its next start, the other by itself after about ten minutes.
- **Windows 95 and Mac OS 9.2** in emulators, with the real programs: joined with nothing but a code, then followed the server, on Windows with a proxy set that leads nowhere.
- **Windows 11:** built there, and the tests for searching, answering and following pass; not tried between two computers.

**Not tried:** two real networks at once, a network that separates its guests or passes on no broadcasts, any real computer with an old system, and NT, 3.1, System 6 and 7, early Mac OS X and RISC OS at all.
