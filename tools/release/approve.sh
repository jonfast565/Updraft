#!/usr/bin/env bash
# Approves a released version for the computers that keep Updraft up to date by themselves (docs/self-update.md): approve.sh [show|renew]
#   show      only what is approved now, and until when
#   renew     the approval key, the policy and the grants for the next 90 days. It asks for the main key's file
# It works in a copy of the branch `updates` and pushes that. The approval key is the one of `release.sh keys`, else the one saved on this Mac (updraftctl key). release.sh runs it.
source "$(dirname "$0")/common.sh"
: "${VERSION:?run release.sh}" "${COMMIT:?run release.sh}" "${OUT:?run release.sh}" "${REPO:?run release.sh}" "${TAG:?run release.sh}"
BRANCH=updates
the_ctl
AT="$RELEASE/$BRANCH"
MANIFESTS="$OUT/manifests"

# The root that the programs of this version have built in: nothing else would be believed by them.
root() {
  local text; text="${UPDRAFT_HOME_ROOT:-$(git -C "$MAIN" show "$COMMIT:cmake/UpdraftHome.cmake" | sed -nE 's/^ *set\(UPDRAFT_HOME_ROOT "([^"]*)".*/\1/p')}"
  [ -n "$text" ] || die "this version has no root certificate built in (cmake/UpdraftHome.cmake): docs/releases.md, 'Once'"
  printf -- '-----BEGIN CERTIFICATE-----\n%s\n-----END CERTIFICATE-----\n' "$(fold -w 64 <<<"$text")" > "$RELEASE/root.pem"
}

renewed() { [ -s "$KEYS/trust.json" ] && python3 "$HERE/approvals.py" newer "$KEYS/trust.json" "$AT/trust.json"; }

copy() {
  git -C "$MAIN" fetch -q origin "+refs/heads/$BRANCH:refs/remotes/origin/$BRANCH" 2>/dev/null || die "there is no branch $BRANCH yet: docs/releases.md, 'Once'"
  git -C "$MAIN" worktree prune
  [ -e "$AT/.git" ] || git -C "$MAIN" worktree add -q --detach "$AT" "origin/$BRANCH"
  git -C "$AT" checkout -q --force --detach "origin/$BRANCH"
  git -C "$AT" clean -qfd
  [ -s "$AT/trust.json" ] && [ -s "$AT/trust.json.sig" ] || die "the branch $BRANCH has no trust file: docs/releases.md, 'Once'"
  if renewed; then cp "$KEYS/trust.json" "$KEYS/trust.json.sig" "$AT/"; fi   # a renewal that was not published yet
  export UPDRAFT_ROOT="$RELEASE/root.pem" UPDRAFT_TRUST="$AT/trust.json"
}

show() {
  say "Who may approve"; "$CTL" cert show "$AT/trust.json" || true
  say "What is approved"; "$CTL" policy show --file "$AT/channels.json" 2>/dev/null || { echo "nothing yet"; return 0; }
  echo "All of it ends on $(python3 "$HERE/approvals.py" ends "$AT"). Before that: release.sh renew"
}

file() { [ -f "$OUT/$1/$2" ] && printf '%s\n' "$OUT/$1/$2" || true; }

# The clients of old systems keep themselves up to date with the same release. They know of no window or console of their own.
old_systems() {
  local f p found=0
  for p in $OLD_PLATFORMS; do
    f="$(file old-systems "updraft-$VERSION-$p.upkg")"; [ -n "$f" ] || die "updraft-$VERSION-$p.upkg is missing: $p would stay old"
    args+=("$f")
  done
  for p in $PLATFORMS; do
    f="$(file "$p" "Updraft-$VERSION-windows-2000-to-8.1.msi")"; [ -n "$f" ] && [ "$found" = 0 ] || continue
    args+=(--windows-installer "windowsnt-x86=$f"); found=1
  done
  [ "$found" = 1 ] || die "the .msi for Windows 2000 to 8.1 is missing: what came by it would stay old"
}

# One manifest over a product's files on every platform. Whatever fails here ends it all: a part left out would stay old unnoticed.
manifest() {   # product
  local product=$1 p system arch f spec args=()
  for p in $PLATFORMS; do
    case $p in mac-arm64) system=macos-arm64 ;; old-systems) continue ;; *) system=$p ;; esac
    case $p in *-arm64) arch=arm64 ;; *) arch=amd64 ;; esac
    f="$(file "$p" "$product-$VERSION-$system.upkg")"; [ -z "$f" ] || args+=("$f")
    f="$(file "$p" "Updraft-$VERSION-$p.msi")"; [ "$product" != updraft ] || [ -z "$f" ] || args+=(--windows-installer "$p=$f")
    f="$(file "$p" "updraft-agent_${VERSION}_$arch.deb")"
    [ "$product" != updraft ] || [ -z "$f" ] || args+=(--linux-installer "$p=$f")
    f="$(file "$p" "$product-$VERSION-$system.dmg")"; [ -n "$f" ] || continue
    spec="$MANIFESTS/$product-$p.json"
    "$CTL" external add "$f" --type dmg --platform "$system" -o "$spec" >/dev/null || die "$f can't be published"
    args+=(--external "$spec")
  done
  if [ "$product" = updraft ]; then old_systems; fi
  [ ${#args[@]} -gt 0 ] || return 0
  "$CTL" release create "${args[@]}" --shared --out-dir "$MANIFESTS" --product "$product" --version "$VERSION" || die "$product: no manifest"
  products+=("$product")
}

grant() {   # package, name, more options: once for each approval key, and again when its repository changes
  local id=$1 name=$2 vendor=""; shift 2
  case " $* " in *" --vendor-installer "*) vendor=vendor ;; esac
  if python3 "$HERE/approvals.py" granted "$AT" "$id" "$REPO" $vendor; then return; fi
  "$CTL" catalog --folder "$AT" grant "$id" --name "$name" --github "$REPO" "$@"
}

