#!/usr/bin/env bash
# Tests updraft9x.exe on copies of a real Windows 95 or 98 disk image, with updates published by updraftctl.
#
#   apps/updraft9x/test/run.sh IMAGE [VENDOR-INSTALLER.EXE [ARG]...]
#
# Three machines run side by side: one for the quick cases, one for the installer that never ends and the vendor's own, and one
# for the window, which leaves pictures of itself in build/win95-test/run/window/result. With QEMU=1 a fourth one gets its
# updates from updraftfleetd, over HTTP and gopher.
# A machine of its own opens the software that people can choose: its pictures are in build/win95-test/run/shelf/result. ONLY=shelf runs just that one,
# ONLY=find the one that searches the updates and the history,
# and ONLY=window the one for the window.
# With build/win9x-next, a client built with -DUPDRAFT_BUILD_VERSION=99.0.0, one more machine replaces its client and window while
# both run.
# BUILD=win31-test RUN=run31 tries build/win31-test, a client built with -DUPDRAFT_TEST_WIN31=ON, in a folder of its own: it does on
# Windows 95 what it would do on 3.1.
# Needs build/win9x, build/mac-debug (or CTL=<updraftctl>), dosbox-x and mtools; CONF as in run-on-windows95.sh.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
IMAGE=${1:?which disk image?}; shift
CTL="${CTL:-$ROOT/build/mac-debug/apps/updraftctl/updraftctl}"
BUILD="$ROOT/build/${BUILD:-win9x}"
OUT="$ROOT/build/win95-test/${RUN:-run}"
SHORTCUTS=1; case $BUILD in *win31*) SHORTCUTS=;; esac   # 3.1 has none
rm -rf "$OUT"; mkdir -p "$OUT/quick/APP" "$OUT/slow/APP" "$OUT/window/APP" "$OUT/shelf/APP" "$OUT/find/APP" "$OUT/files"
SETUP="$BUILD/testsetup.exe"
. "$ROOT/tools/oldsystems/test-fleet.sh"; make_fleet "$OUT/fleet"

printf '# Good 1.0\n\n- Works **without** a network\n- Starts twice as fast\n- No longer stops when a name has an accent: \xc3\xa9, \xc3\xbc\n- Smaller\n- More languages\n' > "$OUT/files/notes.md"

publish() {   # machine product file [external-add options]
  local to="$OUT/$1/UPDATES" product=$2 file=$3 version=${VERSION:-1.0.0}; shift 3
  "$CTL" external add "$file" --platform windows9x-x86 --type custom "$@" -o "$OUT/files/$product.json" >/dev/null
  "$CTL" release create --key "$KEY" --product "$product" --version "$version" --external "$OUT/files/$product.json" --notes-file "$OUT/files/notes.md" --to "dir:$to" >/dev/null
  "$CTL" policy promote "$product" "$version" --file "$to/channels.json" --key "$KEY" >/dev/null
  allow "$to" "$product"
  publish_trust "$to"
}
script() { printf '%b' "$2" > "$OUT/files/$1"; echo "$OUT/files/$1"; }
PROXY=   # of the network machine: whatever Windows has set there must not count
settings() {   # machine products...; URL and APP for other than the folder on its disk
  local at="$OUT/$1/${APP:-APP}" names; shift
  mkdir -p "$at"
  names=$(printf '{"name":"%s"},' "$@")
  printf '{"root_certificate":"%s",%s"source":{"url":"%s"},"products":[%s{"name":"notallowed"}]}\n' \
    "$CERT" "$PROXY" "${URL:-file:///C:/UPDRAFT/UPDATES}" "$names" > "$at/config.jsn"
  cp "$BUILD/updraft9x.exe" "$at/UPDRAFT9X.EXE"; cp "$BUILD/updraft3.exe" "$at/UPDRAFT3.EXE"; cp "$BUILD/updinput.exe" "$at/UPDINPUT.EXE"
}

