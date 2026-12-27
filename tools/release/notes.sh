#!/usr/bin/env bash
# Has Claude Code write the notes of a release from its commit messages, into build/release/<version>/notes.md: read it and edit it before the draft.
# The commit messages go to Anthropic for that, no code. release.sh runs it. UPDRAFT_NOTES_MODEL names another model.
source "$(dirname "$0")/common.sh"
: "${VERSION:?run release.sh}" "${COMMIT:?run release.sh}" "${OUT:?run release.sh}"
command -v claude >/dev/null || die "Claude Code isn't installed: write $OUT/notes.md yourself"
mkdir -p "$OUT"
from="${SINCE:-$(git -C "$MAIN" describe --tags --abbrev=0 --match 'v[0-9]*' "$COMMIT^" 2>/dev/null || true)}"
if [ -n "$from" ]; then
  echo "What is new since $from"
  { echo "Version $VERSION. The commits since $from, newest first:"; echo; git -C "$MAIN" log --no-merges --format='- %s%n%w(0,2,2)%b' "$from..$COMMIT" | grep -v '^ *Co-Authored-By:'; } > "$OUT/notes-input.md"
else
  echo "The first release: what Updraft is"
  { echo "Version $VERSION, the first release. There is no older one to compare with, so say what Updraft can do instead of what changed: use only the section \`## What it does\`, with at most 15 bullets, and \`## Not tried yet\` if the material names such things."
    echo; git -C "$MAIN" show "$COMMIT:README.md" | sed -n '1,60p'; echo; git -C "$MAIN" show "$COMMIT:docs/versions.md"
    echo; echo "The latest commits:"; git -C "$MAIN" log --no-merges -60 --format='- %s' "$COMMIT"; } > "$OUT/notes-input.md"
fi
[ "$(grep -c '^- ' "$OUT/notes-input.md")" -gt 0 ] || die "there are no commits since $from"
# No tools, no settings, no memory of this project: it only turns one text into another.
(cd "$(mktemp -d)" && env -u CLAUDECODE claude -p --model "${UPDRAFT_NOTES_MODEL:-opus}" --tools "" --strict-mcp-config --setting-sources "" --no-session-persistence \
  --system-prompt "$(cat "$HERE/notes-prompt.md")" < "$OUT/notes-input.md") > "$OUT/notes.new" || { cat "$OUT/notes.new" >&2; die "Claude wrote nothing"; }
[ "$(wc -c < "$OUT/notes.new")" -gt 200 ] && grep -q '^## ' "$OUT/notes.new" || { cat "$OUT/notes.new" >&2; die "that is no text for a release"; }
[ ! -f "$OUT/notes.md" ] || mv "$OUT/notes.md" "$OUT/notes.before.md"
mv "$OUT/notes.new" "$OUT/notes.md"
echo "Read and edit it: $OUT/notes.md"
