#!/bin/bash
# run.sh gnome|kde|wlroots [LAYOUT=de] [SCALE=1.5] [SIZE=1920x1080] [check.py's arguments...]
# Starts the desktop in a container of its own, runs check.py in it and removes the container. KEEP=1 leaves it up.
# Needs Docker, the images and the build (README.md). Touches nothing of this computer's screen: no display, device or socket
# of the host is given to the container.
set -e
here=$(cd "$(dirname "$0")" && pwd)
desktop=$1 name=updraft-wayland-$1 settings=() ; shift
while [[ $1 == *=* ]]; do settings+=(-e "$1"); shift; done
docker rm -f "$name" > /dev/null 2>&1 || true
docker run -d --name "$name" --init --cpus 4 --memory 6g --shm-size 1g -e DESKTOP="$desktop" "${settings[@]}" \
  -v "$here":/t:ro -v updraft-wayland-build:/build:ro "$name" /t/session.sh > /dev/null
[ -n "$KEEP" ] || trap 'docker rm -f "$name" > /dev/null' EXIT
for _ in $(seq 60); do docker exec "$name" test -f /tmp/session.ready && break; sleep 0.5; done
sleep "${SETTLE:-4}"
docker exec "$name" /t/enter.sh python3 -W ignore /t/check.py "$desktop" "$@"