for p in one two three four five six seven eight; do publish shelf $p "$SETUP" --arg "/FILE=C:\\UPDRAFT\\$p.TXT" --uninstall-program 'C:\UPDRAFT\TESTEXE.EXE' --uninstall-arg '/FILE=C:\UPDRAFT\REMOVED.TXT'; done
stock "$OUT/shelf/UPDATES"
settings shelf nothing
sed -i '' 's|"products":.*|"report":{"url":"http://10.0.2.100:8446","requests":true},"products":[]}|' "$OUT/shelf/APP/config.jsn"
cp "$BUILD/Updraft.exe" "$OUT/shelf/APP/UPDRAFT.EXE"; cp "$BUILD/drive.exe" "$OUT/shelf/DRIVE.EXE"; cp "$SETUP" "$OUT/shelf/TESTEXE.EXE"
{
  printf 'APP\\UPDRAFT.EXE\r\n'
  # as icons, one chosen; as a list, sorted and searched; nothing found
  printf 'DRIVE.EXE wait:14000 key:39,207 shot:1ICONS.BMP key:39,214 key:39,214 shot:2CHOSEN.BMP press:219 shot:3LIST.BMP menu:131 wait:500 shot:4STATE.BMP text:215,north shot:5FOUND.BMP text:215,zzz shot:6NONE.BMP text:215, > DRIVE1.TXT\r\n'
  # installs the chosen one, removes it again, which asks; asks for the one that needs a yes
  printf 'DRIVE.EXE press:218 menu:127 press:222 wait:9000 shot:7GOT.BMP menu:123 wait:1000 shot:8ASK.BMP yes wait:9000 shot:9GONE.BMP > DRIVE2.TXT\r\ncopy APP\\status.ini STATUS.INI\r\n'
  printf 'DRIVE.EXE text:215,virus key:39,214 menu:122 wait:1000 ask:for_\\"me\\" shot:10NOTE.BMP yes wait:9000 shot:11SENT.BMP > DRIVE3.TXT\r\ncopy APP\\status.ini ASKED.INI\r\ncopy APP\\state.jsn STATE.JSN\r\ncopy APP\\updraft.ini VIEW.INI\r\n'
  # the filters, one more each time; then everything again
  printf 'DRIVE.EXE text:215, pick:224,4 shot:12STATE.BMP pick:224,0 pick:225,3 shot:13BY.BMP pick:223,1 shot:14BOTH.BMP menu:132 wait:500 shot:15ALL.BMP > DRIVE4.TXT\r\n'
} > "$OUT/shelf/GO.BAT"
if [ "${ONLY:-}" = shelf ]; then exec "$ROOT/tools/win9x/run-on-windows95.sh" "$IMAGE" "$OUT/shelf" 240; fi

for p in good bad script; do publish find $p "$SETUP" --arg "/FILE=C:\\UPDRAFT\\$p.TXT"; done
settings find good bad script
cp "$BUILD/Updraft.exe" "$OUT/find/APP/UPDRAFT.EXE"; cp "$BUILD/drive.exe" "$OUT/find/DRIVE.EXE"
{
  # one is found; Enter in the field goes to the list, and neither there nor here it installs anything (LOOKED.JSN); nothing is found; Escape shows all again
  printf 'APP\\UPDRAFT.EXE\r\nDRIVE.EXE wait:9000 menu:124 text:215,bad shot:1FOUND.BMP key:13,215 wait:500 key:13,201 wait:3000 shot:2ENTER.BMP menu:124 text:215,zzz shot:3NONE.BMP key:27,215 shot:4ALL.BMP > DRIVE1.TXT\r\ncopy APP\\state.jsn LOOKED.JSN\r\n'
  # what was found is what "Install Now" installs; the history has it, and has a search of its own; This Computer has none
  printf 'DRIVE.EXE text:215,script press:104 wait:9000 shot:5GOT.BMP key:39,207 key:39,207 text:215,script shot:6HIST.BMP text:215,zzz shot:7NONE.BMP key:39,207 shot:8THIS.BMP menu:124 shot:9SHELF.BMP > DRIVE2.TXT\r\ncopy APP\\state.jsn STATE.JSN\r\n'
} > "$OUT/find/GO.BAT"
if [ "${ONLY:-}" = find ]; then exec "$ROOT/tools/win9x/run-on-windows95.sh" "$IMAGE" "$OUT/find" 180; fi

# What whoever sits there can do alone: ends a program that closes at once, then one with a text that is not saved, which asks and is then
# forced; asks for help, with a server that can't be reached. ONLY=self-service runs just that one.
mkdir -p "$OUT/care/APP"; publish care good "$SETUP"
settings care nothing
sed -i '' 's|"products":.*|"report":{"url":"http://10.0.2.100:8446"},"self_service":{"help":true},"products":[]}|' "$OUT/care/APP/config.jsn"
cp "$BUILD/Updraft.exe" "$OUT/care/APP/UPDRAFT.EXE"; cp "$BUILD/drive.exe" "$OUT/care/DRIVE.EXE"
{
  printf 'C:\\WINDOWS\\CALC.EXE\r\nC:\\WINDOWS\\NOTEPAD.EXE\r\nAPP\\UPDRAFT.EXE\r\n'
  printf 'DRIVE.EXE wait:12000 write:Notepad,unsaved there:SciCalc menu:106 wait:1500 shot:1ALL.BMP text:215,calc key:40,201 shot:2CALC.BMP press:226 shot:3ASK.BMP yes wait:5000 there:SciCalc shot:4GONE.BMP > DRIVE1.TXT\r\n'
  printf 'DRIVE.EXE text:215,notepad key:40,201 press:226 yes wait:4000 there:Notepad shot:5STILL.BMP press:226 shot:6FORCE.BMP yes wait:5000 there:Notepad text:215, wait:1000 shot:7END.BMP > DRIVE2.TXT\r\n'
  printf 'DRIVE.EXE menu:106 wait:1000 shot:8THIS.BMP menu:145 wait:1000 shot:9OTHER.BMP no menu:140 wait:1000 ask:since_Monday shot:10NOTE.BMP yes wait:20000 shot:11SENT.BMP > DRIVE3.TXT\r\n'
  printf 'copy APP\\status.ini STATUS.INI\r\ncopy APP\\state.jsn STATE.JSN\r\n'
} > "$OUT/care/GO.BAT"
if [ "${ONLY:-}" = self-service ]; then exec "$ROOT/tools/win9x/run-on-windows95.sh" "$IMAGE" "$OUT/care" 240; fi

