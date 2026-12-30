#!/usr/bin/env bash
# Fetches the compiler for RISC OS (docs/old-systems.md): GCC 16 with UnixLib, as https://github.com/adyoull/riscos-crossdev publishes it.
# It goes into build/riscos-toolchain of the main checkout, where every worktree finds it, so this runs once per computer.
# Set RISCOS_TOOLCHAIN_DIR to have it elsewhere. The compiler itself runs on Linux (x86-64): tools/riscos/tool starts it.
#
# Usage: tools/riscos/get-toolchain.sh
set -euo pipefail
VERSION=1.21
SHA256=173c25c9e204a0a79030a90a9db7981b21ed0aaa897efb140d77fd6d46492a30
NAME="riscos-crossdev-toolchain-gcc16-$VERSION-x86_64-linux"
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
SHARED="$(cd "$(git -C "$ROOT" rev-parse --path-format=absolute --git-common-dir)/.." && pwd)"
WORK="${RISCOS_TOOLCHAIN_DIR:-$SHARED/build/riscos-toolchain}"
mkdir -p "$WORK/dl" "$WORK/gcc" "$WORK/bin"
FILE="$WORK/dl/$NAME.tar.xz"
[ -f "$FILE" ] || curl -fL --retry 3 -o "$FILE" "https://github.com/adyoull/riscos-crossdev/releases/download/v$VERSION/$NAME.tar.xz"
echo "$SHA256  $FILE" | shasum -a 256 -c -
[ -d "$WORK/gcc/$NAME" ] || tar -xJf "$FILE" -C "$WORK/gcc"

# A program in bin/ for each of the compiler's: all are tools/riscos/tool, which goes by the name it was started with.
cp "$ROOT/tools/riscos/tool" "$WORK/bin/tool"
echo "$WORK/gcc/$NAME" > "$WORK/bin/where"
for one in gcc g++ ar ranlib nm strip objdump size; do ln -sf tool "$WORK/bin/arm-riscos-gnueabihf-$one"; done
ln -sf tool "$WORK/bin/elf2aif"
echo "$VERSION" > "$WORK/built"
echo "the compiler is in $WORK"
