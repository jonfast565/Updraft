#!/usr/bin/env bash
# The installers and packages for Windows, in the build VM (tools/windows-build): windows.sh windows-arm64 | windows-x64. The VM is stopped
# afterwards if it wasn't running before. The one for x64 is made by the VM's compiler for x64; its tests stay out, as Windows on Arm would emulate them.
# No .msi files: whether WiX 7's licence suits is the owner's to say (docs/windows.md). release.sh runs it.
source "$(dirname "$0")/common.sh"
: "${VERSION:?run release.sh}" "${COMMIT:?run release.sh}"
P=$1 ARCH=${1#windows-}
export UPDRAFT_SOURCE="$SRC"
VM="$HERE/../windows-build/vm.sh"
FOLDER="${UPDRAFT_BUILD_VM:-$HOME/VMs/updraft-build-win}"
by="$(cat "$FOLDER/used-by" 2>/dev/null || true)"
if [ -n "$by" ] && kill -0 "$by" 2>/dev/null; then die "another build is using the VM (process $by)"; fi
export UPDRAFT_VM_USER=$$; echo $$ > "$FOLDER/used-by"
started=""
stop_again() { [ -z "$started" ] || "$VM" stop || true; rm -f "$FOLDER/used-by"; }
trap stop_again EXIT
room 25
if ! "$VM" ssh "exit 0" 2>/dev/null </dev/null; then started=1; "$VM" start; fi
"$VM" send
at="$(mktemp -d)"; sed 's/$/\r/' "$HERE/windows-release.cmd" > "$at/windows-release.cmd"
COPYFILE_DISABLE=1 tar --no-xattrs -cf - -C "$at" windows-release.cmd | "$VM" ssh 'tar -xf - -C C:\updraft-build'
tests=-; [ -z "${TESTS:-}" ] || [ "$ARCH" != arm64 ] || tests=tests
"$VM" ssh "C:\\updraft-build\\windows-release.cmd $ARCH $VERSION $tests" </dev/null
got="$WORK/$P"; rm -rf "$got"; mkdir -p "$got"
"$VM" ssh "tar -cf - -C C:\\out\\release-$ARCH ." </dev/null | tar -xf - -C "$got"
names=(); for n in UpdraftSetup UpdraftFleetSetup UpdraftFleetServerSetup; do names+=("$got/$n-$VERSION-$P.exe"); done
for n in updraft updraft-fleet updraft-fleet-server; do names+=("$got/$n-$VERSION-$P.upkg"); done
deliver "$P" "${names[@]}" "$got/updraft-agent-$VERSION-$P.zip"
