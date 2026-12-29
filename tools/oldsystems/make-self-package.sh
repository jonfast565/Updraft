#!/usr/bin/env bash
# Makes the package an old client replaces itself with: a product with "self": true in its config.jsn.
#   tools/oldsystems/make-self-package.sh PLATFORM BUILD VERSION OUT.upkg [PRODUCT]
# BUILD is where that client was built, with cmake -DUPDRAFT_BUILD_VERSION=VERSION: build/win9x, build/win9x/nt, build/macosx/x86_64, build/macos9, build/macos68k.
# Publish it with `updraftctl release create OUT.upkg` as any other package. PRODUCT is "updraft" if not given.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
CTL="${CTL:-$HERE/../../build/mac-debug/apps/updraftctl/updraftctl}"
[ $# -ge 4 ] || { sed -n 2,6p "$0"; exit 2; }
PLATFORM=$1 BUILD=$2 VERSION=$3 OUT=$4 PRODUCT=${5:-updraft}
AT=$(mktemp -d "${TMPDIR:-/tmp}/updraft-self.XXXXXX"); trap 'rm -rf "$AT"' EXIT
mkdir -p "$AT/client"; more=()
case $PLATFORM in
  windows9x-x86) cp "$BUILD/updraft9x.exe" "$BUILD/updraft3.exe" "$BUILD/updrwin3.exe" "$BUILD/updinput.exe" "$BUILD/Updraft.exe" "$BUILD/roots.pem" "$AT/client/";;
  windowsnt-x86) cp "$BUILD/updraftnt.exe" "$BUILD/Updraft.exe" "$BUILD/roots.pem" "$AT/client/";;
  macosx-*) cp "$BUILD/updraft-client" "$BUILD/roots.pem" "$AT/client/"; more=(-D MACOSX=1)
    if [ -d "$BUILD/Updraft.app" ]; then mkdir "$AT/window"; cp -R "$BUILD/Updraft.app" "$AT/window/"; more+=(-D WINDOW=1); fi;;
  macos9-*) cp "$BUILD/Updraft.bin" "$BUILD/roots.pem" "$AT/client/";;
  *) echo "make-self-package.sh: $PLATFORM is not an old system" >&2; exit 2;;
esac
"$CTL" package "$HERE/self.uds" -p "$PLATFORM" --payload "$AT" -D "VERSION=$VERSION" -D "PRODUCT=$PRODUCT" ${more[@]+"${more[@]}"} -o "$OUT"
