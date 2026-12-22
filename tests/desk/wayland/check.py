#!/usr/bin/python3 -W ignore
"""Runs in a test container's desktop session: Updraft's Wayland backend (desk.cpp) against the real portal and compositor.

check.py gnome|kde|wlroots [--notify] [--only name,...]. --notify uses the build that has the portal type and point
itself (NotifyKeyboardKeysym and so on), as on desktops without ConnectToEIS."""
import json, os, signal, subprocess, sys, time

import dialog

DESKTOP = sys.argv[1]
NOTIFY = "--notify" in sys.argv
ONLY = sys.argv[sys.argv.index("--only") + 1].split(",") if "--only" in sys.argv else None
LAYOUT, SCALE = os.environ.get("LAYOUT", "us"), float(os.environ.get("SCALE") or 1)
LOG, STATE = "/tmp/probe.log", "/tmp/desk-state"
WIDE, HIGH = map(int, os.environ.get("SIZE", "1920x1080").split("x"))
NO_GPU = DESKTOP == "kde" and not os.path.exists("/dev/dri")
margin = 0
failed = 0


def check(ok, what, detail=""):
    global failed
    failed += not ok
    print(f"{'ok  ' if ok else 'FAIL'} {what}{'  [' + str(detail) + ']' if detail != '' else ''}", flush=True)
    return ok


def note(what, detail):
    print(f"     {what}: {detail}", flush=True)


class Desk:
    """One run of the harness."""

    def __init__(self, program=None):
        self.p = subprocess.Popen([program or ("/build/notify" if NOTIFY else "/build") + "/desk-wayland", STATE], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                  stderr=open("/tmp/logs/harness.log", "a"), text=True)

    def tell(self, line):
        self.p.stdin.write(line + "\n")
        self.p.stdin.flush()

    def answer(self):
        line = self.p.stdout.readline().rstrip("\n")
        return line[:2] == "ok", line[3:]

    def __call__(self, line):
        self.tell(line)
        return self.answer()

    def open(self, scope, how="share", dialog_expected=True):
        """Opens a session and answers the dialog. Returns (ok, reason, whether a dialog came, seconds)."""
        t = time.time()
        self("open " + scope)
        came = dialog.wait(True, 12 if dialog_expected else 2.5) if DESKTOP != "wlroots" else False
        if came:
            time.sleep(0.5)
            answer(scope, how)
        ok, why = self("opened")
        if came:
            dialog.wait(False, 5)
        return ok, why, came, time.time() - t

    def end(self):
        try:
            self("close")
            self.p.stdin.close()
            self.p.wait(10)
        except Exception as e:
            check(False, "the harness ends", e)
            self.p.kill()


def answer(scope, how):
    if how == "share":
        if DESKTOP == "gnome" and scope == "control":
            check(dialog.press({"Allow Remote Interaction"}), "dialog: allow interaction")
        if DESKTOP == "kde" and scope == "view":
            check(dialog.press({"Virtual-0"}, {"check box"}), "dialog: choose the screen")
        time.sleep(0.3)
        check(dialog.press({"Share"}), "dialog: Share")
    elif how == "cancel":
        check(dialog.press({"Cancel"}), "dialog: Cancel")
    elif how == "no-control":
        dialog.press({"Share"})


def events(since=0):
    with open(LOG) as f:
        return [json.loads(line) for line in f.readlines()[since:]]


def mark():
    return len(events())


def started(d, what):
    ok, why = d("start 0 60")
    check(ok, what, why)


def shows(d, what):                # away from the middle, where the pointer may be
    got = d("pixel 0.4 0.4")[1]
    check(colour(got, 192, 96, 48), what, got)


def typed(since):
    return "".join({9: "\t", 13: "\n", 57414: "\n"}.get(e["key"], e["text"]) for e in events(since) if "key" in e and e["type"] in (1, 2))


def near(got, want, by=2):
    return abs(got - want) <= by


def colour(got, r, g, b):          # GNOME's own screenshot is off by 2 as well
    return got[:1].isdigit() and all(near(int(a), w) for a, w in zip(got.split(), (r, g, b)))


def fresh_token():
    try:
        os.remove(STATE + "/desk-portal.json")
    except FileNotFoundError:
        pass


def start_probe():
    if os.path.exists(LOG):
        os.remove(LOG)
    subprocess.Popen(["foot", "--fullscreen", "--override=pad=0x0", "/t/probe.py", LOG], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=open("/tmp/logs/foot.log", "w"))
    for _ in range(50):
        time.sleep(0.2)
        if os.path.exists(LOG) and mark():
            break
    time.sleep(1)
    if DESKTOP == "gnome":          # GNOME starts in its overview
        shell("Main.overview.hide()")
        time.sleep(1)


