#!/usr/bin/env bash
# Puts Updraft for Mac OS 9 and test updates, published by updraftctl, on a disk image for an emulated Mac.
#
#   apps/updraft-macos9/test/make-disk.sh DISK.img
#
# DISK.img is a small disk that Mac OS 9's Drive Setup has initialised; everything on it is replaced. Needs build/macos9,
# build/mac-debug (or CTL=<updraftctl>) and Retro68's hfsutils on the PATH. docs/old-systems.md says how to run the test.
# BUILD=macos68k RUN=files68k tries the 68K client of build/macos68k, which Mac OS 9 runs too, with files in a folder of its own.
# URL=http://10.0.2.100/updates makes the client get them from a server: give updraft-fleet-server the folder build/macos9-test/files/Updates.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
DISK=${1:?which disk image?}
CTL="${CTL:-$ROOT/build/mac-debug/apps/updraftctl/updraftctl}"
BUILD="$ROOT/build/${BUILD:-macos9}"
OUT="$ROOT/build/macos9-test/${RUN:-files}"
case $BUILD in *68k*) PLATFORM=macos9-m68k;; *) PLATFORM=macos9-ppc;; esac
command -v hformat >/dev/null || { echo "make-disk.sh: put Retro68's toolchain/bin on the PATH: hformat is missing" >&2; exit 1; }
rm -rf "$OUT"; mkdir -p "$OUT/Updates" "$OUT/spec"
"$CTL" keygen --out "$OUT/test" >/dev/null
KEY=$(ls "$OUT"/test*.key | head -1); PUB=$(tr -d '\n' < "$(ls "$OUT"/test*.pub | head -1)")

printf '# Good 1.0\n\n- Works **without** a network\n- Starts twice as fast\n- No longer stops when a name has an accent: \xc3\xa9, \xc3\xbc\n- Smaller\n- More languages\n' > "$OUT/spec/notes.md"

publish() {   # product file [external-add options]
  local product=$1 file=$2; shift 2
  "$CTL" external add "$file" --platform $PLATFORM --type custom "$@" -o "$OUT/spec/$product.json" >/dev/null
  "$CTL" release create --key "$KEY" --product "$product" --version "${VERSION:-1.0.0}" --external "$OUT/spec/$product.json" --notes-file "$OUT/spec/notes.md" --to "dir:$OUT/Updates" >/dev/null
  "$CTL" policy promote "$product" "${VERSION:-1.0.0}" --file "$OUT/Updates/channels.json" --key "$KEY" >/dev/null
}
script() { cat > "$OUT/spec/$1.applescript"; echo "$OUT/spec/$1.applescript"; }

publish installer "$BUILD/TestSetup.bin" --attended
publish unattended "$BUILD/TestSetup.bin"
publish script "$(script script <<'S'
set f to open for access file "Updraft:Script proof" with write permission
write "written by a script" to f
close access f
S
)"
publish finder "$(script finder <<'S'
tell application "Finder" to make new folder at disk "Updraft" with properties {name:"Made by the Finder"}
S
)"
publish error5 "$(script error5 <<<'error "It went wrong" number 5')"
publish error3 "$(script error3 <<<'error number 3')" --success-code 3
publish nonsense "$(script nonsense <<<'this is not ( a script')"
publish endless "$(script endless <<'S'
repeat
end repeat
S
)" --timeout-min 1
publish tampered "$(script tampered <<<'return 0')"
publish automatic "$(script automatic <<<'beep')"
publish notallowed "$(script notallowed <<<'beep')"
printf 'X' | dd of="$OUT/Updates/releases/tampered/v1.0.0/tampered.applescript" bs=1 seek=2 conv=notrunc 2>/dev/null

# applications in archives: installed when the client opens, into a folder on this disk
SIT="python3 $ROOT/tools/oldsystems/mksit.py"; S="$OUT/spec"
app() { mkdir -p "$(dirname "$1")"; printf 'an application called %s, %s' "$(basename "$1")" "$3" > "$1"; printf 'resources' > "$1/..namedfork/rsrc"   # path creator text
  xattr -wx com.apple.FinderInfo "4150504C$(printf %s "$2" | xxd -p)2000$(printf '%044d' 0)" "$1"; }
app "$S/suite/Suite 2.0/Suite" SUIT new; echo read > "$S/suite/Suite 2.0/Read Me"; mkdir -p "$S/suite/Suite 2.0/Parts/Inner"; echo part > "$S/suite/Suite 2.0/Parts/Inner/Part"
app "$S/two/A" AAAA new; app "$S/two/B" BBBB new; app "$S/other/Other" OTHR new; app "$S/long/An application with quite a long name" LONG new
$SIT "$S/classic.sit" --demo
$SIT "$S/suite.sit" "$S/suite/Suite 2.0"; $SIT "$S/two.sit" "$S/two/A" "$S/two/B"; $SIT "$S/other.sit" "$S/other/Other"; $SIT "$S/long.sit" "$S/long/An application with quite a long name"
head -c 3000 "$S/classic.sit" > "$S/cutoff.sit"
archives=(classic suite two other long cutoff)
for a in "${archives[@]}"; do publish "$a" "$S/$a.sit"; done