# The settings in their window: every control, a change that is saved, one that can't be, a list with parts, and what is thrown away. ONLY=settings runs just that one.
mkdir -p "$OUT/set/APP"; publish set good "$SETUP"
settings set good
cp "$BUILD/Updraft.exe" "$OUT/set/APP/UPDRAFT.EXE"; cp "$BUILD/drive.exe" "$OUT/set/DRIVE.EXE"
{
  printf 'APP\\UPDRAFT.EXE\r\n'
  # 230 is the view (0 all, 1 changed here, 6 updates), 232 the list, 234 a box to tick, 235 a choice, 238 to 240 the buttons beside it
  printf 'DRIVE.EXE wait:12000 menu:133 wait:1500 dialog shot:1ALL.BMP pick:230,6 pick:235,0 shot:2CHOICE.BMP pick:230,0 key:35,232 key:38,232 key:38,232 press:234 shot:3TICKED.BMP press:1 wait:15000 shot:4SAVED.BMP > DRIVE1.TXT\r\n'
  printf 'copy APP\\config.jsn CONFIG.TXT\r\ncopy APP\\settings.jsn SHOWN.TXT\r\n'
  printf 'DRIVE.EXE dialog pick:230,1 shot:5HERE.BMP pick:230,6 key:35,232 key:38,232 press:238 shot:6OPEN.BMP press:239 shot:7NEW.BMP text:236,word shot:8TYPED.BMP press:1 shot:9LIST.BMP press:1 shot:10BACK.BMP press:2 wait:800 shot:11ASK.BMP yes wait:5000 shot:12MAIN.BMP dialog > DRIVE2.TXT\r\ncopy APP\\config.jsn AFTER.TXT\r\n'
} > "$OUT/set/GO.BAT"
expect() {   # machine file text
  if grep -qF -- "$3" "$OUT/$1/result/$2"* 2>/dev/null; then echo "ok    $3"; else echo "FAIL  $1/$2 has no: $3"; failed=1; fi
}
set_ok() {   # 'no dialog': after the answer the settings are closed
  expect set DRIVE2.TXT 'no dialog'; expect set CONFIG.TXT '"install_mode": "auto"'; expect set CONFIG.TXT '"enabled": true'
  expect set SHOWN.TXT '"path":"install_mode"'; expect set CONFIG.TXT 'notallowed'
  if cmp -s "$OUT/set/result/CONFIG.TXT" "$OUT/set/result/AFTER.TXT"; then echo "ok    what was thrown away is not saved"; else echo "FAIL  the discarded product was saved"; failed=1; fi
}
if [ "${ONLY:-}" = settings ]; then failed=0; "$ROOT/tools/win9x/run-on-windows95.sh" "$IMAGE" "$OUT/set" 240 || failed=1; set_ok; exit $failed; fi

