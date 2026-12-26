#!/usr/bin/env bash
# The settings in their window on an emulated Mac: looked at, changed, saved, a list with parts, and a password that shows as dots.
# The pictures are in build/macos9-test/settings/result.
#
#   HFS=<Retro68's hfsutils> apps/updraft-macos9/test/settings.sh CD.toast DISK.img
#
# CD and DISK as in tools/oldsystems/run-on-macos9.sh, and BUILD, DEPTH, VIA and STEPS too.
set -euo pipefail
[ $# -eq 2 ] || { sed -n 2,8p "$0"; exit 2; }
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
CTL="${CTL:-$ROOT/build/mac-debug/apps/updraftctl/updraftctl}" OUT="$ROOT/build/macos9-test/${RUN:-settings}"
rm -rf "$OUT"; mkdir -p "$OUT"
. "$ROOT/tools/oldsystems/test-fleet.sh"; make_fleet "$OUT/fleet"
printf '{"root_certificate":"%s","source":{"url":"http://10.0.2.100/updates"},"proxy":"http://kim:hidden-word@10.0.2.100:9","report":{"url":"http://10.0.2.100:8446"},"products":[{"name":"one"}]}\n' "$CERT" > "$OUT/config.jsn"
down() { local n=$1 s=; while [ "$n" -gt 0 ]; do s+="key:down "; n=$((n - 1)); done; printf '%s' "$s"; }
# Products opens with Return's neighbours: Space opens, Tab goes to the line, Return is Done or Save, Escape goes back.
export STEPS="${STEPS:-key:meta_l-semicolon wait:3 shot:1all.png $(down 9)wait:1 shot:2products.png key:spc wait:1 shot:3list.png key:spc wait:1 key:down key:tab type:beta wait:1 shot:4channel.png key:ret wait:1 key:ret wait:1 shot:5changed.png key:esc wait:2 shot:5ask.png key:esc wait:1 $(down 5)wait:1 key:spc wait:1 $(down 4)key:tab type:abc wait:1 shot:6dots.png key:esc wait:1 key:ret wait:25 shot:7saved.png key:esc wait:2 shot:8main.png}"
# Nobody answers at these ports of this Mac, so that the checks end at once.
SERVE="80:1 8446:1 9:1" "$ROOT/tools/oldsystems/run-on-macos9.sh" "$1" "$2" "$OUT"
grep -q beta "$OUT/result/config.jsn" || { echo "FAILED: the channel is not saved"; exit 1; }
grep -q 'kim:hidden-word@' "$OUT/result/config.jsn" || { echo "FAILED: the password is another"; exit 1; }
! grep -q hidden-word "$OUT/result/settings.jsn" || { echo "FAILED: the password shows"; exit 1; }
[ ! -e "$OUT/result/settings.new" ] || { echo "FAILED: the changes were left there"; exit 1; }
echo "ok: changed and saved in the window"
