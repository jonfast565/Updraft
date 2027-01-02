#!/usr/bin/env bash
# The clients for old systems (docs/old-systems.md): for each an installer, its files in a .zip, and the package by which it updates itself.
# Their compilers have to be there; nothing is left out quietly. release.sh runs it, after the Mac's build, whose updraftctl makes the packages.
#   WIN9X_TOOLCHAIN_DIR   tools/win9x/build-toolchain.sh made it; build/windows-toolchain
#   RETRO68               Retro68's toolchain for PowerPC and 68K, with our patch; build/macos9-toolchain/toolchain
#   RISCOS_TOOLCHAIN_DIR  tools/riscos/get-toolchain.sh made it; build/riscos-toolchain
source "$(dirname "$0")/common.sh"
: "${VERSION:?run release.sh}" "${COMMIT:?run release.sh}"
W="$WORK/old-systems"; GOT="$W/files"
export WIN9X_TOOLCHAIN_DIR="${WIN9X_TOOLCHAIN_DIR:-$MAIN/build/windows-toolchain}"
export RISCOS_TOOLCHAIN_DIR="${RISCOS_TOOLCHAIN_DIR:-$MAIN/build/riscos-toolchain}"
RETRO68="${RETRO68:-$MAIN/build/macos9-toolchain/toolchain}"
export CTL="${CTL:-$WORK/mac-arm64/apps/updraftctl/updraftctl}"
export HELPBOOK="${HELPBOOK:-$WORK/mac-arm64/apps/updraft-helpbook/updraft-helpbook}"
JOBS="${JOBS:-$(( $(sysctl -n hw.ncpu) * 5 / 8 ))}"
[ -x "$WIN9X_TOOLCHAIN_DIR/prefix/bin/i686-w64-mingw32-g++" ] || die "no compiler for old Windows: run tools/win9x/build-toolchain.sh"
[ -f "$MAIN/build/watcom/license.txt" ] || die "no compiler for Windows 3.1: run tools/win9x/get-watcom.sh"
[ -d "$RETRO68/powerpc-apple-macos/cmake" ] && [ -d "$RETRO68/m68k-apple-macos/cmake" ] || die "no Retro68 for PowerPC and 68K in $RETRO68"
[ -f "$RISCOS_TOOLCHAIN_DIR/built" ] || die "no compiler for RISC OS: run tools/riscos/get-toolchain.sh"
[ -x "$HELPBOOK" ] || die "no $HELPBOOK: build mac-arm64 first, with md4c"
[ "$("$CTL" --version 2>/dev/null | grep -oE '[0-9]+\.[0-9]+\.[0-9]+' | head -1)" = "$VERSION" ] || die "build mac-arm64 first: its updraftctl makes these packages"
rm -rf "$GOT" "$W/folders"; mkdir -p "$GOT" "$W/folders"

make_client() {   # name, source, CMake options...
  local at="$W/$1" from=$2; shift 2
  cmake -S "$SRC/apps/$from" -B "$at" "$@" && cmake --build "$at" -j "$JOBS"
}
package() { "$SRC/tools/oldsystems/make-self-package.sh" "$1" "$2" "$VERSION" "$GOT/updraft-$VERSION-$1.upkg"; }
installer() { "$SRC/tools/oldsystems/make-installer.sh" "$1" "$2" "$VERSION" "$GOT/$3"; }
folder() {   # name of the .zip, then what goes into it
  local name="Updraft-$VERSION-$1" at="$W/folders/Updraft-$VERSION-$1"; shift
  mkdir -p "$at"; cp -Rp "$@" "$at/"; cp "$SRC/installer/licences/THIRD-PARTY.txt" "$at/licences.txt"
  (cd "$W/folders" && COPYFILE_DISABLE=1 zip -qryX "$GOT/$name.zip" "$name")
}

make_client windows updraft9x "-DCMAKE_TOOLCHAIN_FILE=$SRC/cmake/toolchains/windows9x.cmake"
B="$W/windows"
"$SRC/tools/oldsystems/make-help.sh" "$B"
folder windows-3.1-to-me "$B/updraft9x.exe" "$B/updraft3.exe" "$B/updrwin3.exe" "$B/updinput.exe" "$B/updkeep.exe" "$B/updkeep3.exe" "$B/Updraft.exe" "$B/Updraft.hlp" "$B/roots.pem"
folder windows-nt-3.1-to-8.1 "$B/nt/updraftnt.exe" "$B/nt/Updraft.exe" "$B/nt/Updraft.hlp" "$B/nt/Updraft.chm" "$B/nt/roots.pem"
package windows9x-x86 "$B"; package windowsnt-x86 "$B/nt"
installer windows "$B" "Updraft-Setup-$VERSION-windows-95-to-nt4.exe"
installer windows31 "$B" "Updraft-Setup-$VERSION-windows-3.1.exe"

make_client macos9 updraft-macos9 "-DCMAKE_TOOLCHAIN_FILE=$RETRO68/powerpc-apple-macos/cmake/retroppc.toolchain.cmake"
make_client macos68k updraft-macos9 "-DCMAKE_TOOLCHAIN_FILE=$RETRO68/m68k-apple-macos/cmake/retro68.toolchain.cmake"
folder macos-7-to-9-powerpc "$W/macos9/Updraft.bin" "$W/macos9/Updraft.dsk" "$W/macos9/roots.pem"
folder macos-6-to-8-68k "$W/macos68k/Updraft.bin" "$W/macos68k/Updraft.dsk" "$W/macos68k/roots.pem"
package macos9-ppc "$W/macos9"; package macos9-m68k "$W/macos68k"
installer macos9 "$W/macos9" "Updraft-Installer-$VERSION-macos-7-to-9-powerpc.bin"
installer macos9 "$W/macos68k" "Updraft-Installer-$VERSION-macos-6-to-8-68k.bin"

"$SRC/apps/updraft-macosx/build.sh"
M="$SRC/build/macosx"
(cd "$M/Updraft for Mac OS X" && folder macosx-intel ./*)
package macosx-x86 "$M/x86_64"
"$SRC/apps/updraft-macosx/setup/make-package.sh" "$M/Updraft for Mac OS X" x86_64 "$VERSION" "$GOT/Updraft-$VERSION-macosx-intel.pkg"

JOBS="$JOBS" "$SRC/tools/riscos/build.sh" "$W/riscos"
"$SRC/tools/riscos/make_zip.py" "$GOT/Updraft-$VERSION-riscos-5.zip" "!Updraft=$W/riscos/!Updraft" "licences.txt=$SRC/installer/licences/THIRD-PARTY.txt"
package riscos-arm "$W/riscos"
deliver old-systems "$GOT"/*
