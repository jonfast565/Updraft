#!/usr/bin/env bash
# Runs a test on a copy of a Windows 95 or 98 disk image in DOSBox-X, without a window, and brings the results back.
#
#   tools/win9x/run-on-windows95.sh IMAGE FOLDER [SECONDS]
#
# FOLDER is copied to C:\UPDRAFT and must hold GO.BAT, which runs once Windows is up, before anyone logs on. When it ends, or
# after SECONDS (300), C:\UPDRAFT is copied to FOLDER/result. IMAGE is only read. Needs dosbox-x and mtools.
# QEMU=1 runs it in QEMU (qemu-system-i386) instead, with a picture of the screen in FOLDER/result/screen.png at the end.
# SERVE="80:8445 70:7070", with QEMU=1: 10.0.2.100 answers there on port 80 with this Mac's port 8445, and so on. The machine
# reaches nothing else.
# OPEN=1, with QEMU=1: it reaches this Mac and whatever this Mac reaches, and what it says to everybody arrives at 127.0.0.1.
# KEYS="60:ret 70:ret", with QEMU=1: presses Return after so many seconds, as to sign in.
# SLOWER=2 gives it twice the time, for a computer that has other work to do.
# RTC=2027-01-02T10:00:00, with QEMU=1: the time it shows. Windows 95 misreads the hour from 23:00 to 24:00 there.
# UNTIL=FILE.TXT: it goes on until GO.BAT has written that file, so a test may restart Windows.
# CONF=<dosbox-x configuration> gives the copy the hardware that Windows was set up on; DISK2=<image> becomes drive D:.
set -euo pipefail
[ $# -ge 2 ] || { sed -n 2,17p "$0"; exit 2; }
IMAGE=$1 FOLDER=$(cd "$2" && pwd) LIMIT=$((${3:-300} * ${SLOWER:-1}))
export MTOOLS_SKIP_CHECK=1
[ -f "$FOLDER/GO.BAT" ] || { echo "error: $FOLDER has no GO.BAT" >&2; exit 2; }

WORK=$(mktemp -d "${TMPDIR:-/tmp}/updraft-win95.XXXXXX")
PID=
cleanup() { [ -z "$PID" ] || kill -9 "$PID" 2>/dev/null || true; rm -rf "$WORK"; }
trap cleanup EXIT
cp -c "$IMAGE" "$WORK/c.img" 2>/dev/null || cp "$IMAGE" "$WORK/c.img"

# the first partition's start, from the partition table
START=$(( $(od -An -tu4 -j454 -N4 "$WORK/c.img") * 512 ))
C="$WORK/c.img@@$START"
mmd -i "$C" ::/UPDRAFT
find "$FOLDER" -mindepth 1 -maxdepth 1 ! -name result -exec mcopy -s -Q -i "$C" {} ::/UPDRAFT/ \;
# DOS adds the entry to the registry on the way up, and Windows then starts it as a service. (StartUp would wait for a logon.)
printf '@echo off\r\nc:\r\ncd \\UPDRAFT\r\ncall GO.BAT\r\necho done > C:\\UPDRAFT\\DONE.TXT\r\n' > "$WORK/START.BAT"
printf 'REGEDIT4\r\n\r\n[HKEY_LOCAL_MACHINE\\Software\\Microsoft\\Windows\\CurrentVersion\\RunServices]\r\n"UpdraftTest"="C:\\\\UPDRAFT\\\\START.BAT"\r\n' > "$WORK/START.REG"
{ mtype -i "$C" ::/AUTOEXEC.BAT 2>/dev/null || true; printf '\r\nC:\\WINDOWS\\REGEDIT.EXE C:\\UPDRAFT\\START.REG\r\n'; } > "$WORK/AUTOEXEC.BAT"
mcopy -i "$C" "$WORK/START.BAT" "$WORK/START.REG" ::/UPDRAFT/
mattrib -i "$C" -r -s -h ::/AUTOEXEC.BAT 2>/dev/null || true
mcopy -o -i "$C" "$WORK/AUTOEXEC.BAT" ::/AUTOEXEC.BAT

if [ -n "${QEMU:-}" ]; then
  FORWARD=
  for pair in ${SERVE:-}; do FORWARD+=",guestfwd=tcp:10.0.2.100:${pair%%:*}-cmd:nc 127.0.0.1 ${pair##*:}"; done
  # as UTM sets it up, with a network card that reaches nothing: Windows stops at a warning when the one it knows is gone
  (cd "$WORK" && exec qemu-system-i386 -M pc,acpi=off -cpu pentium -m 64 -vga cirrus -rtc base="${RTC:-localtime}" -device ne2k_isa,netdev=n,iobase=0x300,irq=10 -netdev "user,id=n$([ -n "${OPEN:-}" ] || echo ,restrict=on)$FORWARD" -display none -monitor unix:mon,server,nowait \
    -drive file=c.img,format=raw ${DISK2:+-drive file="$DISK2",format=raw} >"$WORK/dosbox.log" 2>&1) &
else
  {
    if [ -n "${CONF:-}" ]; then awk '/^\[/ { skip = ($0 ~ /^\[(sdl|autoexec)\]/) } !skip' "$CONF"; else printf '[dosbox]\nmachine=svga_s3\nmemsize=64\n'; fi
    printf '\n[sdl]\noutput=surface\nautolock=false\n[autoexec]\nIMGMOUNT C "%s"\n' "$WORK/c.img"
    [ -z "${DISK2:-}" ] || printf 'IMGMOUNT D "%s"\n' "$DISK2"
    printf 'BOOT C:\n'
  } > "$WORK/test.conf"
  (cd "$WORK" && SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy exec dosbox-x -conf "$WORK/test.conf" -nomenu -nogui -fastlaunch >"$WORK/dosbox.log" 2>&1) &
fi
PID=$!

SECONDS=0
if [ -n "${QEMU:-}" ]; then for k in ${KEYS:-}; do (sleep "${k%%:*}"; printf 'sendkey %s\n' "${k##*:}" | nc -U -w 1 "$WORK/mon" >/dev/null || true) & done; fi
until mdir -b -i "$C" "::/UPDRAFT/${UNTIL:-DONE.TXT}" >/dev/null 2>&1; do
  kill -0 "$PID" 2>/dev/null || { echo "error: the emulator stopped" >&2; tail -20 "$WORK/dosbox.log" >&2; PID=; exit 1; }
  [ "$SECONDS" -lt "$LIMIT" ] || { echo "error: no result after $LIMIT s" >&2; break; }
  sleep 2
done
echo "Windows ran for $SECONDS s"
sleep 8   # Windows writes its disk cache late
if [ -n "${QEMU:-}" ]; then
  printf 'screendump %s/screen.ppm\n' "$WORK" | nc -U -w 1 "$WORK/mon" >/dev/null || true
fi
kill -9 "$PID"; wait "$PID" 2>/dev/null || true; PID=   # it asks before it quits with a system running
rm -rf "$FOLDER/result"; mkdir -p "$FOLDER/result"
mcopy -s -n -Q -i "$C" "::/UPDRAFT/*" "$FOLDER/result/"
[ ! -f "$WORK/screen.ppm" ] || sips -s format png "$WORK/screen.ppm" --out "$FOLDER/result/screen.png" >/dev/null
[ -f "$FOLDER/result/DONE.TXT" ] || [ -f "$FOLDER/result/DONE.TXT_" ]
