#!/usr/bin/env bash
# The installers and packages for Windows, in the build VM (tools/windows-build): windows.sh windows-arm64 | windows-x64. The VM is stopped
# afterwards if it wasn't running before. The one for x64 is made by the VM's compiler for x64; its tests stay out, as Windows on Arm would emulate them.
# The one for x64 also makes the .msi for Windows 2000 to 8.1. Its programs are made here first, by the compiler for old Windows, because WiX is
# only in the VM. The help comes from the build for the Mac. release.sh runs it.
source "$(dirname "$0")/common.sh"
: "${VERSION:?run release.sh}" "${COMMIT:?run release.sh}"
P=$1 ARCH=${1#windows-}
export UPDRAFT_SOURCE="$SRC"
VM="$HERE/../windows-build/vm.sh"
FOLDER="${UPDRAFT_BUILD_VM:-$HOME/VMs/updraft-build-win}"
by="$(cat "$FOLDER/used-by" 2>/dev/null || true)"
if [ -n "$by" ] && kill -0 "$by" 2>/dev/null; then die "another build is using the VM (process $by)"; fi
export UPDRAFT_VM_USER=$$; echo $$ > "$FOLDER/used-by"
started=""
stop_again() { [ -z "$started" ] || "$VM" stop || true; rm -f "$FOLDER/used-by"; }
trap stop_again EXIT
room 25
help="${UPDRAFT_HELP_CHM:-$WORK/mac-arm64/Updraft.chm}"
[ -f "$help" ] || die "no $help: build mac-arm64 first, it makes the help for Windows"
client=""
if [ "$ARCH" = x64 ]; then
  client="$WORK/old-windows"
  export WIN9X_TOOLCHAIN_DIR="${WIN9X_TOOLCHAIN_DIR:-$MAIN/build/windows-toolchain}"
  [ -x "$WIN9X_TOOLCHAIN_DIR/prefix/bin/i686-w64-mingw32-g++" ] || die "no compiler for old Windows: run tools/win9x/build-toolchain.sh"
  cmake -S "$SRC/apps/updraft9x" -B "$client" "-DCMAKE_TOOLCHAIN_FILE=$SRC/cmake/toolchains/windows9x.cmake"
  cmake --build "$client" -j "${JOBS:-$(( $(sysctl -n hw.ncpu) * 5 / 8 ))}"
  HELPBOOK="${HELPBOOK:-$WORK/mac-arm64/apps/updraft-helpbook/updraft-helpbook}" "$SRC/tools/oldsystems/make-help.sh" "$client"
fi
if ! "$VM" ssh "exit 0" 2>/dev/null </dev/null; then started=1; "$VM" start; fi
"$VM" send
at="$(mktemp -d)"; sed 's/$/\r/' "$HERE/windows-release.cmd" > "$at/windows-release.cmd"
COPYFILE_DISABLE=1 tar --no-xattrs -cf - -C "$at" windows-release.cmd | "$VM" ssh 'tar -xf - -C C:\updraft-build'
if [ -n "$client" ]; then
  "$VM" ssh 'rmdir /s /q C:\updraft-build\old-client 2>nul & mkdir C:\updraft-build\old-client' </dev/null
  COPYFILE_DISABLE=1 tar --no-xattrs -cf - -C "$client/nt" updraftnt.exe Updraft.exe Updraft.hlp Updraft.chm roots.pem | "$VM" ssh 'tar -xf - -C C:\updraft-build\old-client'
fi
"$VM" ssh 'rmdir /s /q C:\updraft-build\help 2>nul & mkdir C:\updraft-build\help' </dev/null
COPYFILE_DISABLE=1 tar --no-xattrs -cf - -C "$(dirname "$help")" "$(basename "$help")" | "$VM" ssh 'tar -xf - -C C:\updraft-build\help'
"$VM" ssh 'rmdir /s /q C:\updraft-build\plain 2>nul & mkdir C:\updraft-build\plain' </dev/null
COPYFILE_DISABLE=1 tar --no-xattrs -cf - -C "$SRC/build/win9x" plain-setup.exe | "$VM" ssh 'tar -xf - -C C:\updraft-build\plain'
tests=-; [ -z "${TESTS:-}" ] || [ "$ARCH" != arm64 ] || tests=tests
"$VM" ssh "C:\\updraft-build\\windows-release.cmd $ARCH $VERSION $tests" </dev/null
got="$WORK/$P"; rm -rf "$got"; mkdir -p "$got"
"$VM" ssh "tar -cf - -C C:\\out\\release-$ARCH ." </dev/null | tar -xf - -C "$got"
names=(); for n in Updraft UpdraftFleetServer; do names+=("$got/$n-$VERSION-$P.msi"); done
for n in updraft updraft-fleet updraft-fleet-server; do names+=("$got/$n-$VERSION-$P.upkg"); done
[ -z "$client" ] || names+=("$got/Updraft-$VERSION-windows-2000-to-8.1.msi")
deliver "$P" "${names[@]}" "$got/updraft-agent-$VERSION-$P.zip"
