# Shared by the scripts of tools/release; they source it. Everything they make is in build/release of the main checkout:
#   src/                 the commit that is released, a git worktree of its own: what other sessions have open here never gets into a release
#   work/<platform>/     build folders. They stay, so that the next release is quick
#   <version>/<platform>/  the files of a release, and `commit`, the commit they were built from
#   logs/                what the builds said
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
MAIN="$(cd "$(dirname "$(cd "$HERE" && git rev-parse --path-format=absolute --git-common-dir)")" && pwd)"
RELEASE="${UPDRAFT_RELEASE_DIR:-$MAIN/build/release}"
SRC="$RELEASE/src"
WORK="$RELEASE/work"
LOGS="$RELEASE/logs"
PLATFORMS="mac-arm64 linux-arm64 linux-x64 windows-arm64 windows-x64 old-systems"
OLD_PLATFORMS="windows9x-x86 windowsnt-x86 macos9-ppc macos9-m68k macosx-x86 riscos-arm"   # each with an updraft-<version>-<platform>.upkg

KEYCHAIN_ITEM="Updraft releases: approval key"
KEYS="$RELEASE/keys"   # what is public of the keys: root.pem, trust.json, trust.json.sig

say() { printf '\033[1m%s\033[0m\n' "$*"; }
die() { echo "error: $*" >&2; exit 1; }
is_platform() { case " $PLATFORMS " in *" $1 "*) ;; *) die "$1 is no platform. There are: $PLATFORMS" ;; esac; }

version_of() {   # commit
  git -C "$MAIN" show "$1:cmake/UpdraftVersion.cmake" | sed -nE 's/^set\(UPDRAFT_RELEASE ([0-9]+\.[0-9]+\.[0-9]+)\)$/\1/p'
}

the_ctl() {   # the updraftctl of the last build, else the installed one
  CTL="${UPDRAFT_CTL:-$WORK/mac-arm64/apps/updraftctl/updraftctl}"
  [ -x "$CTL" ] || CTL="/Applications/Updraft Fleet.app/Contents/MacOS/updraftctl"
}

room() {   # GiB that must be free
  local free; free=$(df -g "$MAIN" | awk 'NR == 2 { print $4 }')
  [ "$free" -ge "$1" ] || die "only $free GiB are free, and this needs $1"
}

# The files of a platform go to a folder beside its place first: a build that fails leaves nothing that looks finished.
deliver() {   # platform, then the files
  local to="$RELEASE/$VERSION/$1" platform=$1 f; shift
  rm -rf "$to.new"; mkdir -p "$to.new"
  for f in "$@"; do [ -f "$f" ] || die "$platform: $f was not made"; cp -p "$f" "$to.new/"; done
  echo "$COMMIT" > "$to.new/commit"
  rm -rf "$to"; mv "$to.new" "$to"
}
