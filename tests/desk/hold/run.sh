#!/bin/bash
# Tries the X11 backend's hold (x11.cpp) in a container of its own: ./run.sh CONTAINER, one with Updraft built in /build, /src mounted, and the
# packages xserver-xorg-core, xserver-xorg-video-dummy and xserver-xorg-input-evdev. It has to be --privileged: the made-up keyboard and mouse are
# devices of its kernel. On a Linux host that is the host's own kernel, so never run it there: only in a virtual machine, as Docker on a Mac is.
set -e
[ "$(uname)" = Darwin ] || [ "$1" = --inside ] || { echo "only where Docker runs in a virtual machine"; exit 2; }
if [ "$1" != --inside ]; then exec docker exec "${1:?container}" bash /src/tests/desk/hold/run.sh --inside; fi
B=/build D=$(mktemp -d)
g++ -std=c++20 -O1 -o $D/x11 /src/tests/desk/hold/x11.cpp -I/src/libs/desk/include -I$B/libs/desk/include -I/src/libs/base/include -I$B/libs/base/include \
  -I/src/libs/fleet/include -I$B/libs/fleet/include -L$B/libs/desk -lupdraft_desk -lX11 -lpthread -Wl,-rpath,$B/libs/desk -Wl,-rpath-link,"$(find $B/libs -name '*.so' -printf '%h:')"
export DISPLAY=:77
timeout 60 $D/x11 $D > $D/out &
TRIAL=$!
until grep -q NODES $D/out; do kill -0 $TRIAL || { cat $D/out; exit 1; }; sleep 0.1; done
read -r _ MOUSE KEYS < <(grep NODES $D/out)
cat > $D/xorg.conf <<C
Section "ServerFlags"
  Option "AutoAddDevices" "false"
EndSection
Section "Device"
  Identifier "none"
  Driver "dummy"
  VideoRam 64000
EndSection
Section "Screen"
  Identifier "s"
  Device "none"
  DefaultDepth 24
  SubSection "Display"
    Depth 24
    Virtual 1280 800
  EndSubSection
EndSection
Section "InputDevice"
  Identifier "Made-up mouse"
  Driver "evdev"
  Option "Device" "$MOUSE"
EndSection
Section "InputDevice"
  Identifier "Made-up keyboard"
  Driver "evdev"
  Option "Device" "$KEYS"
EndSection
Section "ServerLayout"
  Identifier "l"
  Screen "s"
  InputDevice "Made-up mouse" "CorePointer"
  InputDevice "Made-up keyboard" "CoreKeyboard"
EndSection
C
Xorg $DISPLAY -config $D/xorg.conf -logfile $D/xorg.log -noreset -nolisten tcp -novtswitch -sharevts >/dev/null 2>&1 &
XORG=$!
set +e
wait $TRIAL; R=$?
kill $XORG
cat $D/out
[ $R = 0 ] || grep -E '\(EE\)|\(WW\)' $D/xorg.log | tail -8
exit $R