grants() {   # after the policy: its approval says which key counts
  grant updraft "Updraft"
  grant updraft-window "Updraft window" --vendor-installer --listed off
  grant updraft-fleet "Updraft Fleet" --vendor-installer --summary "Looks after many computers"
  grant updraft-fleet-server "Updraft Fleet server" --listed off
}

push() {   # message. Nothing goes out that a computer would refuse
  local file
  for file in trust.json channels.json catalog.json; do
    "$CTL" verify "$AT/$file" --root "$RELEASE/root.pem" --trust "$AT/trust.json" >/dev/null || die "$file would not count: nothing was published"
  done
  git -C "$AT" add -A
  git -C "$AT" -c commit.gpgsign=false commit -q -m "$1"
  git -C "$AT" push -q origin "HEAD:refs/heads/$BRANCH"
}

# The manifests of what is approved, as files here: the main key's owner says that they stay good. Changed ones are left out by updraftctl.
kept() {
  local product version when at file to="$RELEASE/renewal"
  rm -rf "$to"; mkdir -p "$to"
  while read -r product version when; do
    at="$to/$version"; file="$product.manifest.json"; mkdir -p "$at"
    if [ -s "$RELEASE/$version/manifests/$file.sig" ]; then cp "$RELEASE/$version/manifests/$file" "$RELEASE/$version/manifests/$file.sig" "$at/"
    elif ! gh release download "v$version" --repo "$REPO" --dir "$at" --pattern "$file" --pattern "$file.sig" --clobber >&2 || [ ! -s "$at/$file.sig" ]; then
      [ "$when" = before ] || die "the approval of $product $version can't be read, so it would end: nothing was changed"
      echo "note: $product $version is not renewed: its approval can't be read" >&2
      continue
    fi
    echo "$at/$file"
  done < <(python3 "$HERE/approvals.py" versions "$AT")
}

renew() {
  local file list=() found
  [ -s "$AT/channels.json" ] || die "nothing is approved yet: release.sh approve"
  if renewed_before; then say "The key was renewed already. Going on from there"
  else
    found="$(kept)" || exit 1
    while IFS= read -r file; do [ -z "$file" ] || list+=("$file"); done <<<"$found"
    "$HERE/keys.sh" renew "$AT" ${list[@]+"${list[@]}"}
    cp "$KEYS/trust.json" "$KEYS/trust.json.sig" "$AT/"
  fi
  the_key
  "$CTL" policy approve-again --file "$AT/channels.json"
  "$CTL" catalog --folder "$AT" approve-again
  grants
  push "Renewed until $(python3 "$HERE/approvals.py" ends "$AT")"
  say "Renewed until $(python3 "$HERE/approvals.py" ends "$AT")"
}

renewed_before() { ! git -C "$AT" diff --quiet -- trust.json; }

approve() {
  local product products=() answer
  rm -rf "$MANIFESTS"; mkdir -p "$MANIFESTS"
  say "Updraft $VERSION, for every computer that keeps itself up to date from $REPO:"
  awk '{ print "  " substr($1, 1, 12) "  " $2 }' "$OUT/SHA256SUMS"
  printf 'Approve these files? They install by themselves. Type yes: '; read -r answer || answer=""
  [ "$answer" = yes ] || die "nothing was approved"
  for product in updraft updraft-window updraft-fleet updraft-fleet-server; do manifest "$product"; done
  [ ${#products[@]} -gt 0 ] || die "there are no packages in $OUT"
  for product in "${products[@]}"; do "$CTL" policy promote "$product" "$VERSION" --file "$AT/channels.json"; done
  grants
  # The files first: a computer that hears of a version has to find it.
  gh release upload "$TAG" --repo "$REPO" --clobber "$MANIFESTS"/*.manifest.json "$MANIFESTS"/*.manifest.json.sig
  push "Updraft $VERSION is approved"
  say "Approved: Updraft $VERSION"
}

# The key that release.sh keys made, where there is one: this Mac's saved key may be that of another fleet.
GIVEN="${UPDRAFT_APPROVAL_KEY:-}"
the_key() {
  [ -z "$GIVEN" ] && command -v security >/dev/null || return 0
  UPDRAFT_APPROVAL_KEY="$(security find-generic-password -a owner -s "$KEYCHAIN_ITEM" -w 2>/dev/null || true)"
  if [ -n "$UPDRAFT_APPROVAL_KEY" ]; then export UPDRAFT_APPROVAL_KEY; else unset UPDRAFT_APPROVAL_KEY; fi
}

the_key; root; copy
case "${1:-}" in show) show ;; "") approve; show ;; renew) renew; show ;; *) sed -n 2,5p "$0"; exit 2 ;; esac
