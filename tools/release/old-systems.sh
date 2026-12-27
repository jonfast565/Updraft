#!/usr/bin/env bash
# The clients for old systems (docs/old-systems.md): for each a folder to put on such a computer, as .zip, and the package by which it updates itself.
# Their compilers have to be there; nothing is left out quietly. release.sh runs it, after the Mac's build, whose updraftctl makes the packages.
#   WIN9X_TOOLCHAIN_DIR   tools/win9x/build-toolchain.sh made it; build/windows-toolchain
#   RETRO68               Retro68's toolchain for PowerPC and 68K, with our patch; build/macos9-toolchain/toolchain
source "$(dirname "$0")/common.sh"
: "${VERSION:?run release.sh}" "${COMMIT:?run release.sh}"
W="$WORK/old-systems"; GOT="$W/files"
export WIN9X_TOOLCHAIN_DIR="${WIN9X_TOOLCHAIN_DIR:-$MAIN/build/windows-toolchain}"
RETRO68="${RETRO68:-$MAIN/build/macos9-toolchain/toolchain}"
export CTL="${CTL:-$WORK/mac-arm64/apps/updraftctl/updraftctl}"
JOBS="${JOBS:-$(( $(sysctl -n hw.ncpu) * 5 / 8 ))}"
[ -x "$WIN9X_TOOLCHAIN_DIR/prefix/bin/i686-w64-mingw32-g++" ] || die "no compiler for old Windows: run tools/win9x/build-toolchain.sh"
[ -d "$RETRO68/powerpc-apple-macos/cmake" ] && [ -d "$RETRO68/m68k-apple-macos/cmake" ] || die "no Retro68 for PowerPC and 68K in $RETRO68"
[ "$("$CTL" --version 2>/dev/null | grep -oE '[0-9]+\.[0-9]+\.[0-9]+' | head -1)" = "$VERSION" ] || die "build mac-arm64 first: its updraftctl makes these packages"
rm -rf "$GOT" "$W/folders"; mkdir -p "$GOT" "$W/folders"

make_client() {   # name, source, CMake options...
  local at="$W/$1" from=$2; shift 2
  cmake -S "$SRC/apps/$from" -B "$at" "$@" && cmake --build "$at" -j "$JOBS"
}
package() { "$SRC/tools/oldsystems/make-self-package.sh" "$1" "$2" "$VERSION" "$GOT/updraft-$VERSION-$1.upkg"; }
folder() {   # name of the .zip, then what goes into it
  local name="Updraft-$VERSION-$1" at="$W/folders/Updraft-$VERSION-$1"; shift
  mkdir -p "$at"; cp -Rp "$@" "$at/"; cp "$SRC/installer/licences/THIRD-PARTY.txt" "$at/licences.txt"
  (cd "$W/folders" && COPYFILE_DISABLE=1 zip -qryX "$GOT/$name.zip" "$name")
}

make_client windows updraft9x "-DCMAKE_TOOLCHAIN_FILE=$SRC/cmake/toolchains/windows9x.cmake"
B="$W/windows"
folder windows-3.1-to-me "$B/updraft9x.exe" "$B/updraft3.exe" "$B/updinput.exe" "$B/Updraft.exe" "$B/roots.pem"
folder windows-nt-3.1-to-8.1 "$B/nt/updraftnt.exe" "$B/nt/Updraft.exe" "$B/nt/roots.pem"
package windows9x-x86 "$B"; package windowsnt-x86 "$B/nt"

make_client macos9 updraft-macos9 "-DCMAKE_TOOLCHAIN_FILE=$RETRO68/powerpc-apple-macos/cmake/retroppc.toolchain.cmake"
make_client macos68k updraft-macos9 "-DCMAKE_TOOLCHAIN_FILE=$RETRO68/m68k-apple-macos/cmake/retro68.toolchain.cmake"
folder macos-7-to-9-powerpc "$W/macos9/Updraft.bin" "$W/macos9/Updraft.dsk" "$W/macos9/roots.pem"
folder macos-6-to-8-68k "$W/macos68k/Updraft.bin" "$W/macos68k/Updraft.dsk" "$W/macos68k/roots.pem"
package macos9-ppc "$W/macos9"; package macos9-m68k "$W/macos68k"

"$SRC/apps/updraft-macosx/build.sh"
M="$SRC/build/macosx"
(cd "$M/Updraft for Mac OS X" && folder macosx-intel ./*)
package macosx-x86 "$M/x86_64"
deliver old-systems "$GOT"/*