def shell(js):
    r = subprocess.run(["gdbus", "call", "--session", "-d", "org.gnome.Shell", "-o", "/org/gnome/Shell", "-m", "org.gnome.Shell.Eval", js], capture_output=True, text=True)
    return r.stdout + r.stderr


def portal_says():
    for name in ("ScreenCast", "RemoteDesktop"):
        r = subprocess.run(["gdbus", "call", "--session", "-d", "org.freedesktop.portal.Desktop", "-o", "/org/freedesktop/portal/desktop", "-m",
                            "org.freedesktop.DBus.Properties.GetAll", "org.freedesktop.portal." + name], capture_output=True, text=True)
        note(name, (r.stdout or r.stderr).strip())


# ---- the checks --------------------------------------------------------------------------------------------------------------


def pixels(d, what):
    time.sleep(0.8)
    want = {"middle": (0.4, 0.4, (192, 96, 48)), "top left": (0.01, 0.01, (255, 0, 0)), "top right": (0.99, 0.01, (0, 255, 0)),
            "bottom left": (0.01, 0.985, (0, 0, 255)), "bottom right": (0.99, 0.985, (255, 255, 0))}
    for where, (x, y, rgb) in want.items():
        ok, got = d(f"pixel {x} {y}")
        check(ok and colour(got, *rgb), f"{what}: colour {where}", got)
    ok, got = d("pixel 0.5 0.5")
    check(got.endswith(f" {WIDE} {HIGH}"), f"{what}: the picture is {WIDE}x{HIGH}", got)
    global margin
    margin = 0
    while margin < 40 and not colour(d(f"pixel 0.02 {(margin + 0.5) / HIGH}")[1], 255, 0, 0):
        margin += 1          # a scaled terminal's grid starts lower, and tells positions from there
    got = d("displays")[1].strip()
    check(got == f"{WIDE}x{HIGH}", f"{what}: displays() tells pixels", got)


def view():
    fresh_token()
    d = Desk()
    note("facts", d("facts")[1])
    ok, why, came, _ = d.open("view")
    if not check(ok, "view: open", why):
        return d.end()
    started(d, "view: capture starts")
    pixels(d, "view")
    check(not d("key a 1")[0], "view: input is refused")
    d("save /tmp/view.ppm")
    note("idle: frames, a second, with damage", d("frames 3000")[1])
    open(LOG + ".busy", "w").close()
    time.sleep(1)
    note("moving: frames, a second, with damage", d("frames 5000")[1])
    os.remove(LOG + ".busy")
    d("stop")
    check(d("frames 500")[1].startswith("0 "), "view: no frames after stop")
    started(d, "view: capture starts again")
    time.sleep(0.5)
    shows(d, "view: and shows the screen")
    check(d("ended")[1].startswith("0"), "view: not reported as ended")
    d.end()


def control():
    fresh_token()
    d = Desk()
    ok, why, came, _ = d.open("control")
    if not check(ok, "control: open", why):
        return d.end()
    started(d, "control: capture starts")
    pixels(d, "control")
    use(d)
    d.end()


def use(d):
    # Without a real keyboard and mouse here, GNOME makes the Notify calls' own with the first event, which programs miss.
    if NOTIFY:
        d("move 0 0.1 0.1"), d("key b 1"), d("key b 0")
        time.sleep(0.5)
    # where the pointer goes
    for x, y in ((0.25, 0.5), (0.75, 0.25), (0.5, 0.9), (0.003, 0.003), (0.999, 0.99)):
        n = mark()
        ok, why = d(f"move 0 {x} {y}")
        time.sleep(0.3)
        if NOTIFY and DESKTOP == "gnome" and SCALE != 1 and max(x, y) * SCALE > 1:
            check(not ok, f"pointer at {x}, {y}: the portal refuses it, and says so", why)      # PortalStream::forNotify
            continue
        at = [e for e in events(n) if "mouse" in e][-1:]
        check(ok and at and near(at[0]["x"], x * WIDE, 3) and near(at[0]["y"], y * HIGH - margin, 3), f"pointer at {x}, {y}", (why, at and (at[0]["x"], at[0]["y"]), (x * WIDE, y * HIGH - margin)))
    d("move 0 0.5 0.5")
    time.sleep(0.5)
    got = [d(f"pixel {0.5 + dx / WIDE} {0.5 + dy / HIGH}")[1] for dx in range(1, 12, 2) for dy in range(1, 16, 2)]
    if got[0][:1].isdigit():
        check(any(not colour(g, 192, 96, 48) for g in got), "the pointer is in the picture")
    for name, code in (("left", 0), ("middle", 1), ("right", 2)):
        n = mark()
        d(f"button {name} 1"), d(f"button {name} 0")
        time.sleep(0.3)
        got = [(e["mouse"], e["down"]) for e in events(n) if "mouse" in e and e["mouse"] < 32]
        check(got == [(code, True), (code, False)], f"{name} click", got)
    for what, code in (("scroll 0 3", 65), ("scroll 0 -2", 64), ("scroll 1 0", 67), ("scroll -1 0", 66)):
        n = mark()
        ok, why = d(what)
        time.sleep(0.4)
        got = [e["mouse"] for e in events(n) if "mouse" in e and e["mouse"] >= 64 and e["down"]]
        check(ok and got and set(got) == {code}, f"{what} (64 up, 65 down, 66 left, 67 right)", (why, got))
    typing(d)
    held(d)


