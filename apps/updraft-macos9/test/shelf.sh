#!/usr/bin/env bash
# Opens the software that people can choose on an emulated Mac, which gets it from updraftfleetd: as icons and as a list, searched,
# installed, removed and asked for. The pictures are in build/macos9-test/shelf/result.
#
#   HFS=<Retro68's hfsutils> apps/updraft-macos9/test/shelf.sh CD.toast DISK.img
#
# CD and DISK as in tools/oldsystems/run-on-macos9.sh, and BUILD, DEPTH and STEPS too.
# PRODUCTS='{"name":"one"},{"name":"two"}' has updates as well, to look through with STEPS.
# MORE='"self_service":{"help":true},' adds settings. With VIA=pmu, these STEPS open a program from the Apple menu, end it in the tab Programs and ask for help
# (END is 461,174, with the 68K client 470,204):
#   click:22,10 wait:1 by:90,40 wait:1 tap wait:9 click:560,10 wait:1 by:-60,135 wait:1 tap wait:2 key:tab wait:1 key:tab wait:1 key:tab wait:1 key:tab wait:4
#   key:down wait:1 shot:1listed.png key:meta_l-e wait:2 click:END wait:8 shot:2ended.png click:53,10 wait:1 by:20,150 wait:1 by:270,-8 wait:1 tap wait:2
#   type:since wait:1 shot:3note.png key:ret wait:12 key:left wait:2 shot:4sent.png
set -euo pipefail
[ $# -eq 2 ] || { sed -n 2,13p "$0"; exit 2; }
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
CTL="${CTL:-$ROOT/build/mac-debug/apps/updraftctl/updraftctl}" OUT="$ROOT/build/macos9-test/${RUN:-shelf}"
case ${BUILD:-} in *68k*) PLATFORM=macos9-m68k;; *) PLATFORM=macos9-ppc;; esac
rm -rf "$OUT"; mkdir -p "$OUT/updates"
. "$ROOT/tools/oldsystems/test-fleet.sh"; make_fleet "$OUT/fleet"
for p in one two three four five six seven eight; do
  printf 'set f to open for access file "Updraft:Proof" with write permission\nwrite "%s" to f\nclose access f\n' $p > "$OUT/$p.applescript"
  "$CTL" external add "$OUT/$p.applescript" --platform $PLATFORM --type custom -o "$OUT/$p.json" >/dev/null
  "$CTL" release create --key "$KEY" --product $p --version 1.0.0 --external "$OUT/$p.json" --to "dir:$OUT/updates" >/dev/null
  "$CTL" policy promote $p 1.0.0 --file "$OUT/updates/channels.json" --key "$KEY" >/dev/null
  allow "$OUT/updates" $p
done
stock "$OUT/updates"
publish_trust "$OUT/updates"
printf '{"root_certificate":"%s","source":{"url":"http://10.0.2.100/updates"},"report":{"url":"http://10.0.2.100:8446","requests":true},%s"products":[%s]}\n' "$CERT" "${MORE:-}" "${PRODUCTS:-}" > "$OUT/config.jsn"
"$ROOT/build/mac-debug/apps/updraft-fleet-server/updraftfleetd" --port 0 --updates "$OUT/updates" --updates-port 0 > "$OUT/server.txt" 2>&1 & SERVER=$!
trap 'kill $SERVER 2>/dev/null || true' EXIT
for _ in 1 2 3 4 5 6 7 8 9 10; do grep -qs "updates on http" "$OUT/server.txt" && break; sleep 0.5; done
PORT=$(sed -n 's|^updates on http://127.0.0.1:\([0-9]*\)/.*|\1|p' "$OUT/server.txt" | tail -1)
export STEPS="${STEPS:-key:tab wait:2 shot:1icons.png key:down key:right wait:1 shot:2chosen.png key:ret wait:20 shot:3installed.png key:meta_l-f wait:2 type:north shot:4find.png key:ret wait:2 shot:5found.png key:meta_l-f wait:2 key:backspace key:ret wait:2 type:virus wait:2 shot:6typed.png key:ret wait:2 type:for key:spc type:me shot:7ask.png key:ret wait:15 shot:8asked.png key:meta_l-2 wait:2 shot:9list.png key:down wait:1 key:down wait:1 shot:10chosen.png}"
SERVE="80:$PORT" "$ROOT/tools/oldsystems/run-on-macos9.sh" "$1" "$2" "$OUT"
