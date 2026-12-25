# Plan: lighter screen sessions, and one mouse pointer

**Decided on 25 December 2026:** all of it gets built, H.264 on Linux too, as something to **opt in** to. **Lighter sessions** is a setting, off by default; with it off a session is as it was before, and it can be changed
back at any time. Only hiding your own pointer is there without it.

**Built on 25 December 2026**, all but newer video (HEVC, AV1), which was "perhaps never", and the pointer apart on Wayland. How it works is in [desktop.md](desktop.md#lighter-sessions).

Measured with `updraft-deskbench`, 1920 × 1080, a debug build on a Mac, data to the console:

| What happens | Tiles, standard | Tiles, lighter | H.264, standard | H.264, lighter |
|---|---|---|---|---|
| Only the pointer moves | 236 kbit/s | 0 | 176 kbit/s | 0 |
| Scrolling a page of text | 9.1 Mbit/s | 1.4 Mbit/s | 1.1 Mbit/s | 1.0 Mbit/s |
| Two windows in turn | 441 kbit/s | 2 kbit/s | 436 kbit/s | 435 kbit/s |
| Typing | 26 kbit/s | 27 kbit/s | 82 kbit/s | 84 kbit/s |

- **Mouse and keyboard:** 14 instead of 36 to 41 kbit/s, and a third of the messages.
- **On a slow line** (5 Mbit/s, 40 ms each way) scrolling with tiles takes 77 ms to the console instead of 174, and one picture in twenty 81 ms or more instead of 1.4 seconds.
- **The price:** looking for what moved takes about 2 ms a picture. With H.264 only the pointer and the mouse gain.

## What a session costs today

Measured on this Mac, 1920 × 1080 at 60 pictures a second, with a screenshot of the console as the screen:

| What happens | H.264 | Tiles |
|---|---|---|
| First picture | 49 KB | 228 KB |
| Only the pointer moves | 370 kbit/s | 605 kbit/s |
| Everything moves (`updraft-deskbench`) | 2.5 Mbit/s, 12 ms to the console | 15.7 Mbit/s, 37 ms |

Macs and Windows send H.264. Linux and Haiku send tiles, because their agents have no H.264.

- **The pointer is part of the picture.** Each movement makes a new picture of the screen, to be compressed, sent and unpacked. The data is modest; the wait is what you feel, and it grows when the line is busy.
- **Two pointers are on screen:** yours, and the machine's, which follows behind.
- **A movement is 11 bytes**, but goes out by itself up to 125 times a second. With encryption and the network's own headers I reckon about 110 bytes each, so about 110 kbit/s upwards. Calculated, not measured.
- **Each picture is acknowledged by itself**, up to 60 times a second.
- A screen where nothing changes sends no pictures already.

## One pointer

**First, by itself (built):** your own pointer disappears over the machine's picture while you control it. It stays when you only watch, before you pressed **It matches**, over the bars and buttons, and when no picture has come for a second, so you never lose it.

That alone has a price: the pointer left is the one that lags. So then:

**The pointer travels apart from the picture.** The machine sends its shape once (arrow, hand, text) and then only where it is. The console draws that shape exactly where your hand is, without waiting. When someone or something else moves the pointer there, a macro for example, it is drawn where the machine says.

| System | Shape and picture apart |
|---|---|
| Windows | The system already hands them over apart; we paint them together today |
| Linux, X11 | Yes |
| Linux, Wayland | No: the desktop wants to know before the console has said what it wants, and a heavier session is to stay as it is |
| macOS | Yes |
| Haiku, old clients | To be looked at; until then the pointer stays in the picture and only yours is hidden |

## Mouse and keyboard

1. **Movements in bundles:** at most one message for each picture shown (60 a second instead of 125), with the points in between, so drawing by hand stays smooth. Presses and keys never wait, and take the movement before them along, as today.
2. **Shorter messages:** positions as differences, 2 to 4 bytes instead of 11.
3. **Acknowledgements ride along** with a movement when one is going out anyway.

Expected: less than half the data upwards. Keys are so few that there is nothing to save; for them only the wait counts.

## The picture

In order of what they should bring:

1. **No picture for a pointer** (above): moving the mouse over a still screen costs next to nothing.
2. **Scrolling and moved windows as "copy this from there"** for tiles. Windows tells us what moved; elsewhere we look for it.
3. **Tiles that came before aren't sent again:** both sides keep the last ones, so switching between two windows costs little.
4. **H.264 on Linux** where the graphics card does it (VA-API), and tiles where it doesn't. The largest gain for Linux, and the most work.
5. **Slower when nobody looks:** with the window hidden or minimised, one picture a second.
6. **Newer video (HEVC, AV1)** where both sides do it in hardware. Last, and perhaps never.

## Order

1. Hide your pointer. Small, and you see it at once.
2. The measurement: `updraft-deskbench` gets pointer, typing, scrolling and window switching, with bytes both ways and a slow line, so each later step shows what it brought.
3. The pointer apart from the picture.
4. Mouse messages.
5. Copies, tiles kept, hidden windows.
6. H.264 on Linux.

Nothing here changes who may see or control a machine, or the encryption. Both sides are updated together; the format of today stays for heavier sessions and for the old clients, with the same tests as today.

## The setting

**Lighter sessions**, off by default. With it off, both sides speak exactly what they speak today, so the heavier session is a tested way of its own, not what is left over. The console says what it wants when a session starts, and the machine
answers with what it can do; whatever one of them lacks stays as it is today.
