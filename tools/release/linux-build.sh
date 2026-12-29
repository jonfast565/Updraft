#!/bin/bash
# In the container of linux.Dockerfile: /src is the source, /build a volume that stays, /out takes the results. VERSION, TESTS and EMULATED come along.
set -euo pipefail
# Docker's disk has a size of its own, and everything else that runs in Docker is on it: never fill it.
free="$(df -BG --output=avail /build | tail -1 | tr -dc 0-9)"
need=$([ -n "${TESTS:-}" ] && echo 6 || echo 3)
[ "$free" -ge "$need" ] || { echo "error: Docker's disk has $free GB free, $need are needed. 'docker system df' shows what takes the space" >&2; exit 1; }
cmake -S /src -B /build -G Ninja -DCMAKE_BUILD_TYPE=Release -DUPDRAFT_NEEDS_PLAIN_SETUP=ON "-DUPDRAFT_BUILD_TESTS=$([ -n "${TESTS:-}" ] && echo ON || echo OFF)" \
  ${MAINTAINER:+"-DUPDRAFT_PACKAGE_MAINTAINER=$MAINTAINER"}
rm -f /build/*.upkg /build/*.deb /build/Updraft-Setup-*
if [ -n "${TESTS:-}" ]; then
  cmake --build /build
  useradd -m tester 2>/dev/null || true   # some tests want somebody who is not root, whose files nobody else may change: Debian's mask lets the group
  chown -R tester /build
  export QT_QPA_PLATFORM=offscreen
  run() { su tester -c "umask 022; cd /tmp; $1"; }
  apart=""
  if [ -n "${EMULATED:-}" ]; then
    # Rosetta says that a program was started which isn't there, and names itself as the program of every process: seven cases
    # can't pass under it. The rest of their suites runs here, and all of them on Arm.
    apart="|^tst_(base_process|own_parts|agent_from_10)$"
    run "/build/tests/tst_base_process -tce='*findsProgramsInPath,*reportsThePidOnceStarted,*workingDirStderrCapAndDetached'"
    run "/build/tests/tst_own_parts -tce='*anOpenOneWaits,*theWindowComesBack,*aServerThatDoesNotStayUpGoesBack'"
    run "/build/tests/tst_agent --first=10 --last=12 -tce='*healthCheckThatCannotStartRollsBack'"
  fi
  run "ctest --test-dir /build -E 'native$apart' -j$(( $(nproc) / 2 )) --output-on-failure --timeout 600"
  chown -R root /build
fi
cmake --build /build --target updraft_release_packages updraft_agent_deb
cp /build/Updraft-Setup-"$VERSION"-* /build/*-"$VERSION"-*.upkg /build/updraft-agent_"$VERSION"_*.deb /out/
