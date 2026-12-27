#!/bin/bash
# In the base image: builds Updraft's desk library twice, as it is and with input through the portal's own Notify calls, and the
# harness for each. /src is the source, /build a volume.
set -e
[ -f /build/build.ninja ] || cmake -S /src -B /build -G Ninja -DCMAKE_BUILD_TYPE=Release > /build/configure.log
ninja -C /build updraft_desk | tail -3
# The same source, but taking every portal for one without ConnectToEIS (GNOME before 45, Plasma before 6.1).
# Copied with new dates (-m): ninja must not take an older copy for built.
mkdir -p /tmp/notify && tar -C /src --exclude=./build --exclude=./.git --exclude=./.claude --exclude=./.vm -cf - . | tar -C /tmp/notify -xmf -
sed -i 's/bool eis() const { return remoteVersion >= 2; }/bool eis() const { return false; }/' /tmp/notify/libs/desk/src/linux/PortalFacts.h
grep -q 'eis() const { return false; }' /tmp/notify/libs/desk/src/linux/PortalFacts.h
[ -f /build/notify/build.ninja ] || { mkdir -p /build/notify && cmake -S /tmp/notify -B /build/notify -G Ninja -DCMAKE_BUILD_TYPE=Release > /build/notify/configure.log; }
ninja -C /build/notify updraft_desk | tail -3
compile() {   # build folder, program, more arguments
  local b=$1 out=$2; shift 2
  g++ -std=c++20 -O1 -o "$out" /src/tests/desk/wayland/desk.cpp /src/tests/desk/wayland/Harness.cpp "$@" \
    $(for l in desk base fleet; do echo -I/src/libs/$l/include -I$b/libs/$l/include; done) \
    -L$b/libs/desk -L$b/libs/base -L$b/libs/fleet -lupdraft_desk -lupdraft_fleet -lupdraft_base \
    -Wl,-rpath,$b/libs/desk:$b/libs/base:$b/libs/fleet -Wl,-rpath-link,"$(find $b/libs -name '*.so' -printf '%h:')" -lpthread
}
L=/src/libs/desk/src/linux
compile /build /build/desk-wayland
compile /build/notify /build/notify/desk-wayland
compile /build /build/kwin-input -DKWIN_INPUT -I/src/libs/desk/src $L/Append.cpp $L/Bus.cpp $L/BusMessage.cpp $L/EisInput.cpp $L/Fd.cpp $L/Layout.cpp $L/PortalFacts.cpp $L/PortalStream.cpp \
  $(pkg-config --cflags --libs dbus-1 libei-1.0 xkbcommon)
