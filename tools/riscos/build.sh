#!/usr/bin/env bash
# Builds Updraft for RISC OS (docs/old-systems.md): cmake with the compiler of get-toolchain.sh, in a container where this is no Linux.
#
# Usage: tools/riscos/build.sh [BUILD [cmake options...]]     BUILD is build/riscos if not given; JOBS=4; KEEP_GOING=1 goes on after an error
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
SHARED="$(cd "$(git -C "$ROOT" rev-parse --path-format=absolute --git-common-dir)/.." && pwd)"
TOOLS="${RISCOS_TOOLCHAIN_DIR:-$SHARED/build/riscos-toolchain}"
[ -f "$TOOLS/built" ] || { echo "build.sh: no compiler in $TOOLS: run tools/riscos/get-toolchain.sh" >&2; exit 1; }
cp "$ROOT/tools/riscos/tool" "$TOOLS/bin/tool"
BUILD="${1:-$ROOT/build/riscos}"; [ $# -eq 0 ] || shift
mkdir -p "$BUILD"; BUILD="$(cd "$BUILD" && pwd)"

if [ "$(uname -sm)" != "Linux x86_64" ]; then
  export UPDRAFT_RISCOS_CONTAINER="updraft-riscos-$$"
  docker run -d --rm --init --name "$UPDRAFT_RISCOS_CONTAINER" --platform linux/amd64 --network none \
    -v "$ROOT:$ROOT:ro" -v "$TOOLS:$TOOLS:ro" -v "$BUILD:$BUILD" debian:trixie sleep infinity > /dev/null
  trap 'docker rm -f "$UPDRAFT_RISCOS_CONTAINER" > /dev/null' EXIT
fi
cmake -S "$ROOT/apps/updraft-riscos" -B "$BUILD" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$ROOT/cmake/toolchains/riscos.cmake" "$@"
cmake --build "$BUILD" -j "${JOBS:-4}" ${KEEP_GOING:+-- -k 0}
