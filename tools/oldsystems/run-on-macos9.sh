#!/usr/bin/env bash
# Runs the Mac OS 9 client in an emulated Mac that starts from an install CD, without a window, and brings the results back.
#
#   tools/oldsystems/run-on-macos9.sh CD.toast DISK.img FOLDER [CHECKS]
#
# FOLDER holds config.jsn; it goes beside the client on a copy of DISK.img (a small disk that Mac OS 9's Drive Setup has
# initialised). The client is opened, checks CHECKS times (4) and quits. FOLDER/result then has its files, a picture of the
# window and, if there is one, the file "Proof" from the disk's top. CD and DISK are only read.
# SERVE="80:8445": 10.0.2.100 answers there on port 80 with this Mac's port 8445. The machine reaches nothing else.
# OPEN=1: it reaches this Mac and whatever this Mac reaches, and what it says to everybody arrives at 127.0.0.1.
# STEPS="key:tab shot:tab.png": instead of checking, these steps of mac9.py; pictures go to FOLDER/result. BUILD=macos68k: that client. DEPTH=8: colors, in bits. MAKE=Builds: a folder at the top of the disk. VIA=pmu: a USB mouse and keyboard.
# Needs qemu-system-ppc, build/macos9 and Retro68's hfsutils (HFS=<folder>, or on the PATH).
set -euo pipefail
[ $# -ge 3 ] || { sed -n 2,12p "$0"; exit 2; }
CD=$1 DISK=$2 FOLDER=$(cd "$3" && pwd) CHECKS=${4:-4}
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
export PATH="${HFS:+$HFS:}$PATH"
command -v hformat >/dev/null || { echo "error: hformat is missing; set HFS to Retro68's toolchain/bin" >&2; exit 2; }
WORK=$(mktemp -d "${TMPDIR:-/tmp}/updraft-mac9.XXXXXX"); export HOME="$WORK"   # hfsutils remembers the disk there
PID=
cleanup() { [ -z "$PID" ] || kill -9 "$PID" 2>/dev/null || true; rm -rf "$WORK"; }
trap cleanup EXIT
cp "$DISK" "$WORK/disk.img"
hformat -l Updraft "$WORK/disk.img" 1 >/dev/null
hmkdir :Client
[ -z "${MAKE:-}" ] || hmkdir ":$MAKE"
hcopy -m "$ROOT/build/${BUILD:-macos9}/Updraft.bin" :Client:
hcopy -r "$FOLDER/config.jsn" :Client:config.jsn
humount

FORWARD=
for pair in ${SERVE:-}; do FORWARD+=",guestfwd=tcp:10.0.2.100:${pair%%:*}-cmd:nc 127.0.0.1 ${pair##*:}"; done
qemu-system-ppc -M mac99,via=${VIA:-pmu-adb} -m 512 -display none -drive file="$CD",format=raw,media=cdrom,readonly=on -drive file="$WORK/disk.img",format=raw,media=disk -boot d \
  -prom-env 'auto-boot?=true' -netdev "user,id=n$([ -n "${OPEN:-}" ] || echo ,restrict=on)$FORWARD" -device sungem,netdev=n -monitor unix:"$WORK/mon",server,nowait -serial null -g 1024x768x${DEPTH:-32} >"$WORK/log" 2>&1 & PID=$!
mac() { python3 "$ROOT/tools/oldsystems/mac9.py" "$WORK/mon" "$@"; }
sleep 55
rm -rf "$FOLDER/result"; mkdir -p "$FOLDER/result"
mac key:meta_l-shift-up wait:1 type:Updraft wait:1 key:meta_l-o wait:3 type:Client wait:1 key:meta_l-o wait:3 type:Updraft wait:1 key:meta_l-o wait:25 shot:"$FOLDER/result/opened.png"
if [ -n "${STEPS:-}" ]; then
  steps=(); while IFS= read -r step; do steps+=("${step/#shot:/shot:$FOLDER/result/}"); done <<< "$(tr ' ' '\n' <<< "$STEPS")"
  mac "${steps[@]}"
else
  for ((i = 1; i < CHECKS; ++i)); do mac key:meta_l-k wait:15; done
  mac shot:"$FOLDER/result/checked.png" key:tab wait:1 key:tab wait:1 key:tab wait:2 shot:"$FOLDER/result/agent.png"
fi
mac key:meta_l-q wait:12 shot:"$FOLDER/result/closed.png"
kill -9 "$PID"; wait "$PID" 2>/dev/null || true; PID=
hmount "$WORK/disk.img" >/dev/null
for f in config.jsn state.jsn settings.jsn settings.new; do hcopy -r ":Client:$f" "$FOLDER/result/$f" 2>/dev/null || true; done
hcopy -r :Proof "$FOLDER/result/Proof" 2>/dev/null || true
hls -l :Client; humount
