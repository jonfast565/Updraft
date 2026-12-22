#!/bin/bash
# Inside the session bus: the compositor, PipeWire, and the environment the portal needs when D-Bus starts it.
L=/tmp/logs; mkdir -p $L
SIZE=${SIZE:-1920x1080}; W=${SIZE%x*}; H=${SIZE#*x}
pipewire > $L/pipewire.log 2>&1 &
until [ -S "$XDG_RUNTIME_DIR/pipewire-0" ]; do sleep 0.1; done     # it gives up when PipeWire is not there yet
wireplumber > $L/wireplumber.log 2>&1 &
share() { dbus-update-activation-environment "$@" > /dev/null; }
share XDG_SESSION_TYPE XDG_RUNTIME_DIR LIBGL_ALWAYS_SOFTWARE
case $1 in
wlroots)
  export XDG_CURRENT_DESKTOP=sway WLR_BACKENDS=headless WLR_LIBINPUT_NO_DEVICES=1 WLR_RENDERER=pixman
  mkdir -p ~/.config/xdg-desktop-portal-wlr ~/.config/sway
  # the answer to this portal's question, by its own setting: the first output, without asking
  printf '[screencast]\nchooser_type=none\noutput_name=HEADLESS-1\n' > ~/.config/xdg-desktop-portal-wlr/config
  printf 'output HEADLESS-1 mode %s@60Hz scale %s\ndefault_border none\n' "$SIZE" "${SCALE:-1}" > ~/.config/sway/config
  sway > $L/compositor.log 2>&1 & ;;
gnome)
  export XDG_CURRENT_DESKTOP=GNOME XDG_SESSION_DESKTOP=gnome
  share XDG_CURRENT_DESKTOP
  gsettings set org.gnome.shell welcome-dialog-last-shown-version 999
  gsettings set org.gnome.desktop.interface enable-animations false
  gsettings set org.gnome.desktop.input-sources sources "[('xkb', '${LAYOUT:-us}')]"
  [ -n "$SCALE" ] && gsettings set org.gnome.mutter experimental-features "['scale-monitor-framebuffer']"
  gnome-shell --headless --wayland --no-x11 --unsafe-mode --virtual-monitor "$SIZE" > $L/compositor.log 2>&1 & ;;
kde)
  export XDG_CURRENT_DESKTOP=KDE KDE_FULL_SESSION=true KDE_SESSION_VERSION=6 QT_QPA_PLATFORM=wayland QT_LINUX_ACCESSIBILITY_ALWAYS_ON=1
  export XDG_MENU_PREFIX=plasma-        # else KWin knows no application, nor what its portal may use
  share XDG_CURRENT_DESKTOP KDE_FULL_SESSION KDE_SESSION_VERSION QT_QPA_PLATFORM XDG_MENU_PREFIX QT_LINUX_ACCESSIBILITY_ALWAYS_ON
  mkdir -p ~/.config
  printf '[Layout]\nUse=true\nLayoutList=%s\n' "${LAYOUT:-us}" > ~/.config/kxkbrc
  /usr/libexec/at-spi-bus-launcher --launch-immediately > $L/atspi.log 2>&1 &
  kbuildsycoca6 > $L/sycoca.log 2>&1
  export QT_LOGGING_RULES="kwin_screencast*.debug=true;kwin_eis*.debug=true;xdp-kde*.debug=true"
  read -r W H < <(awk "BEGIN { print int($W / ${SCALE:-1}), int($H / ${SCALE:-1}) }")   # KWin multiplies them by the scale
  kwin_wayland --virtual --width "$W" --height "$H" --scale "${SCALE:-1}" --no-lockscreen --socket wayland-0 > $L/compositor.log 2>&1 & ;;
esac
echo $! > /tmp/compositor.pid
for i in $(seq 100); do
  S=$(cd "$XDG_RUNTIME_DIR" && ls -d wayland-? 2>/dev/null | head -1); [ -n "$S" ] && break; sleep 0.2
done
export WAYLAND_DISPLAY=$S
share WAYLAND_DISPLAY XDG_CURRENT_DESKTOP
[ "$XDPW" = shm ] && /usr/local/libexec/xdpw-shm > $L/xdpw.log 2>&1 &       # before D-Bus would start the packaged one
export -p > /tmp/session.env        # for enter.sh
if [ "$1" = gnome ] && [ -n "$SCALE" ]; then
  until gdctl set --logical-monitor --primary --scale "$SCALE" --monitor Meta-0 > $L/scale.log 2>&1; do sleep 0.5; done
fi
echo ready > /tmp/session.ready
sleep infinity
