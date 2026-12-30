#!/usr/bin/env bash
# Builds a version of Updraft for every platform on this Mac and puts it on GitHub (docs/releases.md):
#   release.sh                       notes, build, check and draft for the version on main; nothing if it is released already
#   release.sh build [PLATFORM...]   build those platforms, or all
#   release.sh check                 is everything there, from one commit, and may it be passed on?
#   release.sh notes                 have Claude write the notes, to read and edit
#   release.sh draft                 a draft of the release on GitHub, which only you see
#   release.sh publish               make that draft public
#   release.sh approve               approve it for the computers that keep Updraft up to date by themselves; asks first
#   release.sh status                what there is
#   release.sh renew                 everything that `approve` needs, for the next 90 days; asks for the main key
#   release.sh keys [publish]        the keys behind `approve`, made in windows, once
# Options, before or after:
#   --commit REF      not origin/main. A commit that isn't on main can be built and checked, not released
#   --without LIST    platforms to release without, with commas; the notes say so
#   --since REF       the notes tell what is new since then, not since the last release
#   --no-tests        build without running the tests
source "$(dirname "$0")/common.sh"
if [ "${1:-}" = keys ]; then shift; exec "$HERE/keys.sh" "$@"; fi

usage() { sed -n '2,17p' "$0"; exit "${1:-2}"; }

COMMAND="" REF=origin/main WITHOUT="${WITHOUT:-}" SINCE="${SINCE:-}" TESTS=1 ONLY=()
while [ $# -gt 0 ]; do
  case $1 in
    --commit|--without|--since)
      [ $# -ge 2 ] || usage
      case $1 in --commit) REF=$2 ;; --without) WITHOUT=$2 ;; *) SINCE=$2 ;; esac
      shift ;;
    --no-tests) TESTS="" ;;
    -h|--help) usage 0 ;;
    -*) usage ;;
    *) if [ -z "$COMMAND" ]; then COMMAND=$1; else is_platform "$1"; ONLY+=("$1"); fi ;;
  esac
  shift
done
WITHOUT="${WITHOUT//,/ }"
for p in $WITHOUT; do is_platform "$p"; done

git -C "$MAIN" fetch -q --tags origin
COMMIT="$(git -C "$MAIN" rev-parse --verify -q "$REF^{commit}")" || die "there is no commit $REF"
VERSION="$(version_of "$COMMIT")"
[ -n "$VERSION" ] || die "$REF has no version in cmake/UpdraftVersion.cmake"
TAG="v$VERSION"
OUT="$RELEASE/$VERSION"
export COMMIT VERSION TAG OUT TESTS WITHOUT SINCE

on_main() { git -C "$MAIN" merge-base --is-ancestor "$COMMIT" origin/main; }
released() { [ "$(gh release view "$TAG" --repo "$REPO" --json isDraft --jq .isDraft 2>/dev/null)" = false ]; }
wanted() { for p in $PLATFORMS; do case " $WITHOUT " in *" $p "*) ;; *) echo "$p" ;; esac; done; }
the_repo() { REPO="${UPDRAFT_REPO:-$(cd "$MAIN" && gh repo view --json nameWithOwner --jq .nameWithOwner)}"; export REPO; }

checkout() {
  mkdir -p "$RELEASE" "$WORK" "$LOGS"
  git -C "$MAIN" worktree prune
  [ -e "$SRC/.git" ] || git -C "$MAIN" worktree add -q --detach "$SRC" "$COMMIT"
  [ -z "$(git -C "$SRC" status --porcelain)" ] || die "somebody changed files in $SRC"
  git -C "$SRC" checkout -q --detach "$COMMIT"
  mkdir -p "$SRC/build"; [ -e "$SRC/build/dl" ] || { mkdir -p "$MAIN/build/dl"; ln -s "$MAIN/build/dl" "$SRC/build/dl"; }
}

# What the packager puts in front of an .exe. Every platform's build carries it, so it is made first, where their CMake looks for it.
plain_setup() {
  local tools="${WIN9X_TOOLCHAIN_DIR:-$MAIN/build/windows-toolchain}" at="$WORK/plain-setup"
  [ -x "$tools/prefix/bin/i686-w64-mingw32-g++" ] || die "no compiler for old Windows: run tools/win9x/build-toolchain.sh"
  WIN9X_TOOLCHAIN_DIR="$tools" cmake -S "$SRC/apps/updraft9x" -B "$at" -DUPDRAFT_WINDOWS31=OFF "-DCMAKE_TOOLCHAIN_FILE=$SRC/cmake/toolchains/windows9x.cmake" &&
    cmake --build "$at" --target plain-setup && mkdir -p "$SRC/build/win9x" && cp "$at/plain-setup.exe" "$SRC/build/win9x/"
}