# installed twice, so it can be rolled back
publish back "$S/classic.sit"; VERSION=2.0.0 publish back "$S/classic.sit"
printf '{"format":1,"products":{"back":{"installed":"2.0.0","previous":"1.0.0"}}}' > "$OUT/state.jsn"

# BIG=<file of some megabytes>: goes into the first, to watch the progress bar.
# Updraft packages, installed when the client opens: one that works and one that fails after it replaced the other's files
cp "$BUILD/TestSetup.bin" "$S/Demo.bin"
CTL="$CTL" PRODUCT=package "$ROOT/tools/oldsystems/make-test-package.sh" $PLATFORM "$KEY" "$OUT/Updates" "$S/package" "$S/Demo.bin" ${BIG:+"$BIG"}
CTL="$CTL" PRODUCT=halfway "$ROOT/tools/oldsystems/make-test-package.sh" $PLATFORM "$KEY" "$OUT/Updates" "$S/halfway" "$S/Demo.bin"
promote() { "$CTL" policy promote "$1" "$2" --file "$OUT/Updates/channels.json" --key "$KEY" >/dev/null; }
promote package 1.0.0; promote halfway 3.0.0
# health checks: scripts that end well and with an error
echo 'return 0' > "$OUT/well.applescript"; echo 'error number 4' > "$OUT/ill.applescript"
publish well "$S/automatic.applescript"; publish ill "$S/automatic.applescript"
more='{"name":"package","install_mode":"auto"},{"name":"halfway","install_mode":"auto"}'
for h in well ill; do more+=',{"name":"'$h'","install_mode":"auto","health_check":["Updraft:Client:'$h'.applescript"]}'; done
# the client itself; NEXT is a build with -DUPDRAFT_CLIENT_VERSION=0.2.0
NEXT=${NEXT:-$BUILD-next}
if [ -f "$NEXT/Updraft.bin" ]; then
  CTL="$CTL" "$ROOT/tools/oldsystems/make-self-package.sh" $PLATFORM "$NEXT" 0.2.0 "$S/self.upkg" client >/dev/null
  "$CTL" release create "$S/self.upkg" --key "$KEY" --to "dir:$OUT/Updates" >/dev/null
  promote client 0.2.0
  more+=',{"name":"client","self":true,"install_mode":"auto"}'
fi

products=(back installer unattended script finder error5 error3 nonsense endless tampered)
{
  printf '{"public_key":"%s","source":{"url":"%s"},' "$PUB" "${URL:-file:///Updraft/Updates}"
  printf '"external_installers":{"enabled":true,"products":["automatic","well","ill"'; printf ',"%s"' "${archives[@]}" "${products[@]}"; printf ']},"applications":"Updraft:Applications",\n"products":['
  printf '{"name":"%s","install_mode":"auto"},' "${archives[@]}"; printf '{"name":"%s"},' "${products[@]}"; printf '{"name":"automatic","install_mode":"auto"},%s,{"name":"notallowed"}]}\n' "$more"
} > "$OUT/config.jsn"

hformat -l Updraft "$DISK" 1 >/dev/null
hmkdir :Client :Updates :Applications ":Applications:Suite 2.0"
# there already: an earlier Suite with somebody's file in it, and something else called Other
old() { hcopy -r "$S/suite/Suite 2.0/Read Me" "$1"; hattrib -t APPL -c "$2" "$1"; }
old ":Applications:Suite 2.0:Suite" SUIT; old ":Applications:Suite 2.0:My settings" MINE; hattrib -t TEXT ":Applications:Suite 2.0:My settings"; old :Applications:Other ELSE
hcopy -m "$BUILD/Updraft.bin" :Client:
hcopy -r "$OUT/config.jsn" :Client:config.jsn
hcopy -r "$OUT/state.jsn" :Client:state.jsn
hcopy -r "$BUILD/roots.pem" :Client:roots.pem
for h in well ill; do hcopy -r "$OUT/$h.applescript" ":Client:$h.applescript"; done
(cd "$OUT/Updates" && find . -mindepth 1 -type d | sort | while read -r d; do hmkdir ":Updates$(echo "${d#.}" | tr / :)"; done
  find . -type f | while read -r f; do hcopy -r "$f" ":Updates$(echo "${f#.}" | tr / :)"; done)
hls -l :Client
humount
