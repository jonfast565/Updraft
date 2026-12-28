#!/usr/bin/env bash
# The packages for Linux, in Docker: linux.sh linux-arm64 | linux-x64. The processor this Mac doesn't have is emulated, which takes longer.
# release.sh runs it.
source "$(dirname "$0")/common.sh"
: "${VERSION:?run release.sh}" "${COMMIT:?run release.sh}"
P=$1
case $P in linux-arm64) docker=arm64 deb=arm64 ;; linux-x64) docker=amd64 deb=amd64 ;; *) die "$P is not Linux" ;; esac
docker info >/dev/null 2>&1 || die "Docker doesn't run"
room 15
emulated=""; [ "$docker" = "$(docker version --format '{{.Server.Arch}}')" ] || emulated=yes
image="updraft-release-linux:$docker"
docker build -q --platform "linux/$docker" -t "$image" -f "$HERE/linux.Dockerfile" "$HERE"
# Docker's VM can lose its emulation while it runs: a privileged container with systemd in it takes it away for all of them.
docker run --rm --platform "linux/$docker" "$image" true || die "Docker can't run programs for $docker. Restarting Docker Desktop brings its emulation back; every container stops for that"
got="$WORK/$P"; rm -rf "$got"; mkdir -p "$got"
docker run --rm --init --platform "linux/$docker" -e VERSION="$VERSION" -e TESTS="${TESTS:-}" -e EMULATED="$emulated" -e MAINTAINER="${UPDRAFT_MAINTAINER:-}" \
  -v "$SRC:/src:ro" -v "$HERE/linux-build.sh:/linux-build.sh:ro" -v "updraft-release-$P:/build" -v "$got:/out" "$image" bash /linux-build.sh
deliver "$P" "$got/Updraft-Setup-$VERSION-$P" "$got/updraft-$VERSION-$P.upkg" "$got/updraft-window-$VERSION-$P.upkg" "$got/updraft-fleet-$VERSION-$P.upkg" \
  "$got/updraft-fleet-server-$VERSION-$P.upkg" "$got/updraft-agent_${VERSION}_$deb.deb"
