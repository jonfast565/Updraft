#!/usr/bin/env bash
# The installer for old Macs, a .pkg that does what setup.sh does (docs/old-systems.md): the client, its job and the window.
#   make-package.sh "build/macosx/Updraft for Mac OS X" x86_64|ppc-i386 VERSION OUT.pkg
# A package like this needs Mac OS X 10.5; on 10.4 there is setup.sh.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
[ $# = 4 ] || { sed -n '2,4p' "$0" >&2; exit 2; }
FROM_FOLDER="$1/$2"; VERSION=$3; OUT=$4
case $2 in
  x86_64) SINCE=10.9 BEFORE= ;;
  ppc-i386) SINCE=10.5 BEFORE=10.9 ;;
  *) echo "x86_64 or ppc-i386" >&2; exit 2 ;;
esac
[ -f "$FROM_FOLDER/updraft-client" ] || { echo "build it first: apps/updraft-macosx/build.sh" >&2; exit 1; }
WORK=$(mktemp -d); trap 'rm -rf "$WORK"' EXIT
NEW="$WORK/root/new"   # postinstall puts what is in it into its places
mkdir -p "$NEW" "$WORK/scripts"
install -m 755 "$FROM_FOLDER/updraft-client" "$NEW/"
install -m 644 "$FROM_FOLDER/roots.pem" "$WORK/root/roots.pem"
install -m 644 "$HERE/com.updraft.client.plist" "$NEW/"
install -m 644 "$HERE/../../../installer/licences/THIRD-PARTY.txt" "$WORK/root/licences.txt"
cp -R "$FROM_FOLDER/Updraft.app" "$FROM_FOLDER/Updraft Screen.app" "$NEW/"
chmod -R u=rwX,go=rX "$WORK/root"
sed -e "s/@VERSION@/$VERSION/" -e "s/@FROM@/$SINCE/" -e "s/@BEFORE@/$BEFORE/" "$HERE/package/preinstall" > "$WORK/scripts/preinstall"
cp "$HERE/package/postinstall" "$WORK/scripts/"; chmod 755 "$WORK/scripts/"*
# Only Updraft's own folder is in the package: the installer gives every folder it names the package's owner and rights, and /Applications has to keep its own.
# The window is plain files to it (no bundles listed), or it would look for another copy on the disk and replace that.
echo '<?xml version="1.0"?><!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd"><plist version="1.0"><array/></plist>' > "$WORK/parts.plist"
pkgbuild --quiet --root "$WORK/root" --component-plist "$WORK/parts.plist" --scripts "$WORK/scripts" --identifier com.updraft.legacy.installer \
  --version "$VERSION" --install-location "/Library/Application Support/Updraft" --ownership recommended --compression legacy "$WORK/updraft.pkg"
# Apple's Installer shows the pages: what it says first and last, the picture behind them, and why this Mac can't have it.
cp -R "$HERE/package/pages" "$WORK/pages"
sed -e "s/@VERSION@/$VERSION/" -e "s/@FROM@/$SINCE/" -e "s/@BEFORE@/$BEFORE/" "$HERE/package/distribution.xml" > "$WORK/distribution.xml"
sed -i '' "s/@VERSION@/$VERSION/" "$WORK/pages/"*.html
productbuild --quiet --distribution "$WORK/distribution.xml" --resources "$WORK/pages" --package-path "$WORK" "$OUT"
