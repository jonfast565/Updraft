#!/usr/bin/env bash
# Makes the folder that goes to old Macs, build/macosx/Updraft for Mac OS X:
#   x86_64     64-bit Intel, Mac OS X 10.9 and later, with this Mac's Xcode. SDK= names an older SDK if the newest cannot.
#   ppc-i386   PowerPC and 32-bit Intel, 10.4 to 10.8, with GCC and Apple's old SDK (cmake/toolchains/macosx-old.cmake);
#              left out while MACOSX_OLD_TOOLS and MACOSX_OLD_SDK are not set.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
HERE="$ROOT/apps/updraft-macosx"
OUT="$ROOT/build/macosx"
TO="$OUT/Updraft for Mac OS X"
JOBS=${JOBS:-6}

build() {   # name, CMake options...
  local at="$OUT/$1"; shift
  cmake -S "$HERE" -B "$at" "$@" >/dev/null && cmake --build "$at" -j "$JOBS" >"$at/build.log" 2>&1 || { tail -20 "$at/build.log" >&2; return 1; }
}

rm -rf "$TO"; mkdir -p "$TO/x86_64"
build x86_64 -DCMAKE_OSX_ARCHITECTURES=x86_64 -DCMAKE_OSX_DEPLOYMENT_TARGET=10.9 ${SDK:+-DCMAKE_OSX_SYSROOT="$SDK"}
cp -R "$OUT/x86_64/updraft-client" "$OUT/x86_64/roots.pem" "$OUT/x86_64/Updraft.app" "$OUT/x86_64/Updraft Screen.app" "$TO/x86_64/"

if [ -n "${MACOSX_OLD_TOOLS:-}" ] && [ -n "${MACOSX_OLD_SDK:-}" ]; then
  for t in powerpc i686; do build "$t" -DCMAKE_TOOLCHAIN_FILE="$ROOT/cmake/toolchains/macosx-old.cmake" -DMACOSX_OLD_TARGET=$t-apple-darwin8; done
  mkdir -p "$TO/ppc-i386"; cp -R "$OUT/powerpc/roots.pem" "$OUT/powerpc/Updraft.app" "$OUT/powerpc/Updraft Screen.app" "$TO/ppc-i386/"
  for f in updraft-client Updraft.app/Contents/MacOS/Updraft "Updraft Screen.app/Contents/MacOS/Updraft Screen"; do lipo -create "$OUT/powerpc/$f" "$OUT/i686/$f" -output "$TO/ppc-i386/$f"; done
else
  echo "Without PowerPC and 32-bit Intel (10.4 to 10.8): MACOSX_OLD_TOOLS and MACOSX_OLD_SDK are not set"
fi
cp "$HERE/setup/setup.sh" "$HERE/setup/com.updraft.client.plist" "$TO/"
echo "$TO"
