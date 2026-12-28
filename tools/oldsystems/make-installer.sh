#!/usr/bin/env bash
# Puts the clients for old Windows into their installer, SETUP.EXE, each as a package with its check sum (setup.uds, box.py).
#   tools/oldsystems/make-installer.sh BUILD VERSION OUT.exe
# BUILD is where apps/updraft9x was built, with cmake -DUPDRAFT_BUILD_VERSION=VERSION: build/win9x.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
CTL="${CTL:-$HERE/../../build/mac-debug/apps/updraftctl/updraftctl}"
[ $# -eq 3 ] || { sed -n 2,4p "$0"; exit 2; }
BUILD=$1 VERSION=$2 OUT=$3
AT=$(mktemp -d "${TMPDIR:-/tmp}/updraft-setup.XXXXXX"); trap 'rm -rf "$AT"' EXIT

package() {   # platform, then its files
  local platform=$1; shift
  mkdir -p "$AT/$platform/client"
  cp "$@" "$AT/$platform/client/"
  cp "$BUILD/setup.exe" "$AT/$platform/client/UNINST.EXE"   # without packages it is the uninstaller
  cp "$HERE/../../installer/licences/THIRD-PARTY.txt" "$AT/$platform/client/licences.txt"
  "$CTL" package "$HERE/setup.uds" -p "$platform" --payload "$AT/$platform" --compression gzip -D "VERSION=$VERSION" -o "$AT/$platform.upkg"
}

package windows9x-x86 "$BUILD/updraft9x.exe" "$BUILD/updraft3.exe" "$BUILD/updinput.exe" "$BUILD/Updraft.exe" "$BUILD/roots.pem"
package windowsnt-x86 "$BUILD/nt/updraftnt.exe" "$BUILD/nt/Updraft.exe" "$BUILD/nt/roots.pem"
python3 "$HERE/box.py" "$BUILD/setup.exe" "$VERSION" "$OUT" "windows9x-x86=$AT/windows9x-x86.upkg" "windowsnt-x86=$AT/windowsnt-x86.upkg"
