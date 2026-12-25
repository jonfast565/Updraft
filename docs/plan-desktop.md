# Plan: screen sharing, mouse and keyboard control, and macros

Built; [desktop.md](desktop.md) says how to use it. Where building it showed a better detail, the text below was changed:

- The agent, not the tray app, holds the machine's key and signs each handshake over a local socket of its own.
- Each socket at the relay has a ticket made from the shared token, so the token itself is never sent there.
- `desk::Session` is two classes, `HostSession` and `ViewerSession`. The pointer is drawn into the picture.
- A record must carry exactly the next counter, not just a larger one: a dropped record could be a key's release.
- Input and video travel in opposite directions, so input needs no priority on the socket. Tiles have no bitrate step.
- `ask: false` counts only from an agent the system runs: the tray app cannot tell a user's
  own agent from another of their programs. The tray app verifies the signed command itself.
- The first connection sends no input until the operator compared the six digits (or the machine's key fingerprint).
- Linux shares the screen only on GNOME and KDE, whose lock screens are known to logind.
- Wayland cannot tell a program about the person's own input, so there a macro stops only with End.

One interface in the agent for seeing a desktop, controlling it live at up to 60 frames a second, and replaying input
as macros. It is off until the machine's owner turns it on, always visible to the person at the screen, and the fleet
server only ever relays bytes it cannot read.

## The interface

`libs/desk`, standard C++20 with no Qt. Live control and macros go through the same types, so there is one permission
check, one input path and one place that releases keys.

| Type | Does |
|---|---|
| `desk::Desktop` | The one interface: `displays()`, `permissions()`, `startCapture(display, maxFps, sink)`, `inject(InputEvent)`, `releaseAll()`, `sessionState()` |
| `desk::Frame` | A captured picture (BGRA or a native GPU surface), its dirty rectangles, time stamp and cursor |
| `desk::InputEvent` | Move, button, scroll, key or text. Positions are 0..1 of a display; keys are USB HID usages, so layouts don't matter |
| `desk::Encoder`, `desk::Decoder` | Frames to packets and back |
| `desk::Session` | Handshake, encryption, pacing, scope checks, input sequence, end of session |
| `desk::MacroPlayer` | Plays a parsed macro into `Desktop::inject` with exact timing; can be stopped between any two steps |

| Backend | Capture | Input | Codec |
|---|---|---|---|
| macOS | ScreenCaptureKit | `CGEventPost` | VideoToolbox H.264 |
| Windows | Desktop Duplication | `SendInput` | Media Foundation H.264 |
| Linux X11 | XShm and XDamage | XTest | tiles (below) |
| Linux Wayland | ScreenCast portal, frames over PipeWire | RemoteDesktop portal, through libei where offered and built in, else its `Notify*` calls | tiles (below) |
| Test | moving pattern | records events | any |

- **Tiles codec, everywhere:** changed 64x64 blocks compressed with zstd, which is already a dependency. It is lossless and
  needs no licence, and is the fallback when hardware encoding is missing.
- **Wayland support depends on the desktop.** GNOME and KDE offer both portals; wlroots desktops often offer only screen
  sharing. `permissions()` reports what the running portal really offers, so such a machine is view-only and says why.
- VM consoles can become one more `Desktop` backend later.

## Where it runs

The service cannot see a user's screen, so the work happens in the per-user tray app:

1. The console signs a `desktop` command and pushes it as usual.
2. `updraftd` verifies it and the owner's settings, then offers the session to the tray app over the existing IPC.
3. The tray app asks the person, captures, encodes, encrypts and connects to the relay itself. Frames never cross the IPC.

With no tray app, a locked screen or nobody logged in, the command fails with that reason.

## Security

- **The grant.** A signed command with target, expiry and serial as today, plus: scope (`view` or `control`), longest
  duration, and the console's one-time X25519 public key. Only the holder of that key can join.
- **The channel.** An X25519 key exchange (libsodium `crypto_kx`), then XChaCha20-Poly1305 with a key for each direction and counters
  that must be exactly the next. The relay can drop or delay bytes, never read, replay or add them.
- **The agent's identity.** The relay must not be able to pose as the machine and collect what the operator types:
  - each machine's agent makes an Ed25519 key on first use and signs the handshake with it;
  - the console pins it on first use and refuses a changed key until the operator accepts it;
  - both screens show the same six-digit code, derived from the handshake.
- **Owner settings**, all off by default, which no command can change:
  `desktop: {enabled, control, macros, ask, max_minutes, max_fps}`. `ask` defaults to true.
- **Consent.** The person sees who is asking, and view or control, then chooses Allow or Deny. No answer in 30 s is Deny.
  Only the owner can set `ask: false`.
- **Always visible.** A banner with an End button stays up for the whole session or macro, with `ask` off too. There is no hidden mode.
  Every start, end and refusal goes to the history and through `notify::Notifier`.
- **Wayland asks too.** The desktop's own portal shows its dialog, and the person picks the screen there. A restore token, kept
  private to the user, avoids repeat dialogs only where the desktop offers it and the person agreed. `ask: false` cannot skip this
  dialog, so an unattended Wayland machine may need someone there the first time.
- **The OS's limits stay** (changed later by `desktop.unattended`, see [desktop.md](desktop.md#screens-nobody-sits-at)). macOS Screen Recording and Accessibility are granted by the user. The UAC prompt, login window and
  locked screen are not captured or controlled, and nothing tries to get round that.
- **Clean end.** On End, expiry, disconnect, lock or crash of the peer, every held key and button is released.
- Screen contents are never written to disk or logged. Typed text is never logged: history says "typed 12 characters".

## Reaching 60 frames a second

- Capture is driven by the display and sends only changed frames; an idle screen costs almost nothing.
- **Newest frame wins.** There is one slot between each stage. A slow link drops old frames before encoding rather than queueing them.
- The viewer acknowledges frames. Bitrate, then size, then rate step down when round trips grow, and recover slowly.
- A lost or reset decoder asks for a key frame.
- Input has priority over video on the socket. Moves are merged to one per frame; presses, releases and keys never are.
- **Budget at 1080p60:** 16.7 ms a frame: capture 2, encode 6, encrypt and send 1, decode 4, draw 2.

## Transport

- A WebSocket relay on Boost.Beast (already a dependency), in the fleet server on its own port (`--desk-port`, off by default).
  This is the first WebSocket piece of [plan-live.md](plan-live.md) and needs no change to the existing HTTP server.
- Two sockets are joined by the session id, each with its own bearer ticket, made from the report or admin token. The relay has caps on sessions, message size and
  queued bytes, and closes at the grant's expiry.
- TLS as for the main port. Without TLS it only binds to loopback.

## Macros

A signed `macro` command carries the whole macro, so what runs is exactly what was signed:

```json
{"name": "Open the licence page", "display": 0, "repeat": 1, "steps": [
  {"move": [0.5, 0.42], "ms": 200},
  {"click": "left", "count": 2},
  {"wait": 500},
  {"key": "ctrl+shift+p"},
  {"text": "licence"},
  {"press": "shift"}, {"scroll": [0, -3]}, {"release": "shift"},
  {"drag": [[0.2, 0.2], [0.6, 0.6]], "ms": 400}
]}
```

- The parser (`fleet::Macro`) reads the whole macro first and rejects it with a reason: unknown steps or keys, positions outside 0..1,
  a press never released, more than 2,000 steps, or more than 10 minutes.
- Needs `desktop.macros` from the owner, then the same consent, banner and End button as a session.
- The person's own mouse or keyboard input pauses the macro; it then ends unless they choose Continue.
- The result says how many steps ran and why it stopped.
- `updraftctl fleet push --action macro --macro FILE`; `updraftctl fleet macro check FILE` validates without sending.
- The console can record a macro during a control session, edit it as text, and play it in the session or push it to machines.

## Console

A **Desktop** window from a machine's details: the picture, view or control, display, fit or actual size, the six-digit code,
measured frame rate and round trip, macros, and End. Shortcuts go to the remote machine only while the picture has focus,
and one shown key combination always gives the keyboard back.

## Steps

1. `fleet::Macro`, the `desktop` and `macro` commands, the owner settings, and their fuzz tests.
2. `libs/desk`: types, handshake, encryption, pacing, tiles codec and the test backend.
3. The relay and both clients.
4. macOS backend, then Windows, then X11, then Wayland.
5. Tray consent, banner and history; the console window; the CLI.
6. README, SECURITY-AUDIT, fleet-console docs and screenshots.

## Tests

- Handshake: wrong key, replay, reordering, tampering, changed machine key, expired grant, a second viewer.
- Scope: input in a `view` session is refused by the agent, whatever the viewer sends.
- Input: every end path releases held keys. Macro timing, stop and pause.
- Speed: the moving test pattern at 1080p60, encode to decode through a real local relay, with measured rate and latency.
- Fuzz: macros, session messages, tile packets, relay frames.
- Real screens and real input on macOS and Windows are checked by hand, with the owner's permission.
