#!/usr/bin/env bash
# Gets Open Watcom 2, the compiler for the 16-bit part of the client for Windows 3.1 (apps/updraft9x/win16), into build/watcom of the main
# checkout: what the build uses of it, the help compiler (only there for Linux: make-help.sh runs it in Docker), and its licence (Sybase Open Watcom Public License).
#   tools/win9x/get-watcom.sh [ARCHIVE]     with an archive that is there already, nothing is downloaded (155 MB)
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
SHARED="$(cd "$ROOT" && dirname "$(git rev-parse --path-format=absolute --git-common-dir)")"
AT="$SHARED/build/watcom"
URL=https://github.com/open-watcom/open-watcom-v2/releases/download/2026-12-05-Build/ow-snapshot.tar.xz
SHA=04dad87fb4193e697cdfb6ad3a32c92c8ea58ae1e4aa2dddddfedd52b25753d5
FILE="${1:-$SHARED/build/dl/open-watcom-2026-12-05.tar.xz}"
case "$(uname -sm)" in "Darwin arm64") TOOLS=armo64 ;; Darwin*) TOOLS=bino64 ;; "Linux aarch64") TOOLS=arml64 ;; *) TOOLS=binl64 ;; esac
[ -f "$FILE" ] || { mkdir -p "$(dirname "$FILE")"; curl -fsSL --retry 2 -o "$FILE.part" "$URL"; mv "$FILE.part" "$FILE"; }
echo "$SHA  $FILE" | shasum -a 256 -c - >/dev/null || { echo "$FILE does not match its pinned SHA-256" >&2; exit 1; }
mkdir -p "$AT"
tar -xf "$FILE" -C "$AT" "./$TOOLS" ./h ./lib286 ./license.txt ./binl64/whc
echo "Open Watcom is in $AT"
