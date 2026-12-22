#!/bin/bash
# In a test container, as root: a system bus, a stand-in for logind's answer, then DESKTOP (gnome, kde, wlroots) as the user
# "tester" on a session bus of its own. Stays up; check.py is run in it with enter.sh.
mkdir -p /run/dbus /run/user/1000 /tmp/.X11-unix && chmod 1777 /tmp/.X11-unix && chown tester /run/user/1000 && chmod 700 /run/user/1000
dbus-daemon --system --fork
rm -rf /run/systemd/seats /run/systemd/sessions        # there is no logind: GNOME looks for these
printf '#!/bin/sh\necho Active=yes\necho LockedHint=no\n' > /usr/local/bin/loginctl && chmod +x /usr/local/bin/loginctl
export HOME=/home/tester XDG_RUNTIME_DIR=/run/user/1000 XDG_SESSION_TYPE=wayland LIBGL_ALWAYS_SOFTWARE=1 USER=tester LANG=C.UTF-8
unset DISPLAY
cd /home/tester
exec setpriv --reuid tester --regid tester --init-groups --no-new-privs dbus-run-session -- /t/desktop.sh "$DESKTOP"
