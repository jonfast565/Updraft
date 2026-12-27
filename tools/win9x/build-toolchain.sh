#!/usr/bin/env bash
# Builds the cross-compiler for programs that run from Windows 3.1 and NT 3.1 on (docs/old-systems.md) under build/windows-toolchain
# of the main checkout, where all its worktrees find it.
#
# Homebrew's and the distributions' MinGW cannot be used: their C++ library needs the universal C runtime and calls that
# Windows 95 does not have. This one targets CRTDLL.DLL, which all of them have, and a 386, and has threads off: libstdc++'s own locks need
# TryEnterCriticalSection, which Windows 95 lacks, and updraft9x is single-threaded.
#
# Usage: tools/win9x/build-toolchain.sh [binutils|headers|gcc|crt|libs]...     (no stage named: all, in order)
# Needs gmp, mpfr and libmpc (Homebrew, or set GMP_PREFIX), curl, make. JOBS=n limits the parallel compilers.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
SHARED="$(cd "$ROOT" && dirname "$(git rev-parse --path-format=absolute --git-common-dir)")"
WORK="${WIN9X_TOOLCHAIN_DIR:-$SHARED/build/windows-toolchain}"
PREFIX="$WORK/prefix"
TARGET=i686-w64-mingw32
JOBS="${JOBS:-$(( $(getconf _NPROCESSORS_ONLN) * 5 / 8 ))}"
GMP_PREFIX="${GMP_PREFIX:-$(brew --prefix 2>/dev/null || echo /usr)}"

# name  sha256  url
SOURCES="
binutils-2.40.tar.xz 0f8a4c272d7f17f369ded10a4aca28b8e304828e95526da482b0ccc4dfc9d8e1 https://ftp.gnu.org/gnu/binutils/binutils-2.40.tar.xz
gcc-13.1.0.tar.xz 61d684f0aa5e76ac6585ad8898a2427aade8979ed5e7f85492286c4dfc13ee86 https://ftp.gnu.org/gnu/gcc/gcc-13.1.0/gcc-13.1.0.tar.xz
mingw-w64-v13.0.0.tar.bz2 5afe822af5c4edbf67daaf45eec61d538f49eef6b19524de64897c6b95828caf https://downloads.sourceforge.net/project/mingw-w64/mingw-w64/mingw-w64-release/mingw-w64-v13.0.0.tar.bz2
"
PATCHES="$ROOT/tools/win9x/patches"

export PATH="$PREFIX/bin:$PATH"

die() { echo "error: $*" >&2; exit 1; }

fetch() {   # name: download once, always check the pinned hash, unpack and patch once
  local name=$1 sha url dir
  read -r sha url < <(echo "$SOURCES" | awk -v n="$name" '$1 == n { print $2, $3 }')
  dir="$WORK/src/${name%.tar.*}"
  mkdir -p "$WORK/dl" "$WORK/src"
  [ -f "$WORK/dl/$name" ] || { curl -fsSL --retry 2 -o "$WORK/dl/$name.part" "$url" && mv "$WORK/dl/$name.part" "$WORK/dl/$name"; }
  echo "$sha  $WORK/dl/$name" | shasum -a 256 -c - >/dev/null || die "$name does not match its pinned SHA-256"
  [ -f "$dir/.unpacked" ] && return
  rm -rf "$dir"
  tar -xf "$WORK/dl/$name" -C "$WORK/src"
  for p in "$PATCHES/${name%.tar.*}"-*.patch; do
    [ -f "$p" ] && { echo "patch $(basename "$p")"; patch -s -p1 -d "$dir" < "$p"; }
  done
  touch "$dir/.unpacked"
}

# Runs a build step quietly; the end of its log is shown only when it fails.
step() {
  local log="$WORK/log/$1.log"; shift
  mkdir -p "$WORK/log"
  "$@" >"$log" 2>&1 || { grep -nE "error:|Error [0-9]|undefined" "$log" | head -25 >&2; tail -5 "$log" >&2; die "see $log"; }
}

configure() {   # build-dir source-dir args...
  mkdir -p "$1"
  [ -f "$1/Makefile" ] || (cd "$1" && "$2/configure" "${@:3}")
}

stage_binutils() {
  fetch binutils-2.40.tar.xz
  local b="$WORK/obj/binutils"
  step binutils-configure configure "$b" "$WORK/src/binutils-2.40" --prefix="$PREFIX" --target=$TARGET --disable-multilib --disable-nls \
    --disable-gprofng --disable-werror --with-system-zlib
  step binutils-make make -C "$b" -j"$JOBS" MAKEINFO=true
  step binutils-install make -C "$b" install MAKEINFO=true
}

MINGW_OPTIONS=(--host=$TARGET --prefix="$PREFIX/$TARGET" --with-default-msvcrt=crtdll --with-default-win32-winnt=0x0400)

stage_headers() {
  fetch mingw-w64-v13.0.0.tar.bz2
  local b="$WORK/obj/headers"
  step headers-configure configure "$b" "$WORK/src/mingw-w64-v13.0.0/mingw-w64-headers" "${MINGW_OPTIONS[@]}"
  step headers-install make -C "$b" install
  ln -sfn "$TARGET" "$PREFIX/mingw"   # where a GCC with a sysroot looks for them
}

stage_gcc() {
  fetch gcc-13.1.0.tar.xz
  local b="$WORK/obj/gcc"
  step gcc-configure configure "$b" "$WORK/src/gcc-13.1.0" --prefix="$PREFIX" --target=$TARGET --with-sysroot="$PREFIX" \
    --with-arch=i386 --with-tune=i486 --enable-languages=c,c++ --disable-threads --disable-shared --disable-multilib --disable-nls \
    --disable-sjlj-exceptions --with-dwarf2 --disable-lto --disable-plugin --disable-libssp --disable-libquadmath --disable-libgomp \
    --disable-libatomic --disable-libstdcxx-pch --disable-libstdcxx-filesystem-ts --with-libstdcxx-zoneinfo=no --with-system-zlib \
    --with-gmp="$GMP_PREFIX" --with-mpfr="$GMP_PREFIX" --with-mpc="$GMP_PREFIX" --without-isl --without-zstd
  step gcc-make make -C "$b" -j"$JOBS" all-gcc MAKEINFO=true
  step gcc-install make -C "$b" install-gcc MAKEINFO=true
}

stage_crt() {
  fetch mingw-w64-v13.0.0.tar.bz2
  local b="$WORK/obj/crt"
  step crt-configure configure "$b" "$WORK/src/mingw-w64-v13.0.0/mingw-w64-crt" "${MINGW_OPTIONS[@]}" --enable-lib32 --disable-lib64
  step crt-make make -C "$b" -j"$JOBS"
  step crt-install make -C "$b" install
  local lib="$PREFIX/$TARGET/lib"
  $TARGET-gcc -O2 -c "$ROOT/tools/win9x/sync386.c" -o "$b/sync386.o"
  $TARGET-ar r "$lib/libmingw32.a" "$b/sync386.o"
}

stage_libs() {
  local b="$WORK/obj/gcc"
  step libs-make make -C "$b" -j"$JOBS" MAKEINFO=true
  step libs-install make -C "$b" install MAKEINFO=true
}

[ $# -gt 0 ] || set -- binutils headers gcc crt libs
for s in "$@"; do
  declare -F "stage_$s" >/dev/null || die "no stage '$s'"
  start=$(date +%s)
  "stage_$s"
  echo "$s: done in $(( $(date +%s) - start )) s"
done
