#!/usr/bin/env bash
# The two keys behind Updraft's own updates, made in windows, once (docs/releases.md): keys.sh [create|renew|publish]
#   create    the main key (the root) goes to a place that the person chooses, never to stay on this Mac; the approval key into this Mac's keychain
#   renew     a new approval key for the next 90 days. It asks for the main key's file. `release.sh renew` runs it, with a copy of the branch
#             and the manifests that have to stay good
#   publish   puts who may approve on the branch `updates`
# The approval key is kept apart from those of people's own fleets (updraftctl key), so that neither takes the other's place.
source "$(dirname "$0")/common.sh"
umask 077
ITEM="$KEYCHAIN_ITEM"
KEEP="$KEYS"
FILE="Updraft main key.txt"
the_ctl

window() { osascript - "$@" 2>/dev/null; }
tell() {   # text, the button that goes on, the other one or nothing: fails for the other one
  window "$@" <<'S'
on run {what, goes, other}
  tell me to activate
  if other is "" then
    display dialog what with title "Updraft" buttons {goes} default button goes
  else
    display dialog what with title "Updraft" buttons {other, goes} default button goes cancel button other
  end if
end run
S
}
folder() {
  window "$1" <<'S'
on run {what}
  tell me to activate
  POSIX path of (choose folder with prompt what)
end run
S
}
key_file() {
  window "$1" <<'S'
on run {what}
  tell me to activate
  POSIX path of (choose file with prompt what)
end run
S
}
stop() { DONE=1; undo; tell "$1" "OK" "" >/dev/null || true; die "$1"; }

saved() { security find-generic-password -a "$1" -s "$ITEM" -w 2>/dev/null; }
save() {   # account, file with the key. It goes in over standard input: arguments can be seen by others
  printf 'add-generic-password -U -a "%s" -s "%s" -w "%s"\n' "$1" "$ITEM" "$(cat "$2")" | security -i >/dev/null 2>&1
  [ "$(saved "$1")" = "$(cat "$2")" ]
}

COPIES=() ADDED="" DONE=""
undo() {
  local f
  for f in ${COPIES[@]+"${COPIES[@]}"}; do rm -f "$f"; done
  [ -z "$ADDED" ] || security delete-generic-password -a owner -s "$ITEM" >/dev/null 2>&1 || true
  COPIES=() ADDED=""
}
trap '[ -n "$DONE" ] || undo; [ -z "${AT:-}" ] || rm -rf "$AT"' EXIT

place() {   # prompt: a folder that has no main key yet
  local to
  while :; do
    to="$(folder "$1")" || return 1
    to="${to%/}"
    if [ -e "$to/$FILE" ]; then tell "There is a main key in that folder already. Choose another one." "Choose Again" "Cancel" >/dev/null || return 1; continue; fi
    [ "$(stat -f %d "$to")" != "$(stat -f %d "$HOME")" ] && break
    tell "That folder is on this Mac. If the Mac is lost or broken into, so is the main key. A USB stick is safer." "Choose Again" "Use It Anyway" >/dev/null || break
  done
  printf '%s\n' "$to"
}

copy_to() {   # folder
  cp "$AT/root.key" "$1/$FILE" && COPIES+=("$1/$FILE") && cmp -s "$AT/root.key" "$1/$FILE"
}

request() {   # makes $AT/owner.key and $AT/owner.csr, and says the fingerprint: made here a moment ago, so nobody has to compare it
  "$CTL" cert request owner --key-out "$AT/owner.key" --out "$AT/owner.csr" | grep -oE '\b[0-9a-f]{64}\b' | head -1
}

keep() { mkdir -p "$KEEP"; cp "$AT/root.pem" "$AT/trust.json" "$AT/trust.json.sig" "$KEEP/"; }

