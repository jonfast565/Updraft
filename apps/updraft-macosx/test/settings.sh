#!/usr/bin/env bash
# The settings in the window for Mac OS X, on this Mac: every control, a change that is saved, a list with parts, a password that nobody
# sees, the fleet's file. Pictures: build/macosx-test/settings. Without administrator rights: the folder is this person's own.
#
#   apps/updraft-macosx/test/settings.sh [BUILD]        (default: build/macosx)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
BUILD=${1:-$ROOT/build/macosx}
OUT="$ROOT/build/macosx-test/settings"
CTL="${CTL:-$ROOT/build/mac-debug/apps/updraftctl/updraftctl}"
rm -rf "$OUT"; mkdir -p "$OUT/client" "$OUT/updates"
. "$ROOT/tools/oldsystems/test-fleet.sh"; make_fleet "$OUT/fleet"
printf 'exit 0\n' > "$OUT/one.sh"
"$CTL" external add "$OUT/one.sh" --platform macosx-x86 -o "$OUT/one.json" >/dev/null
"$CTL" release create --key "$KEY" --product one --version 1.0.0 --external "$OUT/one.json" --to "dir:$OUT/updates" >/dev/null
"$CTL" policy promote one 1.0.0 --file "$OUT/updates/channels.json" --key "$KEY" >/dev/null
allow "$OUT/updates" one; publish_trust "$OUT/updates"
cp "$BUILD/updraft-client" "$OUT/client/"
printf '{"root_certificate":"%s","source":{"url":"file://%s/updates"},"proxy":"http://kim:hidden-word@127.0.0.1:9","report":{"url":"http://127.0.0.1:9"},"products":[{"name":"one"}]}\n' "$CERT" "$OUT" > "$OUT/client/config.jsn"
"$OUT/client/updraft-client" check > "$OUT/check.txt" 2>&1 || { cat "$OUT/check.txt"; exit 1; }
row() { python3 - "$OUT/rows.txt" "$1" <<'P'
import sys
print([l.rstrip("\n") for l in open(sys.argv[1])].index(sys.argv[2]))
P
}
"$BUILD/snap.app/Contents/MacOS/snap" "$OUT/client" "$OUT/main.png" "settings:$OUT/client" set-names: | sed -n 's/^name: //p' > "$OUT/rows.txt"
S() { "$BUILD/snap.app/Contents/MacOS/snap" "$OUT/client" "$OUT/main.png" "settings:$OUT/client" "$@" | grep -v '^name: ' | tee -a "$OUT/steps.txt"; }
S "set-shot:$OUT/1all.png" "set-row:$(row 'Updates: Install')" set-pick:0 "set-shot:$OUT/2choice.png" "set-row:$(row 'Scripts: Allowed')" set-check:1 "set-shot:$OUT/3check.png" \
  "set-row:$(row 'Where updates come from: Address')" set-type:nonsense "set-shot:$OUT/4wrong.png" "set-type:file://$OUT/updates" set-press:Save "set-shot:$OUT/5saved.png" set-view:1 "set-shot:$OUT/6here.png"
S "set-row:$(row 'Updates: Products')" set-press:Change... "set-shot:$OUT/7list.png" set-press:Add "set-shot:$OUT/8new.png" set-type:two set-press:Done set-press:Done "set-shot:$OUT/9back.png" set-press:Discard \
  "set-row:$(row 'Network: Proxy')" set-press:Change... set-row:4 "set-shot:$OUT/10secret.png" set-press:Cancel
python3 - "$OUT/client" <<'P'
import json, sys
own = json.load(open(sys.argv[1] + "/config.jsn"))
assert own["install_mode"] == "auto" and own["scripts"]["enabled"] is True, own
assert own["proxy"].startswith("http://kim:hidden-word@") and [p["name"] for p in own["products"]] == ["one"], own
P
! grep -q hidden-word "$OUT/client/settings.jsn" "$OUT/client/status.ini" "$OUT/steps.txt" || { echo "FAILED: the password shows"; exit 1; }
echo "ok: changed and saved in the window"
