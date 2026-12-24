#!/usr/bin/env bash
# Opens the software that people can choose on this Mac with a native build of the client and its window (snap): pictures, both views, search,
# filters, installing, removing and asking. The updates come from a folder; the request goes to nobody. Pictures: build/macosx-test/shelf.
#
#   apps/updraft-macosx/test/shelf.sh [BUILD]        (default: build/macosx-native)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
BUILD=${1:-$ROOT/build/macosx-native}
CTL="${CTL:-$ROOT/build/mac-debug/apps/updraftctl/updraftctl}" OUT="$ROOT/build/macosx-test/shelf"
rm -rf "$OUT"; mkdir -p "$OUT/updates" "$OUT/client"
. "$ROOT/tools/oldsystems/test-fleet.sh"; make_fleet "$OUT/fleet"
for p in one two three four five six seven eight; do
  printf 'echo %s >> "%s/installed.txt"\n' $p "$OUT" > "$OUT/$p.sh"
  "$CTL" external add "$OUT/$p.sh" --platform macosx-x86 -o "$OUT/$p.json" >/dev/null
  "$CTL" release create --key "$KEY" --product $p --version 1.0.0 --external "$OUT/$p.json" --to "dir:$OUT/updates" >/dev/null
  "$CTL" policy promote $p 1.0.0 --file "$OUT/updates/channels.json" --key "$KEY" >/dev/null
  allow "$OUT/updates" $p
done
stock "$OUT/updates"
publish_trust "$OUT/updates"
cp "$BUILD/updraft-client" "$OUT/client/"
printf '{"root_certificate":"%s","source":{"url":"file://%s/updates"},"products":[]}\n' "$CERT" "$OUT" > "$OUT/client/config.jsn"
"$OUT/client/updraft-client" check > "$OUT/check.txt" 2>&1 || { cat "$OUT/check.txt"; exit 1; }
"$BUILD/snap.app/Contents/MacOS/snap" "$OUT/client" "$OUT/last.png" tab:1 "shot:$OUT/1icons.png" key:63235 key:63235 "shot:$OUT/2chosen.png" type:not key:63275 key:63273 \
  press "shot:$OUT/3installed.png" list "shot:$OUT/4list.png" sort:4 "shot:$OUT/5sorted.png" icons filter:1,2 "shot:$OUT/6filtered.png" filter:2,2 all \
  filter:2,3 "seek:north maps" "shot:$OUT/7found.png" "seek:nothing like it" "shot:$OUT/8nothing.png" all type:virus > "$OUT/steps.txt" || { cat "$OUT/steps.txt"; exit 1; }
grep -qx one "$OUT/installed.txt" && [ "$(wc -l < "$OUT/installed.txt")" -eq 1 ] || { echo "FAILED: more than one was installed"; exit 1; }
# the updates and the history, looked through: Return in the field installs nothing
mkdir "$OUT/find"; cp "$BUILD/updraft-client" "$OUT/find/"
printf '{"root_certificate":"%s","source":{"url":"file://%s/updates"},"products":[{"name":"one"},{"name":"two"},{"name":"three"}]}\n' "$CERT" "$OUT" > "$OUT/find/config.jsn"
"$OUT/find/updraft-client" install one > "$OUT/install.txt" 2>&1 || { cat "$OUT/install.txt"; exit 1; }
"$BUILD/snap.app/Contents/MacOS/snap" "$OUT/find" "$OUT/last2.png" "find:tw" "shot:$OUT/9update.png" return "find:zzz" "shot:$OUT/10none.png" "find:" tab:2 "find:one" "shot:$OUT/11history.png" "find:two" >> "$OUT/steps.txt" || { cat "$OUT/steps.txt"; exit 1; }
cat "$OUT/steps.txt"
expect() { grep -qxF "$1" "$OUT/steps.txt" || { echo "FAILED: no line \"$1\""; exit 1; }; }
expect "tab:1: 8 shown, none chosen"
expect "type:not: 8 shown, Notes & Lists"
expect "press: 8 shown, Calculator"
expect "filter:1,2: 1 shown, Calculator"
expect "filter:2,2: 0 shown, none chosen"
expect "seek:north maps: 1 shown, none chosen"
expect "type:virus: 8 shown, Virus Guard"
expect "find:tw: 1 rows, two"
expect "return: 1 rows, two"
expect "find:zzz: 0 rows, "
expect "find:: 3 rows, one"
expect "find:one: 1 rows, one"
expect "find:two: 0 rows, one"
[ "$(wc -l < "$OUT/installed.txt")" -eq 2 ] && echo "ok: nothing was installed but what was asked for"