create() {
  local to second print
  [ -z "$(saved owner)" ] || stop "The keys for Updraft's updates are on this Mac already."
  tell "This makes the keys for Updraft's own updates. Computers then install only what you approved.

You choose where to keep the main key. A USB stick is best. You need it again in 90 days." "Create" "Cancel" >/dev/null || die "nothing was made"
  to="$(place "Where to keep the main key?")" || die "nothing was made"
  AT="$(mktemp -d)"
  "$CTL" cert root "Updraft" --out "$AT/root.pem" --key-out "$AT/root.key" >/dev/null || stop "The keys could not be made."
  print="$(request)"; [ -n "$print" ] || stop "The keys could not be made."
  "$CTL" cert issue "$AT/owner.csr" --may policy,release,software,grant --fingerprint "$print" --root "$AT/root.pem" --root-key "$AT/root.key" \
    --trust "$AT/trust.json" >/dev/null || stop "The keys could not be made."
  copy_to "$to" || stop "The main key could not be saved there. Nothing was made."
  ADDED=1; save owner "$AT/owner.key" || stop "The keychain did not take the approval key. Nothing was made."
  keep || stop "The keys could not be saved. Nothing was made."
  DONE=1   # from here on nothing is taken back
  if tell "The main key is saved. Keep a second copy somewhere else, too: without it, updates end after 90 days." "Save a Copy" "Later" >/dev/null; then
    if second="$(place "Where to keep the second copy?")"; then copy_to "$second" || tell "The second copy could not be saved there." "OK" "" >/dev/null || true; fi
  fi
  tell "Done. Put the main key away safely.

Anyone who has it decides what Updraft installs." "OK" "" >/dev/null || true
  say "Made. What is public is in $KEEP"
}

renew() {   # a copy of the branch `updates`, then manifests
  local file print from="${1:-}"
  [ -n "$from" ] || die "run release.sh renew"
  shift
  [ -s "$KEEP/root.pem" ] && [ -s "$from/trust.json" ] || stop "There are no keys to renew on this Mac."
  tell "This renews everything for 90 days: your approval key, what you approved, and what may be installed. You need the main key." "Choose Main Key…" "Cancel" >/dev/null || die "nothing was changed"
  file="$(key_file "Choose ${FILE}")" || die "nothing was changed"
  AT="$(mktemp -d)"; cp "$KEEP/root.pem" "$from/trust.json" "$from/trust.json.sig" "$AT/"
  python3 "$HERE/approvals.py" round "$AT" "$@" > "$AT/round.json" || stop "What is approved can't be read. Nothing was changed."
  print="$(request)"; [ -n "$print" ] || stop "The key could not be renewed. Nothing was changed."
  "$CTL" cert renew "$AT/owner.csr" --fingerprint "$print" --root "$AT/root.pem" --root-key "$file" \
      --round "$AT/round.json" --out "$AT/answer.json" >/dev/null \
    || stop "That is not the main key, or it could not be read. Nothing was changed."
  python3 "$HERE/approvals.py" answer "$AT/answer.json" "$AT" "$@" || stop "A release is not what you approved. Nothing was changed."
  DONE=1; save owner "$AT/owner.key" || stop "The keychain did not take the new key. Nothing was changed."
  keep
  tell "Your approval key is good for another 90 days, and the rest is renewed now. Put the main key away again." "OK" "" >/dev/null || true
}

publish() {
  [ -s "$KEEP/trust.json" ] && [ -s "$KEEP/trust.json.sig" ] || die "there are no keys yet: release.sh keys"
  local at="$RELEASE/updates" there
  git -C "$MAIN" worktree prune
  there="$(git -C "$MAIN" ls-remote --heads origin updates)" || die "origin can't be reached"
  [ -e "$at/.git" ] || git -C "$MAIN" worktree add -q --detach "$at" HEAD
  if [ -n "$there" ]; then
    git -C "$MAIN" fetch -q origin "+refs/heads/updates:refs/remotes/origin/updates"
    git -C "$at" checkout -q --force --detach origin/updates; git -C "$at" clean -qfd
  else   # a branch of its own, with nothing of the source in it
    git -C "$at" checkout -q --detach "$(git -C "$at" -c commit.gpgsign=false commit-tree -m "Updates" "$(git -C "$at" mktree </dev/null)")"
  fi
  cp "$KEEP/trust.json" "$KEEP/trust.json.sig" "$at/"
  git -C "$at" add trust.json trust.json.sig
  if git -C "$at" diff --cached --quiet; then say "The branch updates says so already"; return; fi
  git -C "$at" -c commit.gpgsign=false commit -q -m "Who may approve"
  git -C "$at" push -q origin HEAD:refs/heads/updates
  say "The branch updates says who may approve"
}

case "${1:-create}" in create) create ;; renew) shift; renew "$@" ;; publish) publish ;; *) sed -n 2,6p "$0"; exit 2 ;; esac
