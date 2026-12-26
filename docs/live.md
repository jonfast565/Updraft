# Connections: how agents and consoles hear of changes

Everything Updraft does over the network works on every kind of connection. What a client or a network can't do costs speed and
nothing else, so an agent for an old system needs no more than HTTP requests and JSON.

| | WebSocket | Server-sent events | Long polling | Ordinary requests only |
|---|---|---|---|---|
| Reports, results, script output, install logs | yes | yes | yes | yes |
| Approved commands (install, roll back, scripts, stop, pause) | at once | at once | at once | at the next report |
| Console lists, output and logs | at once | at once | at once | every 3 to 15 seconds |
| Terminals, services and logs, screen sharing | yes | yes | yes | needs one of the three |

Clients try them from left to right. The two ends don't have to match: a machine on long polling works with a console on a WebSocket.

## The live channel
One line per agent (`POST` or upgrade of `/v1/live`, signed with the machine's key) and one per console (`/admin/live`, with its sign-in).
It carries **hints and no data**: names of topics with a version each (for an agent `commands` and `settings`). Whoever hears one asks the ordinary
endpoints, whose answers are checked as always. Approved commands travel only in the reply to a report.
What the fleet [assigns](software-portal.md#assigning) reaches a machine as `settings`; consoles hear of it as `assignments`, and of help requests as `help`; so does a machine whose own request was taken or closed.

- Client: `{"topics": {"commands": "<version it was told last>"}, "transports": ["websocket", "sse", "poll"]}`. An agent adds the serials it has seen.
- Server: `{"topics": {"commands": "<version now>"}, "offers": ["websocket", "sse", "poll"], "after_ms": 40}`, with what differs from what the client named.

Nothing has to be kept or repeated for a client that was away. A lost hint costs time: consoles also ask once a minute, agents report as scheduled.

| Way | How to ask | Answer |
|---|---|---|
| WebSocket | upgrade; the client's object is the first message | one message per hint |
| Events | `POST` with `Accept: text/event-stream` | `data: {...}` per hint; a comment line every 25 s |
| Long polling | `POST` with `Accept: application/json` | one object, after at most 50 s; then ask again |

An open console does not extend a sign-in, and its line ends with it.

## Terminals and screen sharing
The relay (`--desk`, see [desktop.md](desktop.md)) passes sealed messages between the two sides at `/v1/desk/<session>/agent` and `/viewer`.
A WebSocket carries them as they are. Otherwise a side sends requests with `X-Updraft-Link: <32 hex digits it chose for this session>`
and a parcel: `{"from": 7, "m": ["<base64>", ...], "ack": 3}`.

- **With `m`** it hands messages in. The answer `{"ack": n}` says how many have been taken in all; the rest is sent again.
- **Without `m`** it asks for messages. It gets a stream of parcels or, by long polling, one parcel after at most 20 s.
- `from` is the number of the first message, `ack` how many arrived from the other direction. So a lost request or answer is repeated, and each message is taken once and in order.
- Old clients can't speak this through their own port: they send `{"link", "ticket", "hold", "parcel"}` to `/v1/desk/<session>/agent` inside a [sealed request](central-control.md#machines) and get a parcel back. `hold` is how many milliseconds the server may wait for one.
- `over` ends the session. A side that makes no request for 40 s is gone.

What does not get as far as the server's first word within 10 seconds is given up for the next way. What worked for a relay is
tried first there for 30 minutes.

## Limits
- Without a WebSocket every message to the server is a request with a connection of its own. Typing is slower the farther the server
  is, and screen sharing shows fewer pictures.
- Measured between a console on a Mac and `cmd` in a Windows 11 VM on it, from a key press to the changed screen (median): 4 ms with a
  WebSocket, about 48 ms with events, 27 to 40 ms with long polling. A terminal opened in 0.1 to 0.3 seconds with each of them.
- A WebSocket goes to the server directly. Where only a proxy leads out, the other two are used; they take the agent's configured proxy or the system's.
- A line shows the server when a machine is on, so `report.live` is off until the machine's owner turns it on.
