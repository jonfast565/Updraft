#!/usr/bin/env bash
# Tests updraft-client with updates published by updraftctl: on this Mac with a native build, or with the Intel build under Rosetta.
#
#   apps/updraft-macosx/test/run.sh [CLIENT]        (default: build/macosx-native/updraft-client)
#
# Everything happens in build/macosx-test/PROCESSOR, so both can be tested at once, without administrator rights; what needs
# them (installing a package, setup.sh) is not tested here. Three clients run side by side: one with scripts, one with
# applications in archives and on disk images, and one for the script that never ends. Then updraftfleetd hands the
# first one's updates out over HTTP and gopher.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
CLIENT=${1:-$ROOT/build/macosx-native/updraft-client}
CTL="${CTL:-$ROOT/build/mac-debug/apps/updraftctl/updraftctl}"
OUT="$ROOT/build/macosx-test/$(lipo -archs "$CLIENT" | tr " " -)"
rm -rf "$OUT"; mkdir -p "$OUT/files"
. "$ROOT/tools/oldsystems/test-fleet.sh"; make_fleet "$OUT/fleet"

publish() {   # client product file [external-add options]; scripts are recognised by their names
  local to="$OUT/$1/updates" product=$2 file=$3; shift 3
  "$CTL" external add "$file" --platform macosx-x86 "$@" -o "$OUT/files/$product.json" >/dev/null
  "$CTL" release create --key "$KEY" --product "$product" --version "${VERSION:-1.0.0}" --external "$OUT/files/$product.json" --to "dir:$to" >/dev/null
  "$CTL" policy promote "$product" "${VERSION:-1.0.0}" --file "$to/channels.json" --key "$KEY" >/dev/null
  allow "$to" "$product"
  publish_trust "$to"
}
script() { cat > "$OUT/files/$1"; echo "$OUT/files/$1"; }
settings() {   # client products...
  local at="$OUT/$1/client" names; shift
  mkdir -p "$at"; cp "$CLIENT" "$at/updraft-client"
  names=$(printf '{"name":"%s"},' "$@")
  printf '{"root_certificate":"%s","source":{"url":"%s"},"applications":"%s/Applications","products":[%s{"name":"notallowed"}]}\n' \
    "$CERT" "${URL:-file://$(dirname "$at" | sed 's/ /%20/g')/updates}" "$OUT" "$names" > "$at/config.jsn"
}

publish quick shell "$(script shell.sh <<S
printf '%s|' "\$@" > "$OUT/shell.txt"; pwd >> "$OUT/shell.txt"; env | sort >> "$OUT/shell.txt"
S
)" --arg 'two words' --arg '$HOME'
publish quick code3 "$(script code3.sh <<<'exit 3')" --success-code 3
publish quick code5 "$(script code5.sh <<<'exit 5')"
publish quick killed "$(script killed.sh <<<'kill -9 $$')"
publish quick apple "$(script apple.applescript <<S
on run argv
	do shell script "echo " & quoted form of (item 1 of argv) & " > " & quoted form of "$OUT/apple.txt"
end run
S
)" --arg "it's \"one\" argument"
publish quick appleerror "$(script appleerror.applescript <<<'error "It went wrong" number 5')"
publish quick nonsense "$(script nonsense.applescript <<<'this is not ( a script')"
publish quick tampered "$(script tampered.sh <<<'exit 0')"
publish quick program "$CLIENT" --type custom
publish quick notallowed "$(script notallowed.sh <<<'exit 0')"
printf 'X' | dd of="$OUT/quick/updates/releases/tampered/v1.0.0/tampered.sh" bs=1 seek=2 conv=notrunc 2>/dev/null
settings quick shell code3 code5 killed apple appleerror nonsense tampered program
# the time limit ends what the script started, too
publish slow endless "$(script endless.sh <<S
sleep 1000 & echo \$! > "$OUT/child.pid"
trap '' TERM
while :; do sleep 1; done
S
)" --timeout-min 1
settings slow endless