publish quick good "$SETUP" --arg '/FILE=C:\UPDRAFT\GOOD ONE.TXT' --arg 'say "hi"'
cp "$OUT/quick/UPDATES/channels.json" "$OUT/files/older.json"; cp "$OUT/quick/UPDATES/channels.json.sig" "$OUT/files/older.json.sig"
publish quick restart "$SETUP" --arg /CODE=3010 --reboot-code 3010
publish quick bad "$SETUP" --arg /CODE=5
cp "$SETUP" "$OUT/files/TESTSETUP.EXE"
publish quick script "$(script SCRIPT.BAT '@echo off\r\necho %1 %2 > C:\\UPDRAFT\\SCRIPT.TXT\r\n')" --arg one --arg two
publish quick code3 "$(script CODE3.BAT '@echo off\r\nC:\\UPDRAFT\\TESTEXE.EXE /CODE=3\r\n')" --success-code 3
publish quick badscript "$(script BAD.BAT '@echo off\r\nC:\\UPDRAFT\\TESTEXE.EXE /CODE=199\r\n')"
publish quick exits "$(script EXITS.BAT '@echo off\r\nexit\r\n')"
publish quick halfway "$(script HALFWAY.BAT '@echo off\r\ncopy C:\\UPDRAFT\\APP\\state.jsn C:\\UPDRAFT\\HALF.JSN\r\nC:\\UPDRAFT\\APP\\UPDRAFT9X.EXE status > C:\\UPDRAFT\\BUSY.TXT\r\n')"
publish quick tampered "$SETUP"
publish quick notallowed "$SETUP"
publish quick ill "$SETUP"
publish quick back "$SETUP"
mkdir "$OUT/quick/NOW" "$OUT/quick/NEWER"; cp "$OUT"/quick/UPDATES/channels.json* "$OUT/quick/NOW"
VERSION=2.0.0 publish quick back "$SETUP" --uninstall-program 'C:\UPDRAFT\TESTEXE.EXE' --uninstall-arg '/FILE=C:\UPDRAFT\REMOVED.TXT'
cp "$OUT"/quick/UPDATES/channels.json* "$OUT/quick/NEWER"; cp "$OUT"/quick/NOW/channels.json* "$OUT/quick/UPDATES"
settings quick good restart bad script code3 badscript exits halfway tampered ill back
sed -i '' 's|{"name":"ill"}|{"name":"ill","health_check":["C:\\\\UPDRAFT\\\\TESTEXE.EXE","/CODE=4"]}|' "$OUT/quick/APP/config.jsn"
cp "$SETUP" "$OUT/quick/TESTEXE.EXE"
printf 'X' | dd of="$OUT/quick/UPDATES/releases/tampered/v1.0.0/$(basename "$SETUP")" bs=1 seek=500 conv=notrunc 2>/dev/null
mkdir "$OUT/quick/OLDER"; cp "$OUT/files/older.json" "$OUT/quick/OLDER/channels.json"; cp "$OUT/files/older.json.sig" "$OUT/quick/OLDER/channels.json.sig"
{
  printf 'cd APP\r\nUPDRAFT9X.EXE check > ..\\CHECK.TXT\r\n'
  for p in good restart bad script code3 badscript exits halfway tampered notallowed ill back; do printf 'UPDRAFT9X.EXE install %s > ..\\I_%s.TXT\r\n' $p "$(echo "$p" | cut -c1-6)"; done
  printf 'UPDRAFT9X.EXE status > ..\\STATUS.TXT\r\ncopy status.ini ..\\STATUS.INI\r\ncopy state.jsn ..\\STATE.JSN\r\n'
  printf 'copy ..\\NEWER\\*.* ..\\UPDATES\r\nUPDRAFT9X.EXE install back > ..\\I_BACK2.TXT\r\nUPDRAFT9X.EXE rollback back > ..\\BACK.TXT\r\n'
  printf 'UPDRAFT9X.EXE pause > ..\\PAUSE.TXT\r\nUPDRAFT9X.EXE skip bad > ..\\SKIP.TXT\r\nUPDRAFT9X.EXE later bad 2020-01-01T02:00 > ..\\LATER.TXT\r\ncopy status.ini ..\\PAUSED.INI\r\n'
  printf 'copy ..\\OLDER\\*.* ..\\UPDATES\r\nUPDRAFT9X.EXE check > ..\\OLDER.TXT\r\n'
  printf 'copy ..\\HALF.JSN state.jsn\r\nUPDRAFT9X.EXE status > ..\\HALF.TXT\r\n'
} > "$OUT/quick/GO.BAT"

