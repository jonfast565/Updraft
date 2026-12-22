#!/usr/bin/python3
"""Runs in a full-screen foot terminal: paints known colours and writes down every key, button, wheel and pointer event.

The log has one JSON object a line: {"key": code, "mods": n, "type": 1 press|2 repeat|3 release, "text": "..."} from the kitty
keyboard protocol, {"mouse": button, "x": pixel, "y": pixel, "down": bool} from SGR pixel reporting (64 up, 65 down,
66 left, 67 right; +32 = motion). `probe.py LOG busy` also keeps the middle of the screen moving."""
import json, os, re, select, signal, sys, termios, time, tty

log = open(sys.argv[1], "a", buffering=1)
flag = sys.argv[1] + ".busy"          # while this file exists the screen moves
out = sys.stdout


def paint(*_):
    cols, rows = os.get_terminal_size()
    out.write("\x1b[48;2;192;96;48m\x1b[2J")
    block = " " * 12
    for (r, c, rgb) in ((1, 1, "255;0;0"), (1, cols - 11, "0;255;0"), (rows - 3, 1, "0;0;255"), (rows - 3, cols - 11, "255;255;0")):
        for i in range(4):
            out.write(f"\x1b[{r + i};{c}H\x1b[48;2;{rgb}m{block}")
    out.write("\x1b[48;2;192;96;48m\x1b[H")
    out.flush()


def busy(n):
    cols, rows = os.get_terminal_size()
    for r in range(rows // 4, 3 * rows // 4):
        out.write(f"\x1b[{r};{cols // 4}H\x1b[48;2;{(n * 7 + r * 5) % 256};{(n * 3) % 256};{(r * 9) % 256}m" + " " * (cols // 2))
    out.flush()


old = termios.tcgetattr(0)
tty.setraw(0)
out.write("\x1b[?25l\x1b[?1003h\x1b[?1016h\x1b[>31u")   # all motion, in pixels; every key with its releases and text
signal.signal(signal.SIGWINCH, paint)
paint()
log.write(json.dumps({"ready": list(os.get_terminal_size())}) + "\n")
data, n, moving = "", 0, False
KEY = re.compile(r"\x1b\[(\d+)?(?::\d*)*(?:;(\d*)(?::(\d))?)?(?:;([\d:]*))?([u~A-HPQRS])")
MOUSE = re.compile(r"\x1b\[<(\d+);(-?\d+);(-?\d+)([Mm])")
while True:
    now = os.path.exists(flag)
    if now:
        busy(n)
        n += 1
    elif moving:
        paint()
    moving = now
    if not select.select([0], [], [], 0.008 if now else 0.1)[0]:
        continue
    data += os.read(0, 65536).decode("utf-8", "replace")
    while data:
        m = MOUSE.match(data)
        k = None if m else KEY.match(data)
        if m:
            log.write(json.dumps({"mouse": int(m[1]), "x": int(m[2]), "y": int(m[3]), "down": m[4] == "M"}) + "\n")
        elif k:
            text = "".join(chr(int(c)) for c in (k[4] or "").split(":") if c)
            log.write(json.dumps({"key": int(k[1] or 1), "end": k[5], "mods": int(k[2] or 1) - 1, "type": int(k[3] or 1), "text": text}) + "\n")
        elif data[0] == "\x1b" and len(data) < 40 and not re.search(r"[A-Za-z~]", data[2:]):
            break                       # the rest is still to come
        else:
            log.write(json.dumps({"raw": data[0]}) + "\n")
            data = data[1:]
            continue
        data = data[(m or k).end():]
