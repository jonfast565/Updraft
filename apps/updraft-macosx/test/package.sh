#!/usr/bin/env bash
# What is in the .pkg for old Macs, and which Macs it refuses. It opens the package without installing it, and runs its
# scripts on a folder, with made-up answers of the system: package.sh "build/macosx/Updraft for Mac OS X"
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
WORK=$(mktemp -d); trap 'rm -rf "$WORK"' EXIT
fail() { echo "FAILED: $1" >&2; exit 1; }
"$HERE/../setup/make-package.sh" "$1" x86_64 2.10.0 "$WORK/one.pkg"
pkgutil --expand "$WORK/one.pkg" "$WORK/all"
mv "$WORK/all/updraft.pkg" "$WORK/one"
for page in welcome.html conclusion.html; do grep -q '2\.10\.0' "$WORK/all/Resources/$page" || fail "$page names no version"; done
! grep -rq '@[A-Z]*@' "$WORK/all/Distribution" "$WORK/all/Resources" || fail "something is not filled in"
lsbom -pfMUG "$WORK/one/Bom" | grep -vE '/\._[^/]*	' > "$WORK/list"   # ._ is what this Mac notes at a file
has() { grep -qF "$1" "$WORK/list" || { cat "$WORK/list" >&2; fail "not in the package: $1"; }; }
has "./licences.txt	-rw-r--r-- 	root	wheel"
has "./roots.pem	-rw-r--r-- 	root	wheel"
has "./new/updraft-client	-rwxr-xr-x 	root	wheel"
has "./new/com.updraft.client.plist	-rw-r--r-- 	root	wheel"
has "./new/Updraft.app/Contents/MacOS/Updraft	-rwxr-xr-x 	root	wheel"
has "./new/Updraft Screen.app/Contents/MacOS/Updraft Screen	-rwxr-xr-x 	root	wheel"
! grep -vE '^\.(/licences.txt|/roots.pem|/new(/.*)?)?	' "$WORK/list" || fail "it names a folder that isn't Updraft's"
! grep -E '	[-d]...(...)?.w' "$WORK/list" || fail "somebody other than root may change it"
grep -q 'install-location="/Library/Application Support/Updraft"' "$WORK/one/PackageInfo" || fail "it goes somewhere else"
! grep -q '<bundle ' "$WORK/one/PackageInfo" || fail "the window may land somewhere else"
[ "$(head -c 2 "$WORK/one/Payload" | xxd -p)" = 1f8b ] || fail "old systems can't open how it is packed"

mkdir "$WORK/bin"
printf '#!/bin/sh\necho $ARM\n' > "$WORK/bin/sysctl"; printf '#!/bin/sh\necho $SYSTEM\n' > "$WORK/bin/sw_vers"; printf '#!/bin/sh\necho $THERE\n' > "$WORK/bin/defaults"
chmod +x "$WORK/bin/"*
sed -e "s|^PATH=|PATH=$WORK/bin:|" "$WORK/one/Scripts/preinstall" > "$WORK/first"
asks() {   # yes|no, Apple silicon, system, version there, disk
  local said=no
  ARM=$2 SYSTEM=$3 THERE=$4 sh "$WORK/first" x x "$5" 2>/dev/null && said=yes
  [ $said = "$1" ] || fail "Mac OS X $3 (Apple silicon: $2) with '$4' on $5: $said"
}
asks yes "" 10.9 "" /
asks yes 0 10.15.7 2.9.9 /
asks yes 0 13.1 2.10.0 /
asks no 0 10.8.5 "" /
asks no 1 14.0 "" /
asks no 0 10.12 2.11 /
asks no 0 10.12 "" /Volumes/Other

# The page that says so before anything starts has to give the same answers.
osascript -l JavaScript - "$WORK/all/Distribution" <<'JS' || fail "the check on the first page"
ObjC.import("Foundation");
function run(args) {
    const all = $.NSString.stringWithContentsOfFileEncodingError(args[0], $.NSUTF8StringEncoding, null).js;
    const script = all.split("<![CDATA[")[1].split("]]>")[0];
    const older = (a, b) => { const [x, y] = [a, b].map(v => v.split(".").map(Number)); for (let i = 0; i < 3; ++i) { const d = (x[i] || 0) - (y[i] || 0); if (d) return d; } return 0; };
    const ask = (arm, version) => new Function("system", "my", script + "; return fits() ? '' : my.result.message;")(
        { version: { ProductVersion: version }, sysctl: () => arm, compareVersions: older }, { result: {} });
    const wrong = [[null, "10.9", ""], [0, "10.15.7", ""], [0, "13.1", ""], [0, "10.8.5", "too old"], [1, "14.0", "Apple silicon"]]
        .filter(([arm, version, says]) => says ? !ask(arm, version).includes(says) : ask(arm, version) !== "");
    if (wrong.length) throw new Error(JSON.stringify(wrong));
}
JS

# The second script, with its folders below WORK and without changing owners: once onto nothing, once over an older one.
printf '#!/bin/sh\necho "$@" >> "%s"\n' "$WORK/jobs" > "$WORK/bin/launchctl"; printf '#!/bin/sh\n' > "$WORK/bin/chown"
printf '#!/bin/sh\nshift 4; exec /usr/bin/install "$@"\n' > "$WORK/bin/install"; chmod +x "$WORK/bin/"*
sed -e "s|^PATH=|PATH=$WORK/bin:|" -e "s|^TO=\"|TO=\"$WORK/to|" -e "s|^JOB=|JOB=$WORK/to|" -e "s|^APPS=|APPS=$WORK/to|" "$WORK/one/Scripts/postinstall" > "$WORK/second"
TO="$WORK/to/Library/Application Support/Updraft"; mkdir -p "$TO" "$WORK/to/Library/LaunchDaemons" "$WORK/to/Applications"
for round in 1 2; do
  (cd "$TO" && gunzip -c "$WORK/one/Payload" | cpio -idmu 2>/dev/null)
  sh "$WORK/second" || fail "the second script"
  [ -x "$TO/updraft-client" ] && [ -f "$TO/licences.txt" ] && [ ! -e "$TO/new" ] || fail "the client's folder"
  [ -x "$WORK/to/Applications/Updraft.app/Contents/MacOS/Updraft" ] && [ ! -e "$WORK/to/Applications/Updraft.app/old" ] || fail "the window"
  touch "$WORK/to/Applications/Updraft.app/old"; echo "{}" > "$TO/config.jsn"
done
[ -f "$TO/config.jsn" ] || fail "the settings are gone"
[ "$(grep -c '^load -w ' "$WORK/jobs") $(grep -c '^unload ' "$WORK/jobs")" = "2 1" ] || fail "launchd's job"
echo "the package is right"