script_of() { case $1 in mac-*) echo mac.sh ;; linux-*) echo linux.sh ;; windows-*) echo windows.sh ;; *) echo old-systems.sh ;; esac; }

build() {
  local p log failed="" list=("$@")
  [ $# -gt 0 ] || while IFS= read -r p; do list+=("$p"); done < <(wanted)
  checkout
  say "Updraft $VERSION from $(git -C "$MAIN" log -1 --format='%h %s' "$COMMIT" | cut -c1-90)"
  plain_setup >"$LOGS/$VERSION-plain-setup.log" 2>&1 || { tail -25 "$LOGS/$VERSION-plain-setup.log"; die "plain-setup.exe was not built"; }
  for p in "${list[@]}"; do
    if [ "$(cat "$OUT/$p/commit" 2>/dev/null)" = "$COMMIT" ]; then echo "$p: built already"; continue; fi
    log="$LOGS/$VERSION-$p.log"
    say "$p, since $(date +%H:%M); its log is $log"
    if "$HERE/$(script_of "$p")" "$p" >"$log" 2>&1; then echo "$p: built"; else echo "$p: FAILED"; tail -25 "$log"; failed="$failed $p"; fi
  done
  [ -z "$failed" ] || die "not built:$failed. Run it again: what is built stays"
}

check() {   # the root goes along, so that no build without it gets out
  UPDRAFT_HOME_ROOT="$(git -C "$MAIN" show "$COMMIT:cmake/UpdraftHome.cmake" | sed -nE 's/^ *set\(UPDRAFT_HOME_ROOT "([^"]*)".*/\1/p')" \
    python3 "$HERE/check.py" "$OUT" "$VERSION" "$COMMIT" $(wanted)
}

status() {
  local p
  echo "Version $VERSION, commit ${COMMIT:0:8}$(on_main || echo ', not on main')"
  for p in $PLATFORMS; do
    case "$(cat "$OUT/$p/commit" 2>/dev/null)" in
      "$COMMIT") echo "  $p: built" ;;
      "") echo "  $p: not built" ;;
      *) echo "  $p: built from another commit" ;;
    esac
  done
  if [ -f "$OUT/notes.md" ]; then echo "  notes: $OUT/notes.md"; else echo "  notes: none"; fi
  the_repo; if released; then echo "  GitHub: released"; elif gh release view "$TAG" --repo "$REPO" >/dev/null 2>&1; then echo "  GitHub: a draft"; else echo "  GitHub: nothing"; fi
  if [ -n "$(git -C "$MAIN" ls-remote --heads origin updates)" ]; then "$HERE/approve.sh" show || true; else echo "  approved: nothing yet"; fi
}

# A month ahead, whatever this was run for.
soon() {
  local at day; at="$(mktemp -d)"
  if git -C "$MAIN" fetch -q origin "+refs/heads/updates:refs/remotes/origin/updates" 2>/dev/null &&
    git -C "$MAIN" archive origin/updates | tar -x -C "$at" && [ -s "$at/channels.json" ]; then
    day="$(python3 "$HERE/approvals.py" ends "$at" 30 2>/dev/null || true)"
    [ -z "$day" ] || say "What is approved ends on $day. Renew it for 90 days: tools/release/release.sh renew"
  fi
  rm -rf "$at"
}

may_release() {
  on_main || die "commit ${COMMIT:0:8} isn't on main"
  the_repo
  if released; then die "$VERSION is released already. Raise the version in cmake/UpdraftVersion.cmake first (docs/versions.md)"; fi
}

{   # read as a whole before it runs: somebody may edit this file meanwhile
[ "$COMMAND" = renew ] || soon
case "${COMMAND:-all}" in
  build) build ${ONLY[@]+"${ONLY[@]}"} ;;
  check) check ;;
  notes) "$HERE/notes.sh" ;;
  draft) may_release; check; "$HERE/github.sh" draft ;;
  publish) may_release; "$HERE/github.sh" publish ;;
  approve) the_repo; released || die "$VERSION isn't released yet: release.sh publish"; check; "$HERE/approve.sh" ;;
  renew) the_repo; "$HERE/approve.sh" renew ;;
  status) status ;;
  all)
    the_repo
    if released; then echo "$VERSION is released already: nothing to do"; exit 0; fi
    may_release
    [ -f "$OUT/notes.md" ] || "$HERE/notes.sh"   # first: the builds take hours, and this shows at once when Claude isn't signed in
    build; check; "$HERE/github.sh" draft ;;
  *) usage ;;
esac
exit; }