# applications: SAMPLES/NAME holds what goes into an archive or onto an image
bundle() {   # folder/Name identifier version
  mkdir -p "$1.app/Contents/MacOS"; printf '#!/bin/sh\necho %s\n' "$3" > "$1.app/Contents/MacOS/run"; chmod 755 "$1.app/Contents/MacOS/run"
  printf '<plist version="1.0"><dict><key>CFBundleIdentifier</key><string>%s</string><key>CFBundleExecutable</key><string>run</string><key>CFBundleVersion</key><string>%s</string></dict></plist>\n' "$2" "$3" > "$1.app/Contents/Info.plist"
}
image() { hdiutil create -quiet -fs HFS+ -srcfolder "$SAMPLES/$1" -volname "$1" "$OUT/files/$1.dmg"; }
SAMPLES="$OUT/samples"; mkdir -p "$SAMPLES" "$OUT/Applications"
SIT="python3 $ROOT/tools/oldsystems/mksit.py"
$SIT "$OUT/files/classic.sit" --demo
bundle "$SAMPLES/bundle/Bundle" test.bundle 1 && $SIT "$OUT/files/bundle.sit" "$SAMPLES/bundle/Bundle.app"
bundle "$SAMPLES/folder/Suite 2.0/Suite" test.suite 1 && echo read > "$SAMPLES/folder/Suite 2.0/Read Me" && $SIT "$OUT/files/folder.sit" "$SAMPLES/folder/Suite 2.0"
bundle "$SAMPLES/two/A" test.a 1 && bundle "$SAMPLES/two/B" test.b 1 && $SIT "$OUT/files/two.sit" "$SAMPLES"/two/*.app
bundle "$SAMPLES/image/Image" test.image 1 && ln -s /Applications "$SAMPLES/image/Applications" && echo read > "$SAMPLES/image/Read Me" && chmod -R g+w,u+s "$SAMPLES/image/Image.app/Contents/MacOS" && image image &
bundle "$SAMPLES/other/Other" test.other 1 && image other &
bundle "$OUT/Applications/Other" test.somebody.else 7    # the same name, not the same application
mkdir "$SAMPLES/empty" && echo read > "$SAMPLES/empty/Read Me" && image empty &
mkdir "$SAMPLES/package" && pkgbuild --quiet --root "$SAMPLES/folder" --identifier test.package --version 1 --install-location /tmp/updraft-test-package "$SAMPLES/package/P.pkg" >/dev/null && image package &
wait
head -c 100000 /dev/urandom > "$OUT/files/noimage.dmg"
head -c 3000 "$OUT/files/classic.sit" > "$OUT/files/cutoff.sit"
APPS="classic bundle folder two cutoff image other empty package noimage"
for a in $APPS; do publish apps $a "$(ls "$OUT/files/$a".sit "$OUT/files/$a.dmg" 2>/dev/null)"; done
settings apps $APPS

# an Updraft package: installed, upgraded, and put back when the third version fails
CTL="$CTL" "$ROOT/tools/oldsystems/make-test-package.sh" macosx-x86 "$KEY" "$OUT/package/updates" "$OUT/files/package"
publish_trust "$OUT/package/updates"; allow "$OUT/package/updates" package ""
promote() { "$CTL" policy promote package "$1" --file "$OUT/package/updates/channels.json" --key "$KEY" >/dev/null; }
settings package package
mkdir "$OUT/Packages"; sed -i '' "s|$OUT/Applications|$OUT/Packages|" "$OUT/package/client/config.jsn"
PACKAGE="$OUT/Packages/Updraft Test"
for v in 1 2 3; do
  promote $v.0.0
  "$OUT/package/client/updraft-client" install package > "$OUT/package$v.txt" 2>&1 || true
  { cat "$PACKAGE/settings.ini" "$PACKAGE/proof.txt" "$PACKAGE/program.txt"; (cd "$PACKAGE" && find . | sort); stat -f %Lp "$PACKAGE/proof.sh"; readlink "$PACKAGE/link"; } > "$OUT/packaged$v.txt" 2>&1 || true
done
promote 1.0.0   # the publisher goes back
"$OUT/package/client/updraft-client" install package > "$OUT/package4.txt" 2>&1 || true
cat "$PACKAGE/settings.ini" "$PACKAGE/proof.txt" "$PACKAGE/program.txt" "$PACKAGE/only in one.txt" > "$OUT/packaged4.txt" 2>&1 || true
# removed again, and chosen from the catalogue
portal() { "$OUT/package/client/updraft-client" "$@" 2>&1 || true; }
{ portal remove package; sed -i '' 's|"products":.*|"products":[]}|' "$OUT/package/client/config.jsn"; portal remove package; portal software; } > "$OUT/removed.txt"
ls "$OUT/Packages" > "$OUT/left.txt"
{ portal get package; portal software; } > "$OUT/chosen.txt"

# the client replaces itself; NEXT is a build with -DUPDRAFT_BUILD_VERSION=99.0.0
MINE=$(sed -n 's/^set(UPDRAFT_RELEASE \([0-9.]*\))$/\1/p' "$ROOT/cmake/UpdraftVersion.cmake")
NEXT=${NEXT:-$ROOT/build/macosx-next}
if [ -f "$NEXT/updraft-client" ]; then
  CTL="$CTL" "$ROOT/tools/oldsystems/make-self-package.sh" macosx-x86 "$NEXT" 99.0.0 "$OUT/files/self.upkg" client >/dev/null
  "$CTL" release create "$OUT/files/self.upkg" --key "$KEY" --to "dir:$OUT/self/updates" >/dev/null
  "$CTL" policy promote client 99.0.0 --file "$OUT/self/updates/channels.json" --key "$KEY" >/dev/null
  publish_trust "$OUT/self/updates"
  settings self client
  mkdir "$OUT/Own"; sed -i '' "s|$OUT/Applications|$OUT/Own|; s|{\"name\":\"client\"}|{\"name\":\"client\",\"self\":true}|" "$OUT/self/client/config.jsn"
  "$OUT/self/client/updraft-client" status > "$OUT/self1.txt" 2>&1 || true
  "$OUT/self/client/updraft-client" install client > "$OUT/self2.txt" 2>&1 || true
  "$OUT/self/client/updraft-client" status > "$OUT/self3.txt" 2>&1 || true
fi

# who signed it: with SIGNED="/an/application.app" that a vendor signed, and its TEAM, also a good one
publish vendor unsigned "$OUT/files/image.dmg" --signer-team ABCDE12345
publish vendor package "$OUT/files/package.dmg" --signer-team ABCDE12345
vendor=(unsigned package)
if [ -n "${SIGNED:-}" ]; then
  mkdir "$SAMPLES/signed"; ditto "$SIGNED" "$SAMPLES/signed/$(basename "$SIGNED")"; image signed
  cp -R "$SAMPLES/signed" "$SAMPLES/changed"; echo more >> "$(find "$SAMPLES/changed" -name Info.plist | head -1)"; image changed
  publish vendor signed "$OUT/files/signed.dmg" --signer-team "$TEAM"
  publish vendor stranger "$OUT/files/signed.dmg" --signer-team ABCDE12345
  publish vendor changed "$OUT/files/changed.dmg" --signer-team "$TEAM"
  vendor+=(signed stranger changed)
fi
settings vendor "${vendor[@]}"
mkdir "$OUT/Vendors"; sed -i '' "s|$OUT/Applications|$OUT/Vendors|" "$OUT/vendor/client/config.jsn"
"$OUT/vendor/client/updraft-client" install-all > "$OUT/vendor.txt" 2>&1 || true
rm -rf "$OUT/signer"
if [ -x "$(dirname "$CLIENT")/signer" ]; then python3 "$ROOT/apps/updraft-macosx/test/signer.py" "$(dirname "$CLIENT")/signer" "$OUT/signer" > "$OUT/signer.txt" 2>&1 & fi

# https with an authority only this client's own list knows, so the system refuses and the client's own TLS answers
mkdir -p "$OUT/tls/www"; cp -R "$OUT/quick/updates" "$OUT/tls/www/updates"
openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes -days 30 -subj "/CN=Test authority" -keyout "$OUT/tls/ca.pem" -out "$OUT/tls/ca.crt" 2>/dev/null
openssl req -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes -subj "/CN=localhost" -keyout "$OUT/tls/server.pem" -out "$OUT/tls/server.csr" 2>/dev/null
printf 'subjectAltName=DNS:localhost\nextendedKeyUsage=serverAuth\n' > "$OUT/tls/ext"
openssl x509 -req -in "$OUT/tls/server.csr" -CA "$OUT/tls/ca.crt" -CAkey "$OUT/tls/ca.pem" -CAcreateserial -days 30 -extfile "$OUT/tls/ext" -out "$OUT/tls/server.crt" 2>/dev/null
TLSPORT=$((20000 + $$ % 20000))
(cd "$OUT/tls/www" && exec openssl s_server -accept $TLSPORT -key ../server.pem -cert ../server.crt -WWW -quiet >/dev/null 2>&1) & TLS=$!
trap 'kill $TLS 2>/dev/null || true' EXIT
URL=https://localhost:$TLSPORT/updates settings https code3 tampered
URL=https://localhost:$TLSPORT/updates settings stranger code3
cp "$OUT/tls/ca.crt" "$OUT/https/client/roots.pem"; cp "$(dirname "$CLIENT")/roots.pem" "$OUT/stranger/client/roots.pem"
sleep 1
"$OUT/https/client/updraft-client" install-all > "$OUT/https.txt" 2>&1 || true
"$OUT/stranger/client/updraft-client" check > "$OUT/stranger.txt" 2>&1 || true

(cd / && "$OUT/slow/client/updraft-client" install-all > "$OUT/slow.txt" 2>&1) & SLOW=$!
for _ in $(seq 150); do [ -s "$OUT/child.pid" ] && break; sleep 0.2; done   # Rosetta takes its time with a new program
"$OUT/slow/client/updraft-client" status > "$OUT/busy.txt" 2>&1 && echo 0 > "$OUT/busy.code" || echo $? > "$OUT/busy.code"
"$OUT/quick/client/updraft-client" install-all > "$OUT/quick.txt" 2>&1 || true
"$OUT/apps/client/updraft-client" install-all > "$OUT/apps.txt" 2>&1 || true
# the next versions, over what somebody put into the first ones
echo mine > "$OUT/Applications/Suite 2.0/My settings"
rm -rf "$SAMPLES/image/Image.app"; bundle "$SAMPLES/image/Image" test.image 2; rm "$OUT/files/image.dmg"; image image
bundle "$SAMPLES/folder/Suite 2.0/Suite" test.suite 2; $SIT "$OUT/files/folder.sit" "$SAMPLES/folder/Suite 2.0"
for a in image.dmg folder.sit; do VERSION=2.0.0 publish apps ${a%.*} "$OUT/files/$a"; done
"$OUT/apps/client/updraft-client" install-all > "$OUT/apps2.txt" 2>&1 || true
"$OUT/apps/client/updraft-client" rollback image > "$OUT/back.txt" 2>&1 || true
IMAGE=$("$OUT/Applications/Image.app/Contents/MacOS/run")
"$OUT/apps/client/updraft-client" reinstall classic > "$OUT/again.txt" 2>&1 || true
"$OUT/apps/client/updraft-client" pause > "$OUT/paused.txt" 2>&1 || true
"$OUT/quick/client/updraft-client" skip code5 > "$OUT/skip.txt" 2>&1 || true
wait $SLOW || true

"${FLEET:-$ROOT/build/mac-debug/apps/updraft-fleet-server/updraftfleetd}" --port 0 --updates "$OUT/quick/updates" --updates-port 0 --gopher-port 0 > "$OUT/server.txt" 2>&1 & SERVER=$!
trap 'kill $SERVER $TLS 2>/dev/null || true' EXIT
for _ in $(seq 50); do grep -qs gopher "$OUT/server.txt" && break; sleep 0.1; done
for kind in http gopher; do
  URL=$(sed -n "s|^updates on \\($kind://.*\\)|\\1|p" "$OUT/server.txt" | tail -1 | sed 's/127.0.0.1/localhost/') settings $kind code3 tampered
  "$OUT/$kind/client/updraft-client" install-all > "$OUT/$kind.txt" 2>&1 || true
done
URL=http://127.0.0.1:1/updates settings nobody code3
"$OUT/nobody/client/updraft-client" check > "$OUT/nobody.txt" 2>&1 || true

failed=0
expect() { if grep -qF -- "$2" "$OUT/$1"; then echo "ok    $2"; else echo "FAIL  $1 has no: $2"; failed=1; fi; }
expect shell.txt 'two words|$HOME|'
expect shell.txt 'quick/client/work'
expect shell.txt 'HOME=/var/root'
expect apple.txt "it's \"one\" argument"
for line in 'shell  1.0.0' 'code3  1.0.0' 'code5  - -> 1.0.0  Failed: Ended with code 5' 'killed  - -> 1.0.0  Failed: Stopped by signal 9' 'apple  1.0.0' \
            'appleerror  - -> 1.0.0  Failed: Ended with code 1' 'nonsense  - -> 1.0.0  Failed: Ended with code 1' 'is not the file the publisher approved' \
            'program  - -> 1.0.0  Only packages' 'notallowed  - -> 1.0.0  Not allowed for this computer'; do expect quick.txt "$line"; done
expect slow.txt 'endless  - -> 1.0.0  Failed: Not finished after 1 min'
expect busy.txt 'already running'
expect busy.code 3
for kind in http gopher https; do expect $kind.txt 'code3  1.0.0'; expect $kind.txt 'is not the file the publisher approved'; done
if grep -q 'code3  1.0.0' "$OUT/stranger.txt" || ! grep -qi 'certificate' "$OUT/stranger.txt"; then echo "FAIL  https to a stranger"; cat "$OUT/stranger.txt"; failed=1; else echo "ok    a stranger's certificate is refused"; fi
expect package1.txt 'package  1.0.0'; expect packaged1.txt 'from=install'; expect packaged1.txt './only in one.txt'; expect packaged1.txt '755'; expect packaged1.txt 'proof.sh'
expect package2.txt 'package  2.0.0'; expect packaged2.txt 'from=upgrade 1.0.0'; expect packaged2.txt 'version 2'
if grep -q 'only in one' "$OUT/packaged2.txt"; then echo "FAIL  the old version's file is still there"; failed=1; else echo "ok    the old version's file is gone"; fi
expect package3.txt 'it cannot go on'
cmp -s "$OUT/packaged2.txt" <(sed "s/^3.0.0$/2.0.0/" "$OUT/packaged3.txt") &&   # what a started program writes is its own
  echo "ok    a failed version leaves everything as it was" || { echo "FAIL  the failed version left something"; failed=1; }
expect removed.txt 'settings manage it'; expect removed.txt 'package  1.0.0  available'; expect chosen.txt 'package  1.0.0  installed'
if [ -s "$OUT/left.txt" ]; then echo "FAIL  the removal left something"; cat "$OUT/left.txt"; failed=1; else echo "ok    nothing is left of a removed package"; fi
expect package4.txt 'package  1.0.0'; expect packaged4.txt 'from=downgrade 2.0.0'; expect packaged4.txt 'version 1'
if [ -f "$NEXT/updraft-client" ]; then
  expect self1.txt "client  $MINE"; expect self2.txt 'client  99.0.0  Open Updraft again to finish'; expect self3.txt 'client  99.0.0'
  cmp -s "$NEXT/updraft-client" "$OUT/self/client/updraft-client" && [ -x "$OUT/Own/Updraft.app/Contents/MacOS/Updraft" ] && echo "ok    the new client and window are in place" || { echo "FAIL  the client did not replace itself"; failed=1; }
else
  echo "not tested: a client that replaces itself (build/macosx-next)"
fi
for line in 'unsigned  - -> 1.0.0  Failed: It is not validly signed' 'package  - -> 1.0.0  Failed: It is not validly signed'; do expect vendor.txt "$line"; done
if [ -n "${SIGNED:-}" ]; then
  for line in 'signed  1.0.0' 'stranger  - -> 1.0.0  Failed: It is not signed by team ABCDE12345' 'changed  - -> 1.0.0  Failed: It is not validly signed, or it was changed'; do expect vendor.txt "$line"; done
else
  echo "not tested: a vendor's good signature (SIGNED=, TEAM=)"
fi
if [ -f "$OUT/signer.txt" ]; then
  for _ in $(seq 60); do grep -q 'nobody answers' "$OUT/signer.txt" && break; sleep 1; done
  cat "$OUT/signer.txt"; if grep -q FAIL "$OUT/signer.txt" || ! grep -q 'ok *nobody answers' "$OUT/signer.txt"; then echo "FAIL  who signed a Windows program"; failed=1; fi
fi
expect nobody.txt '127.0.0.1: no connection on port 1'
if kill -0 "$(cat "$OUT/child.pid")" 2>/dev/null; then echo "FAIL  what the endless script started still runs"; failed=1; else echo "ok    nothing of the endless script is left"; fi
if [ "$(wc -l < "$OUT/shell.txt")" -gt 8 ]; then echo "FAIL  the script saw more than its own environment"; cat "$OUT/shell.txt"; failed=1; else echo "ok    a clean environment"; fi
AT="$OUT/Applications"; WORK="$OUT/apps/client/work"
for line in 'classic  1.0.0' 'bundle  1.0.0' 'folder  1.0.0' 'two  - -> 1.0.0  Failed: It holds more than one application' 'cutoff  - -> 1.0.0  Failed: The archive is damaged' \
            'image  1.0.0' 'other  - -> 1.0.0  Failed: Something else called Other.app is in' 'empty  - -> 1.0.0  Failed: It holds no application' \
            'package  - -> 1.0.0  Failed: Ended with code 1' 'noimage  - -> 1.0.0  Failed: The disk image cannot be opened'; do expect apps.txt "$line"; done
for line in 'image  2.0.0' 'folder  2.0.0'; do expect apps2.txt "$line"; done
expect back.txt 'image  1.0.0'
expect again.txt 'classic  1.0.0'
expect skip.txt 'Skipped'
grep -q '^Paused=1' "$OUT/apps/client/status.ini" && echo 'ok    paused' || { echo 'FAIL  not paused'; failed=1; }
check() { if eval "$2"; then echo "ok    $1"; else echo "FAIL  $1"; failed=1; fi; }
check 'the classic application has its type and both forks' '[ "$(xattr -px com.apple.FinderInfo "$AT/Demo" | tr -d " \n" | cut -c1-16)" = 4150504C55705473 ] && [ "$(stat -f %z "$AT/Demo")" = 14036 ] && [ "$(stat -f %z "$AT/Demo/..namedfork/rsrc")" = 428 ]'
check 'programs from archives and images can start' '[ "$("$AT/Bundle.app/Contents/MacOS/run")" = 1 ] && [ "$("$AT/Suite 2.0/Suite.app/Contents/MacOS/run")" = 2 ]'
check 'rolled back to the version before' '[ "$IMAGE" = 1 ]'
check 'nobody else may change them' '[ "$(stat -f %Lp "$AT/Image.app/Contents/MacOS/run")" = 755 ]'
check 'the version before is kept, with what somebody put into it' '[ "$("$WORK/replaced/Image.app/Contents/MacOS/run")" = 2 ] && [ "$(cat "$WORK/replaced/Suite 2.0/My settings")" = mine ]'
check 'the other application is untouched' '[ "$("$AT/Other.app/Contents/MacOS/run")" = 7 ]'
check 'only applications were put there' '[ "$(ls "$AT" | tr "\n" ,)" = "Bundle.app,Demo,Image.app,Other.app,Suite 2.0," ]'
check 'no disk image is left open and nothing unpacked' '! mount | grep -qF "$OUT" && [ ! -e "$WORK/image" ] && [ ! -e "$WORK/unpacked" ]'
exit $failed
