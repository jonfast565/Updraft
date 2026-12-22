"""Answers the desktop's own portal dialog the way a person with assistive technology would: finds its buttons in the
accessibility tree (AT-SPI) and presses them. For the test containers only; Updraft itself never does this."""
import time

import gi

gi.require_version("Atspi", "2.0")
from gi.repository import Atspi  # noqa: E402

PORTALS = ("xdg-desktop-portal-gnome", "xdg-desktop-portal-kde")


def _walk(node, depth=0):
    if node is None or depth > 40:
        return
    yield node
    try:
        for i in range(node.get_child_count()):
            yield from _walk(node.get_child_at_index(i), depth + 1)
    except Exception:
        return


def _is(node, state):
    return node.get_state_set().contains(state)


def nodes():
    """What the portal shows now: (role, name, node)."""
    desk = Atspi.get_desktop(0)
    out = []
    for i in range(desk.get_child_count()):
        app = desk.get_child_at_index(i)
        try:
            if app is None or app.get_name() not in PORTALS:
                continue
            app.clear_cache()
            for n in _walk(app):
                if n is not app and _is(n, Atspi.StateType.SHOWING):
                    out.append((n.get_role_name(), n.get_name(), n))
        except Exception:
            pass
    return out


def shown():
    return any(role in ("button", "push button", "toggle button") for role, _, _ in nodes())


def wait(up=True, seconds=10.0):
    end = time.time() + seconds
    while time.time() < end:
        if shown() == up:
            return True
        time.sleep(0.1)
    return False


def press(names, roles=None):
    for role, name, n in nodes():
        if name.replace("_", "").replace("&", "") in names and (roles is None or role in roles) and n.get_n_actions():
            for i in range(n.get_n_actions()):
                if n.get_action_name(i).lower() in ("click", "press", "toggle", "activate"):
                    return n.do_action(i)
    return False


def tree():
    return "\n".join(f"{role}: {name!r}{' [checked]' if _is(n, Atspi.StateType.CHECKED) else ''} {[n.get_action_name(i) for i in range(n.get_n_actions())][:4]}"
                     for role, name, n in nodes() if name)
