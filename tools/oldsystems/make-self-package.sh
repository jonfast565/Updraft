#!/usr/bin/env bash
# Makes the package an old client replaces itself with: a product with "self": true in its config.jsn.
#   tools/oldsystems/make-self-package.sh PLATFORM BUILD VERSION OUT.upkg [PRODUCT]
# BUILD is where that client was built, with cmake -DUPDRAFT_BUILD_VERSION=VERSION: build/win9x, build/win9x/nt, build/macosx/x86_64, build/macos9, build/macos68k, build/riscos.
# Publish it with `updraftctl release create OUT.upkg` as any other package. PRODUCT is "updraft" if not given.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
CTL="${CTL:-$HERE/../../build/mac-debug/apps/updraftctl/updraftctl}"
[ $# -ge 4 ] || { sed -n 2,6p "$0"; exit 2; }
PLATFORM=$1 BUILD=$2 VERSION=$3 OUT=$4 PRODUCT=${5:-updraft}
case $PLATFORM in windows*) [ -f "$BUILD/Updraft.hlp" ] || { echo "make-self-package.sh: no Updraft.hlp in $BUILD: run tools/oldsystems/make-help.sh" >&2; exit 1; };; esac
AT=$(mktemp -d "${TMPDIR:-/tmp}/updraft-self.XXXXXX"); trap 'rm -rf "$AT"' EXIT
mkdir -p "$AT/client"; more=()
case $PLATFORM in
  windows9x-x86) cp "$BUILD/updraft9x.exe" "$BUILD/updraft3.exe" "$BUILD/updrwin3.exe" "$BUILD/updinput.exe" "$BUILD/updkeep.exe" "$BUILD/updkeep3.exe" "$BUILD/Updraft.exe" "$BUILD/Updraft.hlp" "$BUILD/roots.pem" "$AT/client/";;
  windowsnt-x86) cp "$BUILD/updraftnt.exe" "$BUILD/Updraft.exe" "$BUILD/Updraft.hlp" "$BUILD/Updraft.chm" "$BUILD/roots.pem" "$AT/client/";;
  macosx-*) cp -R "$BUILD/updraft-client" "$BUILD/roots.pem" "$BUILD/Updraft Screen.app" "$AT/client/"; more=(-D MACOSX=1)
    if [ -d "$BUILD/Updraft.app" ]; then mkdir "$AT/window"; cp -R "$BUILD/Updraft.app" "$AT/window/"; more+=(-D WINDOW=1); fi;;
  macos9-*) cp "$BUILD/Updraft.bin" "$BUILD/Updraft Keeper.bin" "$BUILD/roots.pem" "$AT/client/";;
  riscos-arm) cp "$BUILD/!Updraft/"* "$AT/client/";;
  *) echo "make-self-package.sh: $PLATFORM is not an old system" >&2; exit 2;;
esac
"$CTL" package "$HERE/self.uds" -p "$PLATFORM" --payload "$AT" -D "VERSION=$VERSION" -D "PRODUCT=$PRODUCT" ${more[@]+"${more[@]}"} -o "$OUT"
