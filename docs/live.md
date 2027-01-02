# Connections: how agents and consoles hear of changes

Everything Updraft does over the network works on every kind of connection. What a client or a network can't do costs speed and
nothing else, so an agent for an old system needs no more than HTTP requests and JSON.

| | WebSocket | Server-sent events | Long polling | Ordinary requests only (4) |
|---|---|---|---|---|
| Reports, results, script output, install logs | yes | yes | yes | yes |
| Approved commands (install, roll back, scripts, stop, pause) | at once | at once | at once | at the next report |
| Another update policy, catalogue or trust file on the fleet server | at once | at once | at once | at the next check |
| Console lists, output and logs | at once | at once | at once | every 3 to 15 seconds |
| Terminals, services and logs, screen sharing | yes | yes | yes | needs one of the three (5) |

(4) The [clients for old systems](#old-systems) ask every few seconds instead and have most of it within seconds.

(5) Old clients have [a line of their own](#the-line-of-an-old-client) for a screen or for files, and single requests where it can't be.

Clients try them from left to right. The two ends don't have to match: a machine on long polling works with a console on a WebSocket.

## The live channel
One line per agent (`POST` or upgrade of `/v1/live`, signed with the machine's key) and one per console (`/admin/live`, with its sign-in).
It carries **hints and no data**: names of topics with a version each (for an agent `commands`, `settings`, `help`, `trust` and `updates`). Whoever hears one asks the ordinary
endpoints, whose answers are checked as always. Approved commands travel only in the reply to a report.
What the fleet [assigns](software-portal.md#assigning) reaches a machine as `settings`; consoles hear of it as `assignments`, and of help requests as `help`; so does a machine whose own request was taken or closed.

**Updates** are hinted only to the machines they concern: those with a product whose entry in the policy or the catalogue changed.
A machine that named no products, and any machine when the server doesn't know what it had before (after a restart), is told too. A policy that only got a later end is no hint.
- The agent says which policy and catalogue it has (`updates_seen`, two numbers), and only when it gets its updates from the same fleet server. It then checks as it does on its timer.
- **No loops:** each edition is told once. A check that began after the hint counts for it, so there is no second one. Hints that bring nothing are answered later and later, up to 15 minutes apart.
- A policy approved in the console is told at once, one that `updraftctl` wrote into the folder within a minute. With many machines the checks are spread over up to 30 seconds.
- Agents that get their updates from GitHub or another server, hear of it at their next check.

- Client: `{"topics": {"commands": "<version it was told last>"}, "transports": ["websocket", "sse", "poll"]}`. An agent adds the serials it has seen.
- Server: `{"topics": {"commands": "<version now>"}, "offers": ["websocket", "sse", "poll"], "after_ms": 40}`, with what differs from what the client named.

Nothing has to be kept or repeated for a client that was away. A lost hint costs time: consoles also ask once a minute, agents report as scheduled.

| Way | How to ask | Answer |
|---|---|---|
| WebSocket | upgrade; the client's object is the first message | one message per hint |
| Events | `POST` with `Accept: text/event-stream` | `data: {...}` per hint; a comment line every 25 s |
| Long polling | `POST` with `Accept: application/json` | one object, after at most 50 s; then ask again |

An open console does not extend a sign-in, and its line ends with it.

## Old systems
While a client for an [old system](old-systems.md) runs, it asks its fleet server **every 2 seconds** whether something waits: a sealed request to `/v1/live`, answered at once.
All its requests go over one connection that stays open (`Connection: keep-alive`), and the server ends it after a minute without one. Through an HTTP proxy each has its own.

- Client: `{"topics": {...}}` with what it has. Server: `{"waiting": {"commands": "..."}, "again": 2}`. `again` is how many seconds it should wait: 2 for up to 50 such computers, a second more for each 25, at most 60.
- When something waits, it checks as if somebody had pressed *Check Now*. What a check didn't settle leads to the next one after a minute, then 2, 4 and so on, up to an hour.
- **It is no burden.** A computer that needs long to sign a request asks less often: a second of signing means 20 seconds' pause, and 5 minutes is the most. So does one whose server doesn't answer. Whoever clicks or types there comes first.
- It needs `report.commands`, and `"live": false` under `report` switches it off. Unlike the agent's, **it is on unless it is switched off**, because without it these clients would hear of a command an hour later.
- A new trust file is no hint for them: they look at it with every check.

## Terminals and screen sharing
The relay (`--desk`, see [desktop.md](desktop.md)) passes sealed messages between the two sides at `/v1/desk/<session>/agent` and `/viewer`.
A WebSocket carries them as they are. Otherwise a side sends requests with `X-Updraft-Link: <32 hex digits it chose for this session>`
and a parcel: `{"from": 7, "m": ["<base64>", ...], "ack": 3}`.

- **With `m`** it hands messages in. The answer `{"ack": n}` says how many have been taken in all; the rest is sent again.
- **Without `m`** it asks for messages. It gets a stream of parcels or, by long polling, one parcel after at most 20 s.
- `from` is the number of the first message, `ack` how many arrived from the other direction. So a lost request or answer is repeated, and each message is taken once and in order.
- Old clients can't speak this through their own port: they begin with requests of `{"link", "ticket", "hold", "parcel"}` to `/v1/desk/<session>/agent` inside a [sealed request](central-control.md#machines) and get a parcel back. `hold` is how many milliseconds the server may wait for one.
  From there they rise to a line that stays open.
- `over` ends the session. A side that makes no request for 40 s is gone.

### The line of an old client
A session of an old client (its screen, or its files) begins with single requests, **rises** to one WebSocket for both ways as soon as that is open, and **falls back** to requests in the middle of the session when it breaks.
Both carry the same parcels with the same numbers, so nothing is lost or comes twice. What broke is tried again after 15 seconds, then later and later, up to 4 minutes apart.

- **Opening it:** an upgrade of `GET /v1/old` with the header `X-Updraft-Sealed`, a [sealed request](central-control.md#machines) for `/v1/desk/<session>/agent` with `{"link", "ticket"}`.
- **What goes over it** are binary frames: `m` and a packed parcel (`live::Parcel::pack`), or `p` and a proof. The messages in the parcels are encrypted between the machine and the console, as always.
- **A proof every 5 seconds**, both ways: an HMAC-SHA-256 over how many messages and bytes went each way, with a key only the two ends have, made from the request that opened this line. A wrong one, or none for 20 seconds, ends the line at once. Until the first right one it isn't used.
- Through an HTTP proxy, and on a system that can't tell whether something has arrived, it stays with requests.

What does not get as far as the server's first word within 10 seconds is given up for the next way. What worked for a relay is
tried first there for 30 minutes.

## Limits
- Without a WebSocket every message of an agent to the server is a request with a connection of its own. Typing is slower the farther the server
  is, and screen sharing shows fewer pictures.
- Measured between a console on a Mac and `cmd` in a Windows 11 VM on it, from a key press to the changed screen (median): 4 ms with a
  WebSocket, about 48 ms with events, 27 to 40 ms with long polling. A terminal opened in 0.1 to 0.3 seconds with each of them.
- A WebSocket goes to the server directly. Where only a proxy leads out, the other two are used; they take the agent's configured proxy or the system's.
- A line shows the server when a machine is on, so an agent's `report.live` is off until the machine's owner turns it on.