def kwin_input():
    """Without a graphics device KWin shares no screen; its input still works (KwinInput.h)."""
    d = Desk("/build/kwin-input")
    d("open control")
    ok, why = d("opened")
    if check(ok, "kwin: input connects", why):
        use(d)
    d.end()
    d = Desk("/build/kwin-input")
    d("open control"), d("opened")
    n = hold(d)
    d.p.kill()
    d.p.wait()
    time.sleep(1)
    check(releases(n) == [B, LSHIFT], "kwin: lets go of the keys of a killed program", releases(n))


def typing(d):
    texts = {"us": "Hello-42 ~/{}@#", "de": "Grüße @{}[]\\|~ yz € µ", "fr": "ça été 42 @{}# à l'eau"}
    n = mark()
    ok, why = d("type " + texts[LAYOUT])
    time.sleep(0.8)
    check(ok and typed(n) == texts[LAYOUT], f"typing on {LAYOUT}", (why, typed(n)))
    n = mark()
    ok, why = d("type one\\ttwo\\n")
    time.sleep(0.5)
    check(ok and typed(n) == "one\ttwo\n", "tab and new line in a text", (why, typed(n)))
    n = mark()
    ok, why = d("type no\u4e2dkey")
    time.sleep(0.5)
    got = typed(n)
    if NOTIFY:                      # the portal does not say so
        check(got.strip("nokey") == "", "a character without a key: left out without a word", (ok, why, got))
    else:
        check(not ok and got == "", "a character without a key: refused, nothing typed", (ok, why, got))
    n = mark()
    d("key a 1"), d("key a 0"), d("key enter 1"), d("key enter 0")
    time.sleep(0.3)
    check(typed(n) == ("q\n" if LAYOUT == "fr" else "a\n"), "keys, by their place on a US keyboard", typed(n))


def releases(n):
    return sorted(e["key"] for e in events(n) if "key" in e and e["type"] == 3)


LSHIFT, B = 57441, 98


def held(d):
    n = mark()
    d("key shift 1"), d("key b 1")
    time.sleep(0.2)
    check(releases(n) == [], "held keys stay down", releases(n))
    d("release")
    time.sleep(0.4)
    check(releases(n) == [B, LSHIFT], "releaseAll lets go of both", releases(n))
    n = mark()
    d("button left 1")
    d("key shift 1"), d("key b 1")
    time.sleep(0.2)
    d("close")
    time.sleep(0.6)
    check(releases(n) == [B, LSHIFT], "close lets go of keys", releases(n))
    got = [(e["mouse"], e["down"]) for e in events(n) if "mouse" in e and e["mouse"] < 64 and not e["mouse"] & 32]
    check(got and not got[-1][1], "close lets go of the button", got)
    check(not d("key b 1")[0], "no input after close")


def hold(d):
    n = mark()
    ok, why = d("key shift 1")
    d("key b 1")
    time.sleep(0.2)
    return n if check(ok, "input before it ends", why) else n


def unseen():
    """A macro plays without a picture ever asked for."""
    fresh_token()
    d = Desk()
    ok, why, _, _ = d.open("control")
    if not check(ok, "without a picture: open", why):
        return d.end()
    d("move 0 0.1 0.1")
    time.sleep(0.5)
    n = mark()
    ok, why = d("move 0 0.25 0.5")
    time.sleep(0.4)
    at = [e for e in events(n) if "mouse" in e][-1:]
    check(ok and at and near(at[0]["x"], WIDE / 4, 10) and near(at[0]["y"], HIGH / 2, 10), "without a picture: pointer at 0.25, 0.5", (why, at and (at[0]["x"], at[0]["y"])))
    d.end()


