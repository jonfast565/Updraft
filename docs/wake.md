# Waking machines (Wake-on-LAN)

A machine that is awake wakes the ones asleep on its network, so that an update or a script reaches them. Both halves are off until a machine's owner turns them on.

On every machine that may be woken, a name you choose for its network:
```json
"report": {"url": "…", "wake": {"network": "office-2"}}
```
On one or two that stay on, with the same name:
```json
"report": {"url": "…", "commands": true, "wake": {"network": "office-2"}},
"wake": {"send": true}
```
The machine itself must allow it too: "Wake for network access" on a Mac, "Wake on Magic Packet" on Windows, often a firmware setting on a PC, `ethtool -s eth0 wol g` on Linux.

## Using it
- Console: select machines that are Stale or Offline, **Wake**. It says what is missing, or asks for your key.
- `updraftctl fleet wake ID… --server URL --key FILE` (`--dry-run`, `--two-people` and `--keys` as for `push`). It exits 1 when a machine could not be woken.

The fleet server says which online machine shares the network name; your key approves a `wake` command for that machine. It is valid for two hours.

## What happens
The machine that sends broadcasts each address three times on its own networks, UDP port 9. It never sends anywhere a command asks: a command holds hardware addresses only.
It takes at most 100 addresses a minute; beyond that it answers `busy`.

The result only says **sent**, as nothing answers such a packet. A machine that woke shows Online at its next report.

| Result | Meaning |
|---|---|
| `sent` | the packets went out |
| `wake-off` | the owner has not set `wake.send` |
| `busy` | too many within a minute |
| `network` | the machine is on no network it can broadcast to |
| `send` | the system refused to send |

## What is reported
The hardware addresses of the machine's wired and wireless cards (at most 8) and the network name, when they change and once a day. Only operators can ask for them, at
`GET /admin/wake?machines=ID,ID`. Turn `report.wake` off and the server removes them at the next report.

## Limits
- A broadcast stays on its own network. A machine on another floor's network needs a sender there.
- Wi-Fi: few machines wake over it, and a Mac that uses a private Wi-Fi address on that network answers to that one, not to the hardware address reported here.
- macOS hides hardware addresses from programs that ask in the usual way. The agent reads them from the device tree (IOKit), only when `report.wake` is on.
- An agent older than this ignores the command and shows "No answer".
