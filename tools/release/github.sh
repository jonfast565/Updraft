#!/usr/bin/env bash
# Puts a checked release on GitHub: github.sh draft | publish. A draft is seen only by those who may write to the repository, and makes no tag. release.sh runs it.
source "$(dirname "$0")/common.sh"
: "${VERSION:?run release.sh}" "${COMMIT:?run release.sh}" "${OUT:?run release.sh}" "${REPO:?run release.sh}" "${TAG:?run release.sh}"

files() { find "$OUT" -mindepth 2 -maxdepth 2 -type f ! -name commit; echo "$OUT/SHA256SUMS"; }
listed() { local f; while IFS= read -r f; do awk -v n="$(basename "$f")" '$2 == n' "$OUT/SHA256SUMS" | grep -q . || [ "$(basename "$f")" = SHA256SUMS ] || continue; echo "$f"; done; }

draft() {
  local list=() f name
  [ -s "$OUT/notes.md" ] || die "no notes: release.sh notes"
  while IFS= read -r f; do list+=("$f"); done < <(files | listed)
  { cat "$OUT/notes.md"; echo; cat "$OUT/downloads.md"; } > "$OUT/body.md"
  if gh release view "$TAG" --repo "$REPO" >/dev/null 2>&1; then
    gh release edit "$TAG" --repo "$REPO" --draft --target "$COMMIT" --title "Updraft $VERSION" --notes-file "$OUT/body.md" >/dev/null
    for name in $(gh release view "$TAG" --repo "$REPO" --json assets --jq '.assets[].name'); do gh release delete-asset "$TAG" "$name" --repo "$REPO" --yes; done
  else
    gh release create "$TAG" --repo "$REPO" --draft --target "$COMMIT" --title "Updraft $VERSION" --notes-file "$OUT/body.md" >/dev/null
  fi
  gh release upload "$TAG" --repo "$REPO" "${list[@]}"
  same
  say "The draft of $VERSION is on GitHub: $(gh release view "$TAG" --repo "$REPO" --json url --jq .url)"
  echo "Look at it, then: tools/release/release.sh publish"
}

# What GitHub has is what was checked here.
same() {
  local there here
  there="$(gh release view "$TAG" --repo "$REPO" --json assets --jq '.assets[] | select(.name != "SHA256SUMS") | "\(.digest | ltrimstr("sha256:"))  \(.name)"' | sort)"
  here="$(sort "$OUT/SHA256SUMS")"
  [ "$there" = "$here" ] || { diff <(echo "$here") <(echo "$there") >&2 || true; die "GitHub has other files than $OUT/SHA256SUMS"; }
}

publish() {
  [ "$(gh release view "$TAG" --repo "$REPO" --json isDraft,targetCommitish --jq '"\(.isDraft) \(.targetCommitish)"' 2>/dev/null)" = "true $COMMIT" ] || die "there is no draft of $VERSION from commit ${COMMIT:0:8}"
  same
  gh release edit "$TAG" --repo "$REPO" --draft=false --latest >/dev/null
  say "Released: $(gh release view "$TAG" --repo "$REPO" --json url --jq .url)"
}

case "${1:-}" in draft) draft ;; publish) publish ;; *) sed -n 2p "$0"; exit 2 ;; esac