def killed():
    """Updraft dies with keys down: only the desktop can let go of them."""
    fresh_token()
    d = Desk()
    ok, why, _, _ = d.open("control")
    if not check(ok, "killed: open", why):
        return d.end()
    n = hold(d)
    d.p.kill()
    d.p.wait()
    time.sleep(1)
    check(releases(n) == [B, LSHIFT], "killed: the desktop lets go of the keys", releases(n))


def tokens():
    fresh_token()
    d = Desk()
    for scope in ("view", "control"):
        ok, why, came, took = d.open(scope)
        check(ok and came, f"token, {scope}: the first time asks", (why, came))
        kept = json.load(open(STATE + "/desk-portal.json"))
        check(bool(kept.get(scope)), f"token, {scope}: kept", oct(os.stat(STATE + "/desk-portal.json").st_mode & 0o777))
        d("close")
        ok, why, came, took = d.open(scope, dialog_expected=False)
        check(ok and not came, f"token, {scope}: the second time does not ask", (why, came, f"{took:.1f} s"))
        started(d, f"token, {scope}: capture starts")
        time.sleep(0.5)
        shows(d, f"token, {scope}: shows the screen")
        d("close")
        time.sleep(0.5)
    # a stale token: the desktop asks as if there were none, once
    with open(STATE + "/desk-portal.json", "w") as f:
        json.dump({"view": "b0d5e3a0-0000-4000-8000-000000000000"}, f)
    ok, why, came, _ = d.open("view")
    check(ok and came, "token: a stale one makes it ask", (why, came))
    d("close")
    d.end()


def refused():
    fresh_token()
    d = Desk()
    for scope in ("view", "control"):
        ok, why, came, _ = d.open(scope, "cancel")
        check(not ok and came, f"{scope} denied in the dialog", why)
        time.sleep(0.5)
        check(not dialog.shown(), "and it does not ask again")
    if DESKTOP == "gnome":
        ok, why, came, _ = d.open("control", "no-control")
        check(not ok and came, "control: the person allowed only seeing", why)
    d("open control")
    check(dialog.wait(True, 10), "cancelled here: the dialog is up")
    d("interrupt")
    ok, why = d("opened")
    check(not ok, "cancelled here: open returns", why)
    check(dialog.wait(False, 5), "cancelled here: the dialog goes away")
    ok, why, came, _ = d.open("control")
    check(ok or NO_GPU, "and the next one works", why)
    d.end()


def ends(what, how, desktop_stays=True):
    fresh_token()
    d = Desk()
    ok, why, _, _ = d.open("control")
    if not check(ok, what + ": open", why):
        return d.end()
    d("start 0 60")
    n = hold(d)
    how()
    for _ in range(60):
        time.sleep(0.1)
        count = d("ended")[1]
        if not count.startswith("0"):
            break
    check(not count.startswith("0"), what + ": reported as ended", count)
    time.sleep(0.3)
    d("release")
    time.sleep(0.5)
    if NOTIFY and what == "the portal dies":
        note(what, f"keys let go: {releases(n)}; without the portal nothing can, and GNOME keeps the session")
    elif desktop_stays:
        check(releases(n) == [B, LSHIFT], what + ": the keys are let go", releases(n))
    t = time.time()
    ok, why = d("key a 1")
    check(not ok, what + ": no more input", why)
    d("close")
    check(time.time() - t < 5, what + ": close returns", f"{time.time() - t:.1f} s")
    d.end()


def closed():
    if DESKTOP == "gnome":          # the person presses Stop in GNOME's panel
        ends("stopped in the desktop", lambda: note("shell", shell("Main.panel.statusArea.screenSharing._stopSharing()").strip()))


def kill(name):
    return lambda: subprocess.run(["pkill", "-9", "-f", name])


def portal_dies():
    ends("the desktop's portal dies", kill("libexec/xdg-desktop-portal-" + DESKTOP))
    time.sleep(2)
    ends("the portal dies", kill("/usr/libexec/xdg-desktop-portal$"))
    time.sleep(2)


def compositor_dies():
    ends("the compositor dies", lambda: os.kill(int(open("/tmp/compositor.pid").read()), signal.SIGKILL), desktop_stays=False)


def main():
    portal_says()
    start_probe()
    steps = [view] if DESKTOP == "wlroots" else [refused, kwin_input] if NO_GPU else [view, control, unseen, killed, tokens, refused, closed, portal_dies, compositor_dies]
    for step in steps:
        if ONLY and step.__name__ not in ONLY:
            continue
        print(f"-- {step.__name__}", flush=True)
        step()
    print(f"{failed} failed")
    return min(failed, 100)


sys.exit(main())
