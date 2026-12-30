#!/usr/bin/env bash
# The packages for Macs with Apple silicon: agent (.upkg), window and console (.dmg), and Updraft Setup for people. release.sh runs it.
source "$(dirname "$0")/common.sh"
: "${VERSION:?run release.sh}" "${COMMIT:?run release.sh}"
B="$WORK/mac-arm64"
QT="${UPDRAFT_QT:-$HOME/Qt/6.11.0/macos}"
[ -d "$QT" ] || die "no Qt in $QT; UPDRAFT_QT names another folder"
room 10
command -v chmcmd >/dev/null && [ -f "$(brew --prefix md4c 2>/dev/null)/include/md4c.h" ] || die "the help needs md4c and Free Pascal: brew install md4c fpc"
cd "$SRC"
# With one, macOS knows a new version as the same program and doesn't ask again about the keychain. It is set on the Mac releases are made on.
IDENTITY="${UPDRAFT_CODESIGN_IDENTITY:-$(git config --get updraft.codesign || true)}"
[ -n "$IDENTITY" ] || echo "No certificate (git config updraft.codesign): whoever installs this is asked about the keychain again."
# Homebrew builds its libraries for the first release of this Mac's macOS, so our programs needn't ask for a later one.
cmake --preset mac-release -B "$B" -DUPDRAFT_NEEDS_PLAIN_SETUP=ON "-DCMAKE_OSX_DEPLOYMENT_TARGET=$(sw_vers -productVersion | cut -d. -f1).0" "-DCMAKE_PREFIX_PATH=$QT;/opt/homebrew" "-DUPDRAFT_CODESIGN_IDENTITY=$IDENTITY"
if [ -n "${TESTS:-}" ]; then
  cmake --build "$B"
  QT_QPA_PLATFORM=offscreen ctest --test-dir "$B" -E native -j"$(( $(sysctl -n hw.ncpu) / 2 ))" --output-on-failure
fi
rm -f "$B"/Updraft.chm "$B"/updraft-*.upkg "$B"/updraft-*.dmg "$B"/Updraft-Setup-*
cmake --build "$B" --target updraft_release_packages updraft_help_chm
deliver mac-arm64 "$B/Updraft-Setup-$VERSION-macos-arm64.dmg" "$B/updraft-$VERSION-macos-arm64.upkg" "$B/updraft-window-$VERSION-macos-arm64.dmg" "$B/updraft-fleet-$VERSION-macos-arm64.dmg"
