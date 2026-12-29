#!/usr/bin/env bash
# Runs a program on a copy of a real Windows 3.1 disk image in QEMU, without a window, and takes pictures of the screen.
#
#   apps/updraft9x/test/on31.sh start IMAGE PROGRAM|FOLDER [FILE]...   Windows starts with PROGRAM; a FOLDER becomes C:\UPDRAFT, and its updrwin3.exe runs
#   apps/updraft9x/test/on31.sh keys NAME [KEY]...                     presses the keys (QEMU's names: ret, alt-f), waits until the screen is still, takes NAME.png
#   apps/updraft9x/test/on31.sh list [FOLDER]                          what is on the disk now
#   apps/updraft9x/test/on31.sh stop
#
# IMAGE is only read. Pictures, the copy and the traces of a client built with -DUPDRAFT_TRACE31=6000 are in OUT (build/win31-test).
# NET=1 leaves the network on that the image has: the machine finds this Mac at 10.0.2.2. WAIT=60 waits that many seconds at most.
# Needs qemu-system-i386 and mtools; pictures become PNG with sips.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
OUT="${OUT:-$ROOT/build/win31-test}"
export MTOOLS_SKIP_CHECK=1
[ $# -ge 1 ] || { sed -n 2,13p "$0"; exit 2; }
DO=$1; shift

disk() { echo "$OUT/c.img@@$(( $(od -An -tu4 -j454 -N4 "$OUT/c.img") * 512 ))"; }   # its first partition
monitor() { kill -0 "$(cat "$OUT/pid")" 2>/dev/null || { echo "error: the machine is off" >&2; exit 1; }; printf '%s\n' "$1" | nc -w 1 -U "$OUT/mon" >/dev/null; }
stop() { [ ! -f "$OUT/pid" ] || kill "$(cat "$OUT/pid")" 2>/dev/null || true; rm -f "$OUT/pid"; }

still() {   # name: the screen, once it has not changed for a while; a cursor that blinks makes two pictures in turn
  local last= before= now= same=0 end=$((SECONDS + ${WAIT:-60}))
  while [ "$same" -lt "${STILL:-4}" ] && [ "$SECONDS" -lt "$end" ]; do
    sleep 0.7; monitor "screendump $OUT/$1.ppm" || true; [ -s "$OUT/$1.ppm" ] || continue; now=$(md5 -q "$OUT/$1.ppm")
    # DOS's text is not Windows yet
    if { [ "$now" = "$last" ] || [ "$now" = "$before" ]; } && [ "$(head -c 14 "$OUT/$1.ppm" | sed -n 2p)" != "720 400" ]; then same=$((same + 1)); else same=0; fi
    [ "$now" = "$last" ] || { before=$last; last=$now; }
  done
  sips -s format png "$OUT/$1.ppm" --out "$OUT/$1.png" >/dev/null; rm "$OUT/$1.ppm"; echo "$OUT/$1.png"
}

start() {   # image program [file]...
  local image=$1 program=$2 runs c network=(-nic none); shift 2
  mkdir -p "$OUT"; stop; sleep 0.3
  cp -c "$image" "$OUT/c.img" 2>/dev/null || cp "$image" "$OUT/c.img"
  c=$(disk)
  if [ -d "$program" ]; then
    mmd -i "$c" ::/UPDRAFT; mcopy -s -o -i "$c" "$program"/* ::/UPDRAFT/; runs='UPDRAFT\UPDRWIN3.EXE'
  else
    mcopy -o -i "$c" "$program" "$@" ::/; runs=$(basename "$program")
  fi
  mtype -i "$c" ::/AUTOEXEC.BAT | tr -d '\r' | RUNS=$runs awk -v net="${NET:-}" '
    !net && tolower($0) ~ /^c:.net/ { next } toupper($0) == "WIN" { $0 = "WIN C:\\" ENVIRON["RUNS"] } { printf "%s\r\n", $0 }' > "$OUT/AUTOEXEC.BAT"
  mattrib -i "$c" -r -s -h ::/AUTOEXEC.BAT; mcopy -o -i "$c" "$OUT/AUTOEXEC.BAT" ::/AUTOEXEC.BAT
  [ -z "${NET:-}" ] || network=(-netdev user,id=n0 -device pcnet,netdev=n0)
  qemu-system-i386 -machine pc,acpi=off -cpu pentium -m 64 -vga cirrus -rtc base="$(date -u +%Y-%m-%dT%H:%M:%S)" -drive "file=$OUT/c.img,format=raw,if=ide" \
    "${network[@]}" -display none -monitor "unix:$OUT/mon,server,nowait" -pidfile "$OUT/pid" -daemonize
  still start
}

keys() {   # name [key]...
  local name=$1 key; shift
  for key in "$@"; do monitor "sendkey $key" || true; sleep 0.15; done
  still "$name"
}

case $DO in
  start) [ $# -ge 2 ] || { sed -n 2,13p "$0"; exit 2; }; start "$@" ;;
  keys) keys "$@" ;;
  list) mdir -i "$(disk)" "::/${1:-}" ;;
  stop) stop ;;
  *) sed -n 2,13p "$0"; exit 2 ;;
esac
