#!/usr/bin/env bash
# What whoever sits there can do alone, on this Mac: its state, asking for help (the request goes to nobody), and ending two applications that
# this script makes and starts itself: one quits when it is asked, the other doesn't and is forced. Pictures: build/macosx-test/self-service.
#
#   apps/updraft-macosx/test/self-service.sh [BUILD]        (default: build/macosx-x86, which runs under Rosetta)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
BUILD=${1:-$ROOT/build/macosx-x86}
OUT="$ROOT/build/macosx-test/self-service"
CTL="${CTL:-$ROOT/build/mac-debug/apps/updraftctl/updraftctl}"
rm -rf "$OUT"; mkdir -p "$OUT/client" "$OUT/updates"
. "$ROOT/tools/oldsystems/test-fleet.sh"; make_fleet "$OUT/fleet"
printf 'exit 0\n' > "$OUT/one.sh"
"$CTL" external add "$OUT/one.sh" --platform macosx-x86 -o "$OUT/one.json" >/dev/null
"$CTL" release create --key "$KEY" --product one --version 1.0.0 --external "$OUT/one.json" --to "dir:$OUT/updates" >/dev/null
"$CTL" policy promote one 1.0.0 --file "$OUT/updates/channels.json" --key "$KEY" >/dev/null
allow "$OUT/updates" one; publish_trust "$OUT/updates"
cp "$BUILD/updraft-client" "$OUT/client/"
printf '{"root_certificate":"%s","source":{"url":"file://%s/updates"},"report":{"url":"http://127.0.0.1:9"},"self_service":{"help":true},"products":[]}\n' "$CERT" "$OUT" > "$OUT/client/config.jsn"
"$OUT/client/updraft-client" check > "$OUT/check.txt" 2>&1 || { cat "$OUT/check.txt"; exit 1; }
"$OUT/client/updraft-client" ask-help slow "since Monday" > "$OUT/help.txt" 2>&1 || { cat "$OUT/help.txt"; exit 1; }

CALM="Updraft Trial Calm" STUBBORN="Updraft Trial Stubborn"
osacompile -s -o "$OUT/$CALM.app" -e 'on idle' -e 'return 5' -e 'end idle'
osacompile -s -o "$OUT/$STUBBORN.app" -e 'on idle' -e 'return 5' -e 'end idle' -e 'on quit' -e 'end quit'
running() { pgrep -f "$OUT/$1.app/Contents/MacOS" || true; }
trap 'for a in "$CALM" "$STUBBORN"; do for p in $(running "$a"); do kill -9 "$p" 2>/dev/null || true; done; done' EXIT
open -gj "$OUT/$CALM.app"; open -gj "$OUT/$STUBBORN.app"; sleep 3
"$BUILD/snap.app/Contents/MacOS/snap" "$OUT/client" "$OUT/last.png" tab:3 "shot:$OUT/1computer.png" tab:4 "find:updraft trial" "shot:$OUT/2programs.png" "program:$CALM" "shot:$OUT/3calm.png" end wait:4 \
  "program:$STUBBORN" end wait:4 "shot:$OUT/4stubborn.png" end wait:4 "shot:$OUT/5gone.png" > "$OUT/steps.txt" || { cat "$OUT/steps.txt"; exit 1; }
cat "$OUT/steps.txt"
for a in "$CALM" "$STUBBORN"; do [ -z "$(running "$a")" ] || { echo "FAILED: $a still runs"; exit 1; }; done
grep -q "end: $STUBBORN, Force..." "$OUT/steps.txt" || { echo "FAILED: it was not asked first"; exit 1; }
grep -q "The computer is slow" "$OUT/client/status.ini" || { echo "FAILED: the request is not shown"; exit 1; }
grep -q "since Monday" "$OUT/client/status.ini" && { echo "FAILED: others can read the note"; exit 1; }
echo "ok: one quit, the other was forced, and help was asked for"
