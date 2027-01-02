# Seeing and controlling a machine's screen, and macros

From the fleet console's **Desktop** window an operator can see a machine's screen, control it with mouse and keyboard, hear it and
talk to whoever sits there, and play macros on it. It is off until it is turned on for the machine, the person at the screen is asked and sees a banner the
whole time, and the fleet server passes on only sealed messages.

## Turning it on

**For the machine**, in the agent's config, or for many from the [console's settings](central-control.md#settings). To keep it off whatever the fleet says, add `"locks": ["desktop"]`; to be asked always, `"locks": ["desktop.ask"]`:

```json
"report": {"url": "https://fleet.example.com:8444/v1/report", "commands": true},
"desktop": {"enabled": true, "control": true, "macros": false, "ask": true, "max_minutes": 60, "max_fps": 60}
```

| Key | Default | Meaning |
|---|---|---|
| `enabled` | `false` | The screen may be seen |
| `control` | `false` | The operator may take control of mouse and keyboard, at any time. Without it a session only sees |
| `macros` | `false` | Macros may be played (pushed ones, and while the operator has control) |
| `sound` | `false` | The operator may hear what the machine plays, and talk from its speakers: see [Sound](#sound) |
| `microphone` | `false` | The operator may ask to listen to the machine's microphone. The person there is asked each time, whatever `ask` says. [Protected](central-control.md#settings): a person approves it |
| `ask` | `true` | The person at the machine must press Allow each time. Anything but `false` counts as `true`. `false` works only where the setting cannot be another program's: see [Who may say not to ask](#who-may-say-not-to-ask) |
| `unattended` | `false` | A session may start and go on where nobody sits: see [Screens nobody sits at](#screens-nobody-sits-at) |
| `hold_input` | `true` | While somebody controls the machine, its own mouse and keyboard do nothing, where the system allows it: see [Their mouse and keyboard wait](#their-mouse-and-keyboard-wait) |
| `max_minutes` | `60` | The longest one session may last (1 or more; over 480, whoever approves needs the right [`unlimited-time`](central-control.md#rights)), whatever the operator asked for |
| `max_fps` | `60` | Frames a second at most (1 to 60) |

The Updraft app (the tray app) shows the screen, as the user at the screen: the agent itself cannot see it. When the app is not running, the agent opens it for that user and waits up to 30 seconds. It
talks to the agent on a local socket of its own (`<ipc_name>-desk`), which exists only while `enabled` is on. On a
machine-wide agent only the user at the machine's own screen (or an administrator) may use it.

### Who may say not to ask

The Updraft app asks the operating system who serves the agent's socket, and reads what is asked for only from the approved
command, which it checks once more itself.

| The agent runs as | The app | `"ask": false` |
|---|---|---|
| The system (root, SYSTEM, an administrator) | Believes it | Works |
| The user | Cannot tell the agent from another program of that user | Does not work: the person is always asked, and told that a program under their account asks |

So an unattended machine needs a machine-wide agent. The [console's settings](central-control.md#settings) turn the question off for one or many: **Ask the person there**.
Somebody still has to be signed in with the screen unlocked, unless the next setting is on, too.

### Their mouse and keyboard wait

Two people at one mouse get in each other's way. So from the moment the operator takes control until they give it back, the machine's own mouse and keyboard do nothing. Somebody who only looks locks nothing.

- **The way out:** pressing **Esc three times** within two seconds, at the machine, gives everything back at once and ends the session. The question before the session and the red banner say so.
- **Unlock their input** in the console's window lets the person there type, a password for instance, and **Lock their input** takes it back.
- It is given back by itself when the operator's connection goes quiet, while a macro waits for the person, when the session ends, and when Updraft is killed or hangs (after 5 seconds at most).
- A pushed macro without a session locks nothing: it stops when the person uses the mouse, as before.
- `hold_input` turns it off for one machine or many: **Lock their mouse and keyboard** in the console's settings.

| System | How | What it can't do | Tried |
|---|---|---|---|
| Windows | Low-level hooks | Ctrl+Alt+Del always works. Input into a window with administrator rights isn't held, unless the session runs [without anybody there](#screens-nobody-sits-at). A touch screen or pen may get through | **No**, only compiled |
| macOS | An event tap, with the same permission that controlling needs | While a password field has the keyboard, macOS shows nobody what is typed, so nothing is held then | **No**: only what it decides about made-up events |
| Linux, X11 | The real devices are grabbed from the X server | Nothing is held without a keyboard, as nobody could press Esc then | Yes, Xorg in a container with a made-up mouse and keyboard, also killed while it held them |
| Linux without anybody there | The kernel's devices are grabbed (`EVIOCGRAB`) | The same | Yes, the kernel's part, with made-up devices |
| Linux, Wayland | Not possible: the portal offers nothing for it | | |
| Haiku | Not possible: the person's input can't be told from the session's | | |

Where it can't be done, the button is off and says so, and both mice work as before. The old clients are in [old-systems.md](old-systems.md).

### Screens nobody sits at

**Without anybody there** (`desktop.unattended`) lets a session start without the question and go on at the sign-in screen, a locked screen and Windows' own
prompts (UAC). It is [protected](central-control.md#settings): a person approves it, never the server, because whoever can answer UAC's prompt can do anything on the machine. It works on a machine-wide agent only.
`"locks": ["desktop.unattended"]` keeps it as the machine's file says.

The agent then starts a helper of its own for each session, `updraft-desk` (on a Mac the Updraft app itself), instead of asking the app of whoever is signed in. The helper ends with the session.

- **You sign in there as if you stood in front of it.** Type the password at the machine's own sign-in screen. Updraft stores and sends none.
- **Locked again afterwards.** If somebody was signed in or the screen was unlocked during the session, the screen is locked when it ends, also when the connection drops.
- **Whoever is signed in** sees the red banner with **End**, from the Updraft app. At the sign-in screen and on a locked one there is no banner.
- **Ctrl+Alt+Del** is a button in the console's window, for Windows only: Windows takes these keys from nobody but a service.
- Macros without a session still need somebody signed in, and the Updraft app.

| System | How | Tried |
|---|---|---|
| Windows | The helper runs as SYSTEM in the console's session and follows the desktop that takes input | Through an agent and a fleet server, in a virtual machine with Windows 11 (arm64): the desktop, UAC's prompt (seen, and closed with Escape), Ctrl+Alt+Del, locking, the lock screen and typing into its password field, a display that was switched off. Not tried: signing in all the way, nobody signed in since the start, the lock at the end |
| Linux | The helper runs as root: the picture comes from the kernel's display (KMS), mouse and keyboard go in through `/dev/uinput`. No portal, no dialog, any desktop. Needs `libdrm`; pictures in a graphics card's own layout also need EGL and OpenGL ES (`libegl1`, `libgles2`) | In a virtual machine with Debian 13: LightDM's sign-in screen, also with the monitor off, signing in, Openbox on X11, sway on Wayland, `swaylock`. The sign-in ran through the installed agent and a fleet server. Not tried: real graphics cards, NVIDIA's driver, GDM and SDDM |
| macOS | The app runs as root in the session at the screen, or at the login window through the LaunchAgent `com.updraft.desk` | In a virtual machine with macOS 27: the helper starts in the session of who is signed in and at the login window, and refuses with `no-permission` as long as macOS does not allow it. **Seeing and controlling the screen: not tried.** Screen Recording and Accessibility have to be allowed for Updraft first, once. With FileVault nothing of ours runs after a restart until the disk is unlocked |
| Haiku | Has no sign-in screen: `ask` off is enough | |

On Linux, `no-user` and `locked` are no refusals any more, so the desktops whose lock screens tell nobody (sway, i3) work, too.
**On a Mac**, the first request puts Updraft into System Settings, Privacy & Security, where an administrator turns it on once, under Screen & System Audio Recording and under Accessibility. Nothing of ours can do that for them, and a management
profile can allow only the second. The permission belongs to the app's signature, so an app that is not signed with a Developer ID needs it again after every update.
**A display that sleeps** is woken when a session starts, on every system, and kept on until it ends.
A machine without a monitor may have nothing to show. That has not been tried; if so, a plug that pretends to be a monitor helps. A Linux server without a desktop has only its [terminal](terminal.md).

**What this cannot stop.** A program that already runs as the user can do much of this without Updraft. On macOS there is one
difference: once Updraft was allowed Screen Recording and Accessibility, such a program could try to use them through
Updraft. It cannot do so silently: it can only bring up the question, which names it as unverified, and it cannot
press Allow without having Accessibility itself. A program that loads its own code into Updraft's process is stopped only by
a signed app with the hardened runtime.

**On the fleet server**, the relay, on the server's own port:

```
updraftfleetd --port 8444 --data fleet.sqlite --tls cert.pem --tls-key key.pem --desk
```

The same relay carries [terminals](terminal.md). `--desk-port 8445` gives it a port of its own, as well or instead (`"desk": true` in the server's config is `--desk`).
Where no WebSocket gets through it works over server-sent events or long polling, with fewer pictures: see [live.md](live.md).

It uses the main server's address and certificate. The machine's side has to be a machine that [joined](central-control.md#machines). The console's side joins with a pass that the server
gives only to whoever asked for the session; it ends with their sign-in, account or role. Without TLS it only listens on the machine itself.
When a proxy ends TLS in front of it, `--desk-url wss://fleet.example.com/desk` says what consoles and agents should
connect to; its host must still be the host of the agents' `report.url`.
The relay keeps its sessions in memory: after a server restart, ask to connect again.

**What the system asks for:**

| System | What is needed |
|---|---|
| macOS 12.3 or later | The person allows Updraft in System Settings, Privacy & Security: Screen & System Audio Recording to see, Accessibility (macOS 27 calls it Device Control and Data Access) to control. macOS asks after they press Allow, for one of them each time, so the first session takes three requests. Updraft has to be started again after each; allowing both in System Settings beforehand saves that. macOS 27 then asks once more whether Updraft may see the whole screen. Tried from the console with mouse and keyboard in a virtual machine with macOS 27.2: see and control, typing, copying, dragging, the wheel, see only, a locked screen (it ends the session), and End from both sides |
| Windows | Nothing. Windows with administrator rights in front (and the UAC prompt) do not take input; while the prompt is open the picture stands still. Tried from the console with mouse and keyboard in a virtual machine with Windows 11 24H2 (arm64): see and control, see only, the prompt, a locked screen (it ends the session), and End from both sides |
| Haiku | Nothing. To control, Updraft puts an input device of its own into the person's add-ons and takes a newer one along by itself. The person's own mouse and keyboard can't be told from the session's, so using them does not pause a macro. Tried from the console with mouse and keyboard in a virtual machine with R1/beta6: see and control, typing, copying, dragging, the wheel, and End from both sides |
| Linux, any | systemd-logind, and GNOME or KDE, whose lock screens tell it when they lock. Others (i3lock, slock, xscreensaver, swaylock) do not, so there Updraft cannot know that the screen is unlocked and shares nothing |
| Linux, X11 | An X server with MIT-SHM, XFixes and XTest |
| Linux, Wayland | A desktop portal with ScreenCast (to see) and RemoteDesktop (to control). The desktop shows its own dialog, where the person picks the screen. To control, GNOME also wants **Allow Remote Interaction** turned on there; it is off by default. Both remember the answer, so they ask once; no setting answers for the person. PipeWire has to be running for the person. The script template **Prepare a Linux desktop for remote control** (script editor, File, New from template) installs and starts what is missing. Updraft's windows go through Xwayland, because only there a banner can stay in front of other windows; without Xwayland a window can cover it. KDE needs a graphics device to share its screen. Tried from the console with mouse and keyboard in a virtual machine with Debian 13: GNOME 48 and KDE Plasma 6.3, each on Wayland and on X11. sway and other wlroots desktops share nothing, for the lock-screen reason above |

## A session

1. In Machines, select one and press **Desktop…**. Choose how long, and how long to wait for the machine, and the approval key. The console approves a `desktop` command. The agent gets it with its next
   report, so a machine with a long `check_interval_minutes` needs a long wait.
2. The person at the machine sees what is asked for and the name of your account from the [trust file](central-control.md), with **Deny** as
   the default. **Allow** lets you take control whenever you want to, **Only see** never. No answer in 30 seconds is Deny.
3. Every session begins with looking. **Take control** in the bar over the picture gives you mouse and keyboard at once, without another question, and **Give back control** returns them: nothing stays pressed, a macro stops, and their
   own mouse works again. You can do that as often as you like. Where you can't take control, the button is off and says why: the owner's `control` is off, the person chose Only see, or the system doesn't allow it.
   A red banner on every screen says who sees or controls it at the moment, with **End**. The banner and the console show the same six
   digits.
4. **Is it that machine?** When somebody [vouched](central-control.md#machines) for its key and name, there is nothing to do. Otherwise the console says
   *Nobody has vouched for this machine*, and sends nothing you type or click until you press **It matches**. Ask the person at the machine to read you the code in the red banner. With nobody
   there, run this on the machine, as the agent's user, over a way in you already trust, and compare the fingerprint:
   `sudo updraftd fingerprint --config /etc/updraft/agent.json`. If they differ, press **It differs: end**: something
   between you and the machine answered in its place.
5. Your own pointer hides over the picture while you control it, so there is only the machine's. It comes back when no picture answers for a second.
   Click the picture to type on the machine. Every key goes there, including the console's own shortcuts, until you press
   **Ctrl+Alt+Shift+Esc** or click elsewhere. (Shortcuts your own system keeps to itself, such as ⌘Tab, stay with you.)

![Asking](screenshots/session-20-desktop-ask-light.png) ![A session](screenshots/session-21-desktop-live-light.png)
![Comparing](screenshots/session-24-desktop-first-light.png) ![Consent](screenshots/desk-1-consent-light.png)
![Banner](screenshots/desk-2-banner-light.png)

A machine that goes by another name than the one vouched for is compared, too: names come from the fleet server, which could swap two of them.
If your account may vouch for machines, **They match** also vouches for it, and nobody has to compare again. Otherwise you are asked again next time. A machine
whose key does not follow from the one somebody vouched for is refused: it has to [join again](central-control.md#machines).

**Who is asking.** The approver's account in the [trust file](central-control.md) must be allowed `desktop` or `macro`, and the question, banner and history show that account's name: "From Alex from IT, whose key was
checked." `desktop` can't need two people, because a live session can't wait for a second person; `macro` can.

The session ends on End at either side, when its time is up, when the screen is locked or the user logs out (not with `unattended`), when the
connection drops or either side stops answering for 12 seconds. Keys and buttons held down are released in every case, and
already after 4 seconds without a word from the console. While Windows shows its UAC prompt they cannot be released (except with `unattended`), so that
happens as soon as the desktop is back. A `kill` of the Updraft app releases them too; if it crashes or is killed by force, a key
can stay down on Windows and X11 until it is pressed once by hand.

**Old systems.** The clients for [Windows 3.1 to 8.1, Mac OS 9 and earlier, and old Mac OS X](old-systems.md#seeing-and-controlling-the-screen) do this too, with the same settings, question, digits and limits. They get the command within seconds, and their half of the session's key is
worked out instead of random, so there is no forward secrecy on their side.

**Refusals** of the command: `desktop-off`, `macros-off`, `relay-host` (the relay is not on the fleet server's
host), `no-tray` (the Updraft app is not there, or did not start), `no-user` (nobody is logged in at the screen), `locked`, `session-unknown` (it cannot tell whether the
screen is locked), `view-unsupported`, `control-unsupported` (a macro only), `busy`, `denied`, `no-answer`, `expired`; with `unattended` also `no-helper` (it could not be started) and `helper-gone`. How a session went
is in the machine's history and the command's output, for example "someone at this machine ended it, 184 seconds, controlled for 95 seconds, 41 key
presses, 12 clicks". The machine's history also has each time control was taken and given back, and the microphone listened to. What was typed is never recorded, only how much.

## Sound

Three lines, each with a button of its own in the bar over the picture. None starts by itself.

| Line | Needs | The person there |
|---|---|---|
| **Their sound**: what the machine plays, to you | `desktop.sound` | is told in the question at the start, and by the banner |
| **My microphone**: your voice, from the machine's speakers | `desktop.sound` | the same |
| **Their microphone**: what is said near the machine, to you | `desktop.microphone` | is asked **each time**: Deny is the default, and 30 seconds without an answer are Deny. The banner then has **Turn off microphone** |

- **Volume and devices** are behind the arrow beside each button: volume up to 200%, mute, how loud it is now, your speakers or microphone, and the machine's. The console remembers volume and your own devices.
- **Muting your microphone** lets go of it: nothing is taken from it until you turn it on again.
- **Only see** at the start means no sound either. After three times no to the microphone, the session doesn't ask again.
- **Where nobody sits** (`unattended`) there is sound, but never the microphone: nobody could say yes.
- **Nothing before the codes are compared**, as with mouse and keyboard.
- **Nothing is recorded.** The history has how long each line was on, and when somebody began and stopped listening to the microphone.
- The voice comes from the speakers. It isn't a microphone that programs there could use.

| System | Hears what it plays | Tried |
|---|---|---|
| macOS 13 or later | With ScreenCaptureKit, under the same permission as the screen. The microphone has one of its own, which macOS asks for the first time | **No**: only compiled, and the session with made-up devices |
| Windows 10 or later | WASAPI's loopback | **No**: written, not compiled |
| Linux | The monitor of PulseAudio or PipeWire. With nobody there the helper runs as root and finds neither | **No**: written, not compiled |
| Haiku, old systems | No sound | |

Sound shares one line with the pictures. While any is on, pictures go in small pieces so that sound gets in between, and sound that comes too late is left out. Measured with made-up devices: 0.1 seconds late on a fast line,
0.14 to 0.22 on one with 4 Mbit/s and 40 ms, where 80 ms of 12 seconds were missing. It is Opus, 96 kbit/s for what the machine plays and 32 for voices.

![Sound](screenshots/session-28-desktop-sound-light.png) ![Volume and devices](screenshots/session-29-desktop-volume-light.png)
![The microphone's question](screenshots/desk-7-microphone-light.png) ![The banner](screenshots/desk-8-banner-sound-light.png)

## Macros

A macro is mouse and keyboard input with timing, as JSON:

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

| Step | Meaning |
|---|---|
| `move` [x, y], `ms` | Move the pointer, taking `ms`. Positions are 0 to 1 of the display. The first timed move of a macro jumps at its end, as where the pointer was is not known |
| `click` left, right, middle, back, forward; `count` 1 to 3 | Click where the pointer is |
| `wait` ms | |
| `key` "ctrl+c" | Modifiers (`ctrl`, `shift`, `alt`, `meta`, also `cmd`, `option`, `win`) and one key, by where it is on a US keyboard |
| `text` "..." | Type these characters, whatever the layout. On Linux a character the layout has no key for is an error, and nothing of that text is typed; a Wayland desktop whose portal lacks ConnectToEIS drops such a character without saying so. About 30 characters a second: Windows 11's Notepad mixes them up when they come faster |
| `press`, `release` | Hold a key over other steps |
| `scroll` [right, down] | Lines; negative is left and up. Linux scrolls three lines at a time: the rest waits for the next |
| `drag` [[x, y], [x, y]], `ms` | With the left button |

The whole macro is read first and refused with a reason if anything in it is wrong: an unknown step, field or key, a position
outside 0 to 1, a key pressed and never released, more than 2,000 steps, or more than 10 minutes with its repeats.

```
updraftctl fleet macro check licence.json
updraftctl fleet push ... --action macro --macro licence.json --machine ID
```

A pushed macro needs the owner's `macros`, then the same question, banner and End button, and ends after `max_minutes`. It acts on
whatever is in front when it arrives, so it is valid for only 15 minutes unless you say otherwise (`--valid-for`, or the wait in
the console). A machine that reports every few hours will usually miss it. When the person uses their own mouse
or keyboard it lets go and waits for **Continue**, and ends after 30 seconds without it. (On Wayland no program can see
that, so the question says that only End stops it.) While you have control, the **Macros** panel records what you do on the
picture, lets you edit and check it as text, and plays or pushes it.

The text of a macro travels approved but not encrypted, through the fleet server, like a script. Do not put passwords in one.

## How it works

- `libs/desk` has the one `Desktop` interface with its backends, the codecs, the sealed session, pacing and the macro
  player. `libs/desk_net` is both ends' connection to the relay, `libs/desk_relay` the relay. `agent::DeskBroker` checks commands against
  the owner's settings and signs the handshake; `ui::DeskController` is the tray app's side.
- Pictures are H.264 from the system (VideoToolbox on macOS, Media Foundation on Windows), or **tiles**: the 64x64 blocks
  that changed, compressed with zstd, without loss. Linux machines send tiles (but see lighter sessions), and the console on Linux shows only tiles,
  so a Mac or Windows machine sends it those. Old systems send **run tiles**: the same blocks, packed in a way that a slow computer manages.
- Only the newest picture is kept anywhere, so a slow connection shows fewer pictures, not old ones. When answers come late,
  the bitrate goes down first, then the size, then the rate; they come back slowly.
- `libs/sound` has the devices (miniaudio; ScreenCaptureKit for what a Mac plays), Opus, what evens out late packets, and the filter that takes the operator's voice out of what goes back to them (SpeexDSP).
- `updraft-deskbench [tiles|h264] [seconds=] [scene=still|typing|scrolling|windows] [pointer] [lighter] [sound] [mbit=] [wait=]` (built with the tests) measures a made-up screen
  through a local relay: bytes and messages both ways, and on request over a slow line.

## Lighter sessions

**Settings, Screen sharing, Lighter sessions** in the console, off by default, for slow lines. It counts from the next session. With it off, not a byte is another than before.

- **The machine's pointer comes apart from the picture.** The console gives your own pointer its shape, so it is where your hand is without waiting. When a person or a macro there moves it, it is drawn where the machine says.
- **Movements go together**: at most one message for each picture shown, with the points in between, and each point as the step from the one before. A press or a key never waits.
- **Tiles that came before are named, not sent**: scrolled and moved parts are "copy this from there", and both sides keep the last 3072 tiles that stood still for half a second, for windows that come back. Still without loss.
- **A hidden or minimised window** gets one picture a second.
- **On Linux, H.264 from the graphics card** where it has it (VA-API, looked for at run time), and tiles where it doesn't. Unlike tiles, H.264 isn't exact.

| Pointer apart | |
|---|---|
| Windows; Linux with X11 | yes |
| Linux with nobody there | yes. The kernel mostly doesn't say which pixel of a pointer points: it is guessed, and known a tenth of a second after you moved it |
| macOS | yes, written; seen only without a session |
| Linux with Wayland | no: the desktop asks how the pointer is to come before the console has said what it wants |
| Haiku, old systems | no. Old systems send what they always do, whatever the setting says |

Both sides must know lighter sessions. An agent from before ends such a session at once, and the console says what to do.

**Building on Linux.** Each part is built when `pkg-config` finds its libraries, and a build without them says so on the
machine: X11 needs `x11 xext xfixes xtst` (and uses `xdamage xrandr xi` when present); Wayland needs `dbus-1` and
`libpipewire-0.3` (and uses `libei-1.0` with `xkbcommon` when both are present); H.264 needs the headers of `libva`.
