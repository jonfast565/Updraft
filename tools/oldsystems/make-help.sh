#!/usr/bin/env bash
# The help of the client for old Windows (help/old) in the formats of its viewers: Updraft.hlp for 3.1 to XP, Updraft.chm from Vista on.
#   tools/oldsystems/make-help.sh FOLDER       puts both there, beside the programs, and into FOLDER/nt if there is one: build/win9x
# Needs Free Pascal (chmcmd), Docker and tools/win9x/get-watcom.sh: Open Watcom's help compiler is there for Linux, not for the Mac.
#   HELPBOOK    our own updraft-helpbook, built with the main build where md4c is; build/mac-debug if not given
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
[ $# = 1 ] || { sed -n 2,5p "$0"; exit 2; }
OUT="$(cd "$1" && pwd)"
HELPBOOK="${HELPBOOK:-$ROOT/build/mac-debug/apps/updraft-helpbook/updraft-helpbook}"
MAIN="$(dirname "$(git -C "$ROOT" rev-parse --path-format=absolute --git-common-dir)")"
WHC="$MAIN/build/watcom/binl64/whc"
[ -x "$HELPBOOK" ] || { echo "make-help.sh: no $HELPBOOK; brew install md4c and build it" >&2; exit 1; }
[ -x "$WHC" ] || { echo "make-help.sh: no $WHC; run tools/win9x/get-watcom.sh" >&2; exit 1; }
AT="$(mktemp -d "${TMPDIR:-/tmp}/updraft-help.XXXXXX")"; trap 'rm -rf "$AT"' EXIT

"$HELPBOOK" chm "$ROOT/help/old" "$AT/chm"
(cd "$AT/chm" && chmcmd Updraft.hhp) >"$AT/chm.log" || { cat "$AT/chm.log" >&2; exit 1; }
"$HELPBOOK" winhelp "$ROOT/help/old" "$AT/hlp"
docker run --rm --platform linux/amd64 --network none -v "$WHC:/whc:ro" -v "$AT/hlp:/help" -w /help debian:trixie /whc Updraft.hpj >"$AT/hlp.log" 2>&1 || { cat "$AT/hlp.log" >&2; exit 1; }
# It ends with 0 whatever it found.
if grep -iqE "error|warning|must be|does not" "$AT/hlp.log"; then cat "$AT/hlp.log" >&2; exit 1; fi
for to in "$OUT" "$OUT/nt"; do [ ! -d "$to" ] || cp "$AT/chm/Updraft.chm" "$AT/hlp/Updraft.hlp" "$to/"; done
