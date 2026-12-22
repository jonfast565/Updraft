# The Wayland backend against real desktops

Runs GNOME, KDE Plasma or sway without a screen in a Docker container, each with PipeWire, WirePlumber and the real desktop
portal, and tries `libs/desk/src/linux` against it. Run by hand: it needs Docker and is not part of `ctest`.

**It never touches this computer's screen, mouse or keyboard.** The containers get no display, device or socket of the host,
no extra rights and no published port; everything happens on a virtual monitor inside.

```
cd tests/desk/wayland
docker build --target gnome -t updraft-wayland-gnome .        # or kde, wlroots; about 1 GB each on top of the base
docker run --rm -v "$PWD/../../..":/src:ro -v updraft-wayland-build:/build updraft-desk-linux bash /src/tests/desk/wayland/build.sh
./run.sh gnome                                                # everything, about 2 minutes
./run.sh gnome LAYOUT=de SCALE=1.5 --only view,control        # another layout (us, de, fr) and scale
./run.sh gnome --notify                                       # input as with a portal that has no ConnectToEIS
KEEP=1 ./run.sh gnome                                         # leaves the container up; logs are in its /tmp/logs
```

Docker's disk needs about 5 GB free for one desktop's image while it is built. Build one at a time, and remove it (`docker rmi`)
before the next: a full disk stops every other container too.

The base image `updraft-desk-linux` is Debian 13 with Updraft's build tools and `libdbus-1-dev libpipewire-0.3-dev libei-dev
libxkbcommon-dev` (`--build-arg BASE=...` for another one). Build again after changing the source.

| File | |
|---|---|
| `Dockerfile`, `run.sh`, `session.sh`, `desktop.sh`, `enter.sh` | the desktops, and how they start |
| `build.sh`, `desk.cpp`, `KwinInput.h` | the harness: the library's `Desktop`, driven line by line |
| `check.py` | the checks |
| `probe.py` | runs full screen in the terminal `foot`: known colours in the corners, and a log of each key, button and wheel event |
| `dialog.py` | answers the portal's dialog |

**How the dialog is answered.** The portal's dialog comes up as for anyone. `dialog.py` finds its buttons through the
accessibility interface (AT-SPI), as a screen reader would, and presses them. Updraft has nothing of the kind and there is no
way around the dialog in it. On sway, `xdg-desktop-portal-wlr` is told by its own setting to share the one screen without asking.
GNOME runs with `--unsafe-mode`, only so that `check.py` can press the Stop button in its panel and close the overview.
`loginctl` is a stand-in that says "active, not locked", as there is no logind.

**What it cannot show.**
- KDE's screen: KWin shares screens only when it draws with OpenGL, for which it wants a graphics device (`/dev/dri`), and a
  container has none. There `check.py` tries the refusals in KDE's dialog, and Updraft's libei input on the connection KWin makes
  for its portal. On a Linux host with a graphics device or the `vgem` module, `docker run --device /dev/dri` should be enough
  for the rest; that was not tried.
- sway's screen with Debian's `xdg-desktop-portal-wlr`, which wants such a device too. `./run.sh wlroots XDPW=shm` runs a build of
  the same version without that one condition.
- Speed: everything is drawn by the CPU, the terminal's moving picture too. The frames a second are not those of a real desktop.
- A real lock screen, several monitors, and hardware pictures (DMA-BUF).
