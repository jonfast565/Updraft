#!/usr/bin/env bash
# Makes the installers for old systems from the clients, each of them in it as a package with its check sum (setup.uds, box.py).
#   tools/oldsystems/make-installer.sh windows BUILD VERSION OUT.exe      SETUP.EXE, from apps/updraft9x: build/win9x
#   tools/oldsystems/make-installer.sh windows31 BUILD VERSION OUT.exe    the one for Windows 3.1, a 16-bit program
#   tools/oldsystems/make-installer.sh macos9 BUILD VERSION OUT.bin       Updraft Installer, from apps/updraft-macos9: build/macos9 or build/macos68k
# The client must have been built with cmake -DUPDRAFT_BUILD_VERSION=VERSION.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
CTL="${CTL:-$HERE/../../build/mac-debug/apps/updraftctl/updraftctl}"
[ $# -eq 4 ] || { sed -n 2,6p "$0"; exit 2; }
KIND=$1 BUILD=$2 VERSION=$3 OUT=$4
case $KIND in windows*) [ -f "$BUILD/Updraft.hlp" ] || { echo "make-installer.sh: no Updraft.hlp in $BUILD: run tools/oldsystems/make-help.sh" >&2; exit 1; };; esac
AT=$(mktemp -d "${TMPDIR:-/tmp}/updraft-setup.XXXXXX"); trap 'rm -rf "$AT"' EXIT

package() {   # platform, then its files
  local platform=$1 client="$AT/$1/client" more=(); shift
  mkdir -p "$client"
  cp "$@" "$client/"
  if [ "$KIND" != macos9 ]; then
    cp "$BUILD/setup.exe" "$client/UNINST.EXE"   # without packages it is the uninstaller
    cp "$HERE/../../installer/licences/THIRD-PARTY.txt" "$client/licences.txt"
  else
    tr '\n' '\r' <"$HERE/../../installer/licences/THIRD-PARTY.txt" | iconv -c -f UTF-8 -t MACINTOSH >"$client/licences.txt"
    more=(-D MACOS9=1)
  fi
  "$CTL" package "$HERE/setup.uds" -p "$platform" --payload "$AT/$platform" --compression gzip -D "VERSION=$VERSION" ${more[@]+"${more[@]}"} -o "$AT/$platform.upkg"
}

windows9x() { package windows9x-x86 "$BUILD/updraft9x.exe" "$BUILD/updraft3.exe" "$BUILD/updrwin3.exe" "$BUILD/uninst3.exe" "$BUILD/updinput.exe" "$BUILD/updkeep.exe" "$BUILD/updkeep3.exe" "$BUILD/Updraft.exe" "$BUILD/Updraft.hlp" "$BUILD/roots.pem"; }

windows31() {
  windows9x
  python3 "$HERE/box.py" "$BUILD/setup31.exe" "$VERSION" "$OUT" "windows9x-x86=$AT/windows9x-x86.upkg"
}

windows() {
  windows9x
  package windowsnt-x86 "$BUILD/nt/updraftnt.exe" "$BUILD/nt/Updraft.exe" "$BUILD/nt/Updraft.hlp" "$BUILD/nt/Updraft.chm" "$BUILD/nt/roots.pem"
  python3 "$HERE/box.py" "$BUILD/setup.exe" "$VERSION" "$OUT" "windows9x-x86=$AT/windows9x-x86.upkg" "windowsnt-x86=$AT/windowsnt-x86.upkg"
}

macos9() {
  local platform=macos9-m68k; [ ! -e "$BUILD/Updraft.pef" ] || platform=macos9-ppc
  package "$platform" "$BUILD/Updraft.bin" "$BUILD/Updraft Keeper.bin" "$BUILD/roots.pem"
  python3 "$HERE/mac_box.py" "$BUILD/UpdraftInstaller.bin" "$VERSION" "$OUT" "$platform=$AT/$platform.upkg"
}

case $KIND in
  windows|windows31|macos9) "$KIND";;
  *) sed -n 2,6p "$0"; exit 2;;
esac
