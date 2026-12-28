#!/usr/bin/env bash
# Approves a released version for the computers that keep Updraft up to date by themselves (docs/self-update.md): approve.sh [show]
#   show      only what is approved now, and until when
# It works in a copy of the branch `updates` and pushes that. The approval key is the one of `release.sh keys`, else the one saved on this Mac (updraftctl key). release.sh runs it.
source "$(dirname "$0")/common.sh"
: "${VERSION:?run release.sh}" "${COMMIT:?run release.sh}" "${OUT:?run release.sh}" "${REPO:?run release.sh}" "${TAG:?run release.sh}"
BRANCH=updates
CTL="${UPDRAFT_CTL:-$WORK/mac-arm64/apps/updraftctl/updraftctl}"
AT="$RELEASE/$BRANCH"
MANIFESTS="$OUT/manifests"

# The root that the programs of this version have built in: nothing else would be believed by them.
root() {
  local text; text="${UPDRAFT_HOME_ROOT:-$(git -C "$MAIN" show "$COMMIT:cmake/UpdraftHome.cmake" | sed -nE 's/^ *set\(UPDRAFT_HOME_ROOT "([^"]*)".*/\1/p')}"
  [ -n "$text" ] || die "this version has no root certificate built in (cmake/UpdraftHome.cmake): docs/releases.md, 'Once'"
  printf -- '-----BEGIN CERTIFICATE-----\n%s\n-----END CERTIFICATE-----\n' "$(fold -w 64 <<<"$text")" > "$RELEASE/root.pem"
}

copy() {
  git -C "$MAIN" fetch -q origin "+refs/heads/$BRANCH:refs/remotes/origin/$BRANCH" 2>/dev/null || die "there is no branch $BRANCH yet: docs/releases.md, 'Once'"
  git -C "$MAIN" worktree prune
  [ -e "$AT/.git" ] || git -C "$MAIN" worktree add -q --detach "$AT" "origin/$BRANCH"
  git -C "$AT" checkout -q --force --detach "origin/$BRANCH"
  git -C "$AT" clean -qfd
  [ -s "$AT/trust.json" ] && [ -s "$AT/trust.json.sig" ] || die "the branch $BRANCH has no trust file: docs/releases.md, 'Once'"
  export UPDRAFT_ROOT="$RELEASE/root.pem" UPDRAFT_TRUST="$AT/trust.json"
}

show() {
  say "Who may approve"; "$CTL" cert show "$AT/trust.json" || true
  say "What is approved"; "$CTL" policy show --file "$AT/channels.json" 2>/dev/null || echo "nothing yet"
}

file() { [ -f "$OUT/$1/$2" ] && printf '%s\n' "$OUT/$1/$2" || true; }

# One manifest over a product's files on every platform. Whatever fails here ends it all: a part left out would stay old unnoticed.
manifest() {   # product
  local product=$1 p system f spec args=()
  for p in $PLATFORMS; do
    case $p in mac-arm64) system=macos-arm64 ;; old-systems) continue ;; *) system=$p ;; esac
    f="$(file "$p" "$product-$VERSION-$system.upkg")"; [ -z "$f" ] || args+=("$f")
    f="$(file "$p" "Updraft-$VERSION-$p.msi")"; [ "$product" != updraft ] || [ -z "$f" ] || args+=(--windows-installer "$p=$f")
    f="$(file "$p" "$product-$VERSION-$system.dmg")"; [ -n "$f" ] || continue
    spec="$MANIFESTS/$product-$p.json"
    "$CTL" external add "$f" --type dmg --platform "$system" -o "$spec" >/dev/null || die "$f can't be published"
    args+=(--external "$spec")
  done
  [ ${#args[@]} -gt 0 ] || return 0
  "$CTL" release create "${args[@]}" --shared --out-dir "$MANIFESTS" --product "$product" --version "$VERSION" || die "$product: no manifest"
  products+=("$product")
}

grant() {   # package, name, more options: only once, and again when its repository changes
  local id=$1 name=$2; shift 2
  "$CTL" catalog --folder "$AT" show 2>/dev/null | grep -qE "^ *$id( |\$)" && return
  "$CTL" catalog --folder "$AT" grant "$id" --name "$name" --github "$REPO" "$@"
}

approve() {
  local product products=() answer
  rm -rf "$MANIFESTS"; mkdir -p "$MANIFESTS"
  say "Updraft $VERSION, for every computer that keeps itself up to date from $REPO:"
  awk '{ print "  " substr($1, 1, 12) "  " $2 }' "$OUT/SHA256SUMS"
  printf 'Approve these files? They install by themselves. Type yes: '; read -r answer || answer=""
  [ "$answer" = yes ] || die "nothing was approved"
  for product in updraft updraft-window updraft-fleet updraft-fleet-server; do manifest "$product"; done
  [ ${#products[@]} -gt 0 ] || die "there are no packages in $OUT"
  grant updraft "Updraft"
  grant updraft-window "Updraft window" --vendor-installer --listed off
  grant updraft-fleet "Updraft Fleet" --vendor-installer --summary "Looks after many computers"
  grant updraft-fleet-server "Updraft Fleet server" --listed off
  for product in "${products[@]}"; do "$CTL" policy promote "$product" "$VERSION" --file "$AT/channels.json"; done
  # The files first: a computer that hears of a version has to find it.
  gh release upload "$TAG" --repo "$REPO" --clobber "$MANIFESTS"/*.manifest.json "$MANIFESTS"/*.manifest.json.sig
  git -C "$AT" add -A
  git -C "$AT" -c commit.gpgsign=false commit -q -m "Updraft $VERSION is approved"
  git -C "$AT" push -q origin "HEAD:refs/heads/$BRANCH"
  say "Approved: Updraft $VERSION"
}

# The key that release.sh keys made, where there is one: this Mac's saved key may be that of another fleet.
if [ -z "${UPDRAFT_APPROVAL_KEY:-}" ] && command -v security >/dev/null; then
  UPDRAFT_APPROVAL_KEY="$(security find-generic-password -a owner -s "Updraft releases: approval key" -w 2>/dev/null || true)"
  if [ -n "$UPDRAFT_APPROVAL_KEY" ]; then export UPDRAFT_APPROVAL_KEY; else unset UPDRAFT_APPROVAL_KEY; fi
fi
root; copy
case "${1:-}" in show) show ;; "") approve; show ;; *) sed -n 2,4p "$0"; exit 2 ;; esac