publish slow endless "$SETUP" --arg /SLEEP=600 --timeout-min 1
slow=(endless)
if [ $# -gt 0 ]; then
  file=$1; shift; args=(); for a in "$@"; do args+=(--arg "$a"); done
  publish slow vendor "$file" "${args[@]}" --reboot-code 3010 --timeout-min 3
  slow+=(vendor)
fi
settings slow "${slow[@]}"
cp "$BUILD/testinput.exe" "$OUT/slow/TESTINPT.EXE"
{ printf 'TESTINPT.EXE C:\\UPDRAFT\\APP\\UPDINPUT.EXE > INPUT1.TXT\r\ncd APP\r\n'; for p in "${slow[@]}"; do printf 'UPDRAFT9X.EXE install %s > ..\\I_%s.TXT\r\n' $p "$p"; done; printf 'UPDRAFT9X.EXE status > ..\\STATUS.TXT\r\ncopy state.jsn ..\\STATE.JSN\r\n'; printf 'cd ..\r\nTESTINPT.EXE C:\\UPDRAFT\\APP\\UPDINPUT.EXE after > INPUT2.TXT\r\n'; } > "$OUT/slow/GO.BAT"

publish window good "$SETUP" --arg '/FILE=C:\UPDRAFT\GOOD ONE.TXT'
publish window bad "$SETUP" --arg /CODE=5
publish window script "$OUT/files/SCRIPT.BAT" --arg one --arg two
publish window long "$SETUP" --arg /SLEEP=4
publish window notallowed "$SETUP"
settings window good bad script long
cp "$BUILD/Updraft.exe" "$OUT/window/APP/UPDRAFT.EXE"; cp "$BUILD/drive.exe" "$OUT/window/DRIVE.EXE"
{
  printf 'APP\\UPDRAFT.EXE\r\n'
  # opens and checks; installs the first; installs the rest with "Update Now", Enter's button; looks at the failed one, History and Agent
  printf 'DRIVE.EXE wait:9000 shot:1OPEN.BMP press:104 wait:9000 shot:2GOOD.BMP key:13,201 wait:1500 shot:3BUSY.BMP press:101 wait:20000 key:40,201 shot:4BAD.BMP > DRIVE1.TXT\r\n'
  printf 'DRIVE.EXE key:39,207 key:39,207 shot:5HIST.BMP key:39,207 shot:6AGENT.BMP key:39,207 shot:7AGAIN.BMP > DRIVE2.TXT\r\ncopy APP\\status.ini STATUS.INI\r\n'
  # pauses; asks when to install the failed one, and does not take "soon"; skips it; then ends
  printf 'DRIVE.EXE menu:107 wait:6000 menu:109 wait:1000 ask:soon shot:8ASK.BMP no menu:110 wait:6000 shot:9SKIP.BMP menu:120 > DRIVE3.TXT\r\ncopy APP\\status.ini SKIPPED.INI\r\n'
} > "$OUT/window/GO.BAT"
if [ "${ONLY:-}" = window ]; then exec "$ROOT/tools/win9x/run-on-windows95.sh" "$IMAGE" "$OUT/window" 240; fi

# an Updraft package: installed, upgraded, and put back when the third version fails
mkdir "$OUT/package"
CTL="$CTL" "$ROOT/tools/oldsystems/make-test-package.sh" windows9x-x86 "$KEY" "$OUT/package/UPDATES" "$OUT/files/package"
publish_trust "$OUT/package/UPDATES"; allow "$OUT/package/UPDATES" package ""
settings package package
sed -i '' 's|"products"|"external_installers":{"enabled":false},"products"|' "$OUT/package/APP/config.jsn"   # that is for vendors' installers only
sed 's|"products":.*|"products":[]}|' "$OUT/package/APP/config.jsn" > "$OUT/package/PORTAL.JSN"             # nothing named: only what somebody chooses
for v in 1 2 3; do
  "$CTL" policy promote package $v.0.0 --file "$OUT/package/UPDATES/channels.json" --key "$KEY" >/dev/null
  mkdir "$OUT/package/P$v"; cp "$OUT"/package/UPDATES/channels.json* "$OUT/package/P$v"
done
"$CTL" policy promote package 1.0.0 --file "$OUT/package/UPDATES/channels.json" --key "$KEY" >/dev/null
mkdir "$OUT/package/P4"; cp "$OUT"/package/UPDATES/channels.json* "$OUT/package/P4"
for v in 1 2 3 4; do
  printf 'copy P%s\\*.* UPDATES\r\ncd APP\r\nUPDRAFT9X.EXE install package > ..\\I%s.TXT\r\ncd ..\r\nxcopy "C:\\Program Files\\Updraft Test\\*.*" F%s\\ /s /e\r\n' $v $v $v
  printf 'REGEDIT /E R%s.TXT "HKEY_LOCAL_MACHINE\\Software\\Updraft Test"\r\nREGEDIT /E U%s.TXT "HKEY_LOCAL_MACHINE\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\updrafttest"\r\n' $v $v
done > "$OUT/package/GO.BAT"
{
  printf 'dir "C:\\WINDOWS\\Start Menu\\Programs" > MENU.TXT\r\ndir APP\\undo > UNDO.TXT\r\n'
  # removed again, and chosen from the catalogue
  printf 'cd APP\r\nUPDRAFT9X.EXE remove package > ..\\NO.TXT\r\ncopy ..\\PORTAL.JSN config.jsn\r\nUPDRAFT9X.EXE remove package > ..\\GONE.TXT\r\nUPDRAFT9X.EXE software > ..\\OFFER.TXT\r\n'
  printf 'UPDRAFT9X.EXE get package > ..\\GET.TXT\r\nUPDRAFT9X.EXE software > ..\\OFFER2.TXT\r\nUPDRAFT9X.EXE remove package > ..\\GONE2.TXT\r\ncd ..\r\n'
  # last: Windows does not wait for REGEDIT, which would see what comes after it
  printf 'dir "C:\\Program Files" > LEFT.TXT\r\ndir "C:\\WINDOWS\\Start Menu\\Programs" > MENU2.TXT\r\nREGEDIT /E R5.TXT "HKEY_LOCAL_MACHINE\\Software"\r\n'
} >> "$OUT/package/GO.BAT"

# the client replaces itself, and the window beside the clock that runs meanwhile
MINE=$(sed -n 's/^set(UPDRAFT_RELEASE \([0-9.]*\))$/\1/p' "$ROOT/cmake/UpdraftVersion.cmake")
NEXT="$ROOT/build/win9x-next"; SELF=
if [ -f "$NEXT/updraft9x.exe" ] && [ "$BUILD" = "$ROOT/build/win9x" ]; then
  CTL="$CTL" "$ROOT/tools/oldsystems/make-self-package.sh" windows9x-x86 "$NEXT" 99.0.0 "$OUT/files/self.upkg" client >/dev/null
  "$CTL" release create "$OUT/files/self.upkg" --key "$KEY" --to "dir:$OUT/self/UPDATES" >/dev/null
  "$CTL" policy promote client 99.0.0 --file "$OUT/self/UPDATES/channels.json" --key "$KEY" >/dev/null
  publish_trust "$OUT/self/UPDATES"
  settings self client
  sed -i '' 's|{"name":"client"}|{"name":"client","self":true}|' "$OUT/self/APP/config.jsn"
  cp "$BUILD/Updraft.exe" "$OUT/self/APP/UPDRAFT.EXE"; cp "$BUILD/drive.exe" "$OUT/self/DRIVE.EXE"
  {
    printf 'APP\\UPDRAFT.EXE\r\nDRIVE.EXE wait:9000 > D1.TXT\r\ncd APP\r\nUPDRAFT9X.EXE status > ..\\BEFORE.TXT\r\nUPDRAFT9X.EXE install client > ..\\INSTALL.TXT\r\n'
    printf '..\\DRIVE.EXE wait:30000 shot:..\\AFTER.BMP > ..\\D2.TXT\r\nUPDRAFT9X.EXE status > ..\\AFTER.TXT\r\ncd ..\r\ncopy APP\\UPDRAFT.EXE WINDOW.BIN\r\ncopy APP\\UPDRAFT9X.EXE CLIENT.BIN\r\n'
  } > "$OUT/self/GO.BAT"
  SELF=1
fi

SERVER=
stop_server() { [ -z "$SERVER" ] || kill $SERVER 2>/dev/null || true; }
trap stop_server EXIT
if [ -n "${QEMU:-}" ]; then
  publish server good "$SETUP" --arg '/FILE=C:\UPDRAFT\GOOD ONE.TXT'
  publish server script "$OUT/files/SCRIPT.BAT" --arg one --arg two
  publish server tampered "$SETUP"
  printf 'X' | dd of="$OUT/server/UPDATES/releases/tampered/v1.0.0/$(basename "$SETUP")" bs=1 seek=500 conv=notrunc 2>/dev/null
  "${FLEET:-$ROOT/build/mac-debug/apps/updraft-fleet-server/updraftfleetd}" --port 0 --updates "$OUT/server/UPDATES" --updates-port 0 --gopher-port 0 >"$OUT/server/log.txt" 2>&1 & SERVER=$!
  for _ in 1 2 3 4 5 6 7 8 9 10; do grep -qs gopher "$OUT/server/log.txt" && break; sleep 0.5; done
  port() { sed -n "s|^updates on $1://127.0.0.1:\\([0-9]*\\)/.*|\\1|p" "$OUT/server/log.txt" | tail -1; }
  PROXY='"proxy":"none",'
  URL=http://10.0.2.100/updates APP=HTTP settings network good script tampered
  URL=gopher://updates.test/1/updates APP=GOPHER settings network good script tampered
  URL=http://10.0.2.100:81/updates APP=NOBODY settings network good
  # a vendor's signature, from an authority of our own that answers on port 82
  python3 "$ROOT/apps/updraft-macosx/test/signer.py" --sign "$SETUP" "$OUT/signer" 10.0.2.100:82
  LISTS=$((20000 + $$ % 20000)); (cd "$OUT/signer/www" && exec python3 -m http.server $LISTS --bind 127.0.0.1 >/dev/null 2>&1) & SERVER="$SERVER $!"
  publish network signed "$OUT/signer/signed.exe" --signer-subject 'ACME, Inc.' --arg '/FILE=C:\UPDRAFT\SIGNED.TXT'
  publish network other "$OUT/signer/signed.exe" --signer-subject 'Another, Inc.'
  publish network unsigned "$SETUP" --signer-subject 'ACME, Inc.'
  APP=SIGNER settings network signed other unsigned
  cp "$OUT/signer/lists/signers.pem" "$BUILD/roots.pem" "$OUT/network/SIGNER/"
  printf '127.0.0.1 localhost\r\n10.0.2.100 updates.test\r\n' > "$OUT/network/HOSTS"
  {
    printf 'copy HOSTS C:\\WINDOWS\\HOSTS\r\n'
    for at in HTTP GOPHER; do
      printf 'cd %s\r\nUPDRAFT9X.EXE check > ..\\C_%s.TXT\r\n' $at $at
      for p in good script tampered; do printf 'UPDRAFT9X.EXE install %s > I_%s.TXT\r\n' $p "$(echo $p | cut -c1-6)"; done
      printf 'UPDRAFT9X.EXE status > ..\\S_%s.TXT\r\ncopy I_tamper.TXT ..\\T_%s.TXT\r\ncopy "..\\GOOD ONE.TXT" ..\\G_%s.TXT\r\ndel "..\\GOOD ONE.TXT"\r\ncd ..\r\n' $at $at $at
    done
    printf 'cd NOBODY\r\nUPDRAFT9X.EXE check > ..\\C_NOBODY.TXT\r\ncd ..\r\ncd SIGNER\r\n'
    for p in signed other unsigned; do printf 'UPDRAFT9X.EXE install %s > ..\\V_%s.TXT\r\n' $p $p; done; printf 'cd ..\r\n'
  } > "$OUT/network/GO.BAT"
  SERVE="80:$(port http) 70:$(port gopher) 82:$LISTS" "$ROOT/tools/win9x/run-on-windows95.sh" "$IMAGE" "$OUT/network" 240 & D=$!
fi
"$ROOT/tools/win9x/run-on-windows95.sh" "$IMAGE" "$OUT/window" 240 & C=$!
"$ROOT/tools/win9x/run-on-windows95.sh" "$IMAGE" "$OUT/quick" 240 & A=$!
"$ROOT/tools/win9x/run-on-windows95.sh" "$IMAGE" "$OUT/slow" 400 & B=$!
"$ROOT/tools/win9x/run-on-windows95.sh" "$IMAGE" "$OUT/shelf" 240 & G=$!
"$ROOT/tools/win9x/run-on-windows95.sh" "$IMAGE" "$OUT/find" 240 & H=$!
"$ROOT/tools/win9x/run-on-windows95.sh" "$IMAGE" "$OUT/care" 240 & I=$!
"$ROOT/tools/win9x/run-on-windows95.sh" "$IMAGE" "$OUT/package" 240 & E=$!
"$ROOT/tools/win9x/run-on-windows95.sh" "$IMAGE" "$OUT/set" 240 & J=$!
[ -z "$SELF" ] || { "$ROOT/tools/win9x/run-on-windows95.sh" "$IMAGE" "$OUT/self" 240 & F=$!; }
failed=0; wait $A || failed=1; wait $B || failed=1; wait $C || failed=1; wait $E || failed=1; wait $G || failed=1; wait $H || failed=1; wait $I || failed=1; wait $J || failed=1; [ -z "$SELF" ] || wait $F || failed=1
[ -z "$SERVER" ] || wait $D || failed=1

set_ok
expect care DRIVE1.TXT 'SciCalc is gone'                  # asked
expect care DRIVE2.TXT 'Notepad runs'                     # asked, and it wanted to save first
expect care DRIVE2.TXT 'Notepad is gone'                  # forced
expect care STATUS.INI 'The computer is slow: waits to be sent'
expect quick CHECK.TXT 'good  - -> 1.0.0  Ready to install'
expect quick CHECK.TXT 'Not allowed for this computer'
expect quick 'GOOD ONE.TXT' 'installed by testsetup, 2 arguments'
expect quick SCRIPT.TXT 'one two'
expect quick BUSY.TXT 'already running'
expect quick OLDER.TXT 'was already used here'
expect quick HALF.TXT 'Interrupted: 1.0.0 may be half installed'
for line in 'good  1.0.0' 'restart  1.0.0  Restart to finish' 'bad  -  Failed: Ended with code 5' 'script  1.0.0' 'code3  1.0.0' \
            'badscript  -  Failed: Ended with code 199' 'exits  -  Failed: The script did not reach its end' 'halfway  -  Failed: Ended with code 3' 'tampered  -  Not checked'; do
  expect quick STATUS.TXT "$line"
done
expect quick STATUS.TXT 'Health check failed (code 4)'
expect quick STATUS.TXT 'back  1.0.0'
expect quick BACK.TXT 'back  1.0.0'
expect quick REMOVED.TXT 'installed by testsetup, 1 arguments'
expect quick PAUSED.INI 'Paused=1'
expect quick SKIP.TXT 'Skipped'
expect quick LATER.TXT 'That time has passed'
expect quick I_tamper.TXT 'is not the file the publisher approved'
for n in 1 2 3 4; do expect shelf DRIVE$n.TXT 'driven'; done
expect shelf REMOVED.TXT 'installed by testsetup'
expect shelf ASKED.INI 'Asked for'
expect shelf STATE.JSN '\"note\":\"for_\\\"me\\\"\"'   # JSON in JSON
expect shelf VIEW.INI 'Software=icons'
expect window 'GOOD ONE.TXT' 'installed by testsetup'
expect window DRIVE2.TXT 'driven'
expect window DRIVE1.TXT 'press:101 rests'   # while it works
for line in 'Status=4' 'Title=good is up to date' 'Title=bad 1.0.0 failed' 'Title=script is up to date' 'Title=long is up to date' 'Title=notallowed 1.0.0 cannot be installed'; do
  expect window STATUS.INI "$line"
done
expect window DRIVE3.TXT 'driven'
expect window SKIPPED.INI 'Paused=1'
expect window SKIPPED.INI 'Title=bad 1.0.0 is skipped'
P="$OUT/package/result"
expect package I1.TXT 'package  1.0.0'; expect package F1/settings.ini 'from=install'; expect package F1/proof.txt '1.0.0'; expect package R1.TXT '"Version"="1.0.0"'; expect package R1.TXT '"Number"=dword:00000007'
expect package U1.TXT 'Updraft Test'; [ -z "$SHORTCUTS" ] || { expect package MENU.TXT 'Updraft Test.pif'; expect package MENU.TXT 'Updraft Test Notes.lnk'; }
expect package I2.TXT 'package  2.0.0'; expect package F2/settings.ini 'from=upgrade 1.0.0'; expect package F2/program.txt 'version 2'; expect package R2.TXT '"Version"="2.0.0"'
[ -f "$P/F1/only in one.txt" ] && [ ! -e "$P/F2/only in one.txt" ] && echo "ok    the old version's file is gone" || { echo "FAIL  the old version's file"; failed=1; }
expect package I3.TXT 'it cannot go on'
diff -r -x proof.txt "$P/F2" "$P/F3" >/dev/null && cmp -s "$P/R2.TXT" "$P/R3.TXT" && echo "ok    a failed version leaves everything as it was" || { echo "FAIL  the failed version left something"; failed=1; }
expect package NO.TXT 'settings manage it'; expect package OFFER.TXT 'package  1.0.0  available'; expect package OFFER2.TXT 'package  1.0.0  installed'
for left in 'LEFT.TXT Updraft Test' 'MENU2.TXT Updraft Test' 'R5.TXT Updraft Test' 'R5.TXT Uninstall.updrafttest'; do
  if [ ! -s "$P/${left%% *}" ] || grep -qi "${left#* }" "$P/${left%% *}"; then echo "FAIL  after its removal: $left"; failed=1; else echo "ok    nothing left in ${left%% *}"; fi
done
expect package I4.TXT 'package  1.0.0'; expect package F4/settings.ini 'from=downgrade 2.0.0'; expect package R4.TXT '"Version"="1.0.0"'
if [ -n "$SELF" ]; then
  expect self BEFORE.TXT "client  $MINE"; expect self INSTALL.TXT 'Updraft starts again as 99.0.0'; expect self AFTER.TXT 'client  99.0.0'
  same() { cmp -s "$OUT/self/result/$1" "$2" && echo "ok    $3" || { echo "FAIL  $3"; failed=1; }; }
  same CLIENT.BIN "$NEXT/updraft9x.exe" 'the new client is in place'; same WINDOW.BIN "$NEXT/Updraft.exe" 'the new window is in place'
else
  echo "not tested: a client that replaces itself (build/win9x-next)"
fi
expect slow STATUS.TXT 'endless  -  Failed: Not finished after 1 min'
if [ -n "$SERVER" ]; then
  for at in HTTP GOPHER; do
    expect network C_$at.TXT 'good  - -> 1.0.0  Ready to install'
    expect network G_$at.TXT 'installed by testsetup'
    expect network S_$at.TXT 'good  1.0.0'
    expect network S_$at.TXT 'script  1.0.0'
    expect network T_$at.TXT 'is not the file the publisher approved'
  done
  expect network C_NOBODY.TXT 'Cannot reach 10.0.2.100: nobody answers on port 81'
  expect network V_signed.TXT 'signed  1.0.0  Up to date'; expect network SIGNED.TXT 'installed by testsetup'
  expect network V_other.TXT 'It is signed by ACME, Inc., not by Another, Inc.'; expect network V_unsigned.TXT 'The installer is not signed'
else
  echo "not tested: updates over HTTP and gopher (QEMU=1)"
fi
# the helper that moves the mouse and types on Windows 3.1
expect slow INPUT1.TXT 'Shift and the button are down'; expect slow INPUT2.TXT 'it is gone'
if grep -q FAIL "$OUT"/slow/result/INPUT?.TXT; then echo "FAIL  slow/INPUT: $(grep -h FAIL "$OUT"/slow/result/INPUT?.TXT)"; failed=1; fi
[ ${#slow[@]} -eq 1 ] || expect slow STATUS.TXT 'vendor  1.0.0'
exit $failed
