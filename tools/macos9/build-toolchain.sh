#!/usr/bin/env bash
# Builds the cross-compilers for the Mac client (docs/old-systems.md), 68K and PowerPC, from the submodule third_party/Retro68.
#
# They go into build/macos9-toolchain of the main checkout, and all its worktrees use them there (cmake/toolchains/macos*.cmake), so this
# runs once per computer. Set MACOS9_TOOLCHAIN_DIR to have them elsewhere.
#
# Usage: tools/macos9/build-toolchain.sh [--again]
# Needs CMake, Ninja, Boost, bison, texinfo, gmp, mpfr and libmpc (Homebrew). About half an hour, and 8 GB while it runs.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
SHARED="$(cd "$ROOT" && dirname "$(git rev-parse --path-format=absolute --git-common-dir)")"
WORK="${MACOS9_TOOLCHAIN_DIR:-$SHARED/build/macos9-toolchain}"
SOURCE="$ROOT/third_party/Retro68"
PATCHES="$ROOT/tools/macos9/patches"

die() { echo "error: $*" >&2; exit 1; }

if [ -f "$WORK/built" ] && [ "${1:-}" != --again ]; then
  echo "already built: $WORK (--again builds it anew)"
  exit 0
fi

# The submodule is left out of an ordinary clone: only this script needs its 2 GB.
git -C "$ROOT" submodule update --init --checkout --depth 1 third_party/Retro68
git -C "$SOURCE" submodule update --init --depth 1

for p in "$PATCHES"/*.patch; do
  if git -C "$SOURCE" apply --reverse --check "$p" 2>/dev/null; then continue; fi
  echo "patch $(basename "$p")"
  git -C "$SOURCE" apply "$p" || die "$(basename "$p") does not fit this version of Retro68"
done

rm -rf "$WORK"
mkdir -p "$WORK/obj"
cd "$WORK/obj"
echo "building; the log is $WORK/build.log"
"$SOURCE/build-toolchain.bash" --prefix="$WORK/toolchain" --no-carbon --multiversal --ninja --clean-after-build >"$WORK/build.log" 2>&1 \
  || { grep -nE "error:|Error [0-9]" "$WORK/build.log" | head -25 >&2; tail -5 "$WORK/build.log" >&2; die "see $WORK/build.log"; }

for t in m68k-apple-macos/cmake/retro68 powerpc-apple-macos/cmake/retroppc; do
  [ -f "$WORK/toolchain/$t.toolchain.cmake" ] || die "$t.toolchain.cmake is missing, see $WORK/build.log"
done
rm -rf "$WORK/obj"
git -C "$SOURCE" rev-parse HEAD >"$WORK/built"
# Git refuses to remove a worktree that still holds a submodule's files.
git -C "$ROOT" submodule deinit -f third_party/Retro68 >/dev/null
rm -rf "$(git -C "$ROOT" rev-parse --absolute-git-dir)/modules/third_party"
rmdir "$(git -C "$ROOT" rev-parse --absolute-git-dir)/modules" 2>/dev/null || true
echo "done: $WORK/toolchain"
