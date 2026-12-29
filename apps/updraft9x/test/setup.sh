#!/usr/bin/env bash
# Tries SETUP.EXE on a copy of a real Windows 95 disk image: installs, installs a newer one over it, and uninstalls. Its pages are in
# build/win95-test/<RUN>/result, with what was on the disk and in the registry after each.
#
#   apps/updraft9x/test/setup.sh IMAGE
#
# Needs build/win9x and build/win9x-next, the same with -DUPDRAFT_BUILD_VERSION=99.0.0. BUILD=win31-test RUN=setup31 tries one built with
# -DUPDRAFT_TEST_WIN31=ON (and its next one with NEXT=): it does on Windows 95 what it would do on 3.1.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
IMAGE=${1:?which disk image?}
BUILD="$ROOT/build/${BUILD:-win9x}" NEXT="$ROOT/build/${NEXT:-win9x-next}" RUN=${RUN:-setup}
OUT="$ROOT/build/win95-test/$RUN"
VERSION=$(sed -nE 's/^set\(UPDRAFT_RELEASE ([0-9.]+)\)$/\1/p' "$ROOT/cmake/UpdraftVersion.cmake")
rm -rf "$OUT"; mkdir -p "$OUT"
"$ROOT/tools/oldsystems/make-installer.sh" windows "$BUILD" "$VERSION" "$OUT/SETUP.EXE" >/dev/null
"$ROOT/tools/oldsystems/make-installer.sh" windows "$NEXT" 99.0.0 "$OUT/NEXT.EXE" >/dev/null
head -c $(($(stat -f %z "$OUT/SETUP.EXE" 2>/dev/null || stat -c %s "$OUT/SETUP.EXE") - 1000000)) "$OUT/SETUP.EXE" > "$OUT/HALF.EXE"   # not all of a copy: all of the program, not all of what is in it
cp "$BUILD/drive.exe" "$OUT/DRIVE.EXE"
TO='C:\Progra~1\Updraft'; PLACE='text:303,C:\Progra~1\Updraft'; case $RUN in *31) TO='C:\UPD'; PLACE='text:303,C:\UPD';; esac
state() {   # what is there now
  printf 'dir /s /a C:\\PROGRA~1\\UPDRAFT > FILES%s.TXT\r\ndir /s /a C:\\UPD >> FILES%s.TXT\r\ndir /s C:\\WINDOWS\\STARTM~1 > MENU%s.TXT\r\n' "$1" "$1" "$1"
  printf 'C:\\WINDOWS\\REGEDIT.EXE /E REG%s.TXT HKEY_LOCAL_MACHINE\\Software\\Microsoft\\Windows\\CurrentVersion\r\ncopy C:\\WINDOWS\\WIN.INI WIN%s.TXT\r\ncopy C:\\WINDOWS\\PROGMAN.INI GROUPS%s.TXT\r\n' "$1" "$1" "$1"
  printf 'copy C:\\PROGRA~1\\UPDRAFT\\INSTALL.LOG LOG%s.TXT\r\ncopy C:\\WINDOWS\\TEMP\\INSTALL.LOG GONE%s.TXT\r\n' "$1" "$1"
}
case $RUN in *31) SHELL31='DRIVE.EXE shell PROGMAN.EXE\r\nC:\\WINDOWS\\PROGMAN.EXE\r\nDRIVE.EXE class:Progman wait:5000\r\n';; *) SHELL31=;; esac   # nobody is signed in yet, so there is no other shell
{
  printf "$SHELL31"
  printf 'HALF.EXE\r\nDRIVE.EXE class:UpdraftSetup wait:3000 says:312 says:1 shot:0HALF.BMP close wait:2000 > DRIVE0.TXT\r\n'
  printf 'SETUP.EXE\r\nDRIVE.EXE class:UpdraftSetup wait:4000 shot:1HELLO.BMP press:1 text:303,Updraft says:312 says:1 shot:2WRONG.BMP %s shot:3FOLDER.BMP press:1 shot:4OPTION.BMP press:307 says:310 says:1 shot:5JOIN.BMP press:307 press:1 shot:6READY.BMP > DRIVE1.TXT\r\n' "$PLACE"
  printf 'DRIVE.EXE class:UpdraftSetup press:1 wait:3000 shot:7COPY.BMP wait:7000 shot:7LATER.BMP until:120000,301,Finished says:301 says:302 shot:8DONE.BMP press:319 wait:3000 there:Notepad shot:8LOG.BMP press:1 > DRIVE2.TXT\r\n'
  printf 'DRIVE.EXE wait:9000 shot:9OPEN.BMP > DRIVE3.TXT\r\n'; state 1
  printf 'NEXT.EXE\r\nDRIVE.EXE class:UpdraftSetup wait:4000 says:302 shot:10NEXT.BMP press:1 press:1 shot:11READY.BMP press:1 until:120000,301,Finished says:301 says:302 shot:12DONE.BMP press:313 press:1 > DRIVE4.TXT\r\n'; state 2
  printf 'SETUP.EXE\r\nDRIVE.EXE class:UpdraftSetup wait:4000 says:312 shot:13OLD.BMP close wait:2000 > DRIVE5.TXT\r\n'
  printf '%s\\UNINST.EXE\r\nDRIVE.EXE class:UpdraftSetup wait:4000 shot:14UNINST.BMP press:313 press:1 until:90000,302,gone says:301 says:302 shot:15GONE.BMP press:1 > DRIVE6.TXT\r\n' "$TO"; state 3
} > "$OUT/GO.BAT"
exec "$ROOT/tools/win9x/run-on-windows95.sh" "$IMAGE" "$OUT" 420
