#!/usr/bin/env python3
"""mac9.py MONITOR step...   steps: key:meta_l-o  type:text  click:x,y  dbl:x,y  by:x,y (from where it is, for menus)  tap (a click there)  wait:s  shot:file.png"""
import os, socket, subprocess, sys, time

class Mon:
    def __init__(self, path):
        self.s = socket.socket(socket.AF_UNIX); self.s.connect(path); self.s.settimeout(0.3); self.drain()
    def drain(self):
        out = b""
        try:
            while True:
                d = self.s.recv(65536)
                if not d: break
                out += d
                if out.endswith(b"(qemu) "): break
        except socket.timeout: pass
        return out
    def cmd(self, c): self.s.sendall(c.encode() + b"\n"); return self.drain()

NAMES = {" ": "spc", ".": "dot", "-": "minus", "\n": "ret", "/": "slash", ",": "comma", ":": "shift-semicolon", "=": "equal"}
def key(m, k): m.cmd(f"sendkey {k} 60"); time.sleep(0.12)
def ppm(m):
    path = "/tmp/mac9-%d.ppm" % __import__("os").getpid(); m.cmd(f"screendump {path}"); time.sleep(0.25)
    d = open(path, "rb").read(); head, n, at = [], 0, 0
    while n < 4:
        end = min(i for i in (d.find(b" ", at), d.find(b"\n", at)) if i >= 0); head.append(d[at:end]); at = end + 1; n += 1
    return int(head[1]), int(head[2]), d[at:]
def nudge(m, dx, dy):
    while dx or dy:
        sx, sy = max(-STEP, min(STEP, dx)), max(-STEP, min(STEP, dy)); m.cmd(f"mouse_move {sx} {sy}"); dx -= sx; dy -= sy; time.sleep(0.012)
def where(a, b, menu=False):   # the pointer's tip: the corner of what differs from the picture with the pointer parked in the corner
    w, h, pa = a; pb = b[2]; row = w * 3; xs, ys = [], []
    for y in range(0 if menu else 24, h):
        if pa[y*row:(y+1)*row] == pb[y*row:(y+1)*row]: continue
        for x in range(w):
            if x < 14 and y < 20: continue   # the parked pointer itself
            if pa[y*row+x*3:y*row+x*3+3] != pb[y*row+x*3:y*row+x*3+3]: xs.append(x); ys.append(y)
    return (min(xs), min(ys)) if xs else None
def move(m, x, y):
    for _ in range(14): m.cmd("mouse_move -100 -100")
    time.sleep(0.2); base = ppm(m); nudge(m, int(x * SCALE), int(y * SCALE))
    for _ in range(8):
        time.sleep(0.15); at = where(base, ppm(m), y < 24)
        if at is None: nudge(m, *((4, 4) if y < 24 else (-10, -10))); continue
        dx, dy = x - at[0], y - at[1]
        if abs(dx) <= 4 and abs(dy) <= 4: return
        nudge(m, int(dx * SCALE) if abs(dx) > 8 else dx, int(dy * SCALE) if abs(dy) > 8 else dy)
    sys.exit(f"pointer is at {at}, not {(x, y)}")
def press(m, n=1):
    for _ in range(n): m.cmd("mouse_button 1"); time.sleep(0.06); m.cmd("mouse_button 0"); time.sleep(0.06)
STEP = 2
SCALE = float(os.environ.get("MOUSE", "2"))   # steps per pixel: 2 for QEMU's USB mouse, less for its ADB one
m = Mon(sys.argv[1])
for step in sys.argv[2:]:
    op, _, a = step.partition(":")
    if op == "key": key(m, a)
    elif op == "type":
        for ch in a: key(m, NAMES.get(ch, f"shift-{ch.lower()}" if ch.isupper() else ch))
    elif op in ("click", "dbl", "move"):
        x, y = map(int, a.split(",")); move(m, x, y); time.sleep(0.15)
        if op != "move": press(m, 2 if op == "dbl" else 1)
    elif op == "by": nudge(m, *(int(int(v) * SCALE) for v in a.split(","))); time.sleep(0.3)
    elif op == "tap": press(m)
    elif op == "wait": time.sleep(float(a))
    elif op == "cmd": print(m.cmd(a).decode(errors="replace"))
    elif op == "shot":
        m.cmd(f"screendump {a}.ppm"); time.sleep(0.4); subprocess.run(["sips", "-s", "format", "png", a + ".ppm", "--out", a], capture_output=True)
