#!/usr/bin/env bash
# Publishes the test package for the old clients (test-package/install.uds) as versions 1.0.0, 2.0.0 and 3.0.0, which fails.
#   CTL=<updraftctl> tools/oldsystems/make-test-package.sh PLATFORM KEY UPDATES WORK [FILE]...
# FILEs go into the package too. PRODUCT= names it otherwise than "package". No version is promoted.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
PLATFORM=$1 KEY=$2 UPDATES=$3 WORK=$4; shift 4
case $PLATFORM in windows*) system=WINDOWS ending=bat;; macosx*) system=MACOSX ending=sh;; macos9*) system=MACOS9 ending=applescript;; esac
for v in 1 2 3; do
  at="$WORK/payload$v"; mkdir -p "$at/Help"
  echo "help" > "$at/Help/Read Me.txt"; echo "version $v" > "$at/program.txt"
  [ $v != 1 ] || echo old > "$at/only in one.txt"
  case $ending in
    bat) printf '@echo off\r\necho %%1 > proof.txt\r\n' > "$at/proof.bat";;
    sh) printf '#!/bin/sh\necho "$1" > proof.txt\n' > "$at/proof.sh";;
    applescript) printf 'return 0\n' > "$at/proof.applescript";;
  esac
  for f in "$@"; do cp "$f" "$at/"; done
  fails=(); [ $v != 3 ] || fails=(-D FAILS=1)
  "$CTL" package "$HERE/test-package/install.uds" -p "$PLATFORM" --payload "$at" -D "VERSION=$v.0.0" -D "$system=1" -D "PRODUCT=${PRODUCT:-package}" ${fails[@]+"${fails[@]}"} -o "$WORK/package-$v.upkg" >/dev/null
  "$CTL" release create "$WORK/package-$v.upkg" --key "$KEY" --to "dir:$UPDATES" >/dev/null
done
