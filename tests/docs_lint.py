#!/usr/bin/env python3
"""Keeps README.md and docs/ whole: links and their #sections lead somewhere, the README stays short and names every guide.

A guide that nothing links is one that nobody finds, and a README that grows is one that nobody reads or keeps right."""
import pathlib
import re
import sys
import urllib.parse

MOST_LINES = 150
FENCE = re.compile(r"^\s*(```|~~~)")
CODE = re.compile(r"(`+).+?\1")
LINK = re.compile(r"\[(?:[^\[\]]|\[[^\]]*\])*\]\(([^()\s]+(?:\([^()]*\))?)\)")
HEADING = re.compile(r"^#{1,6}\s+(.*?)\s*#*$")
ANCHOR = re.compile(r'<a\s+(?:id|name)="([^"]+)"')


def prose(path):
    """The lines outside of code blocks, with their numbers."""
    fenced = False
    for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        if FENCE.match(line):
            fenced = not fenced
        elif not fenced:
            yield number, line


def slug(heading):
    """The name GitHub gives a heading."""
    text = re.sub(r"\[([^\]]*)\]\([^)]*\)", r"\1", heading).replace("`", "")
    return re.sub(r"[^\w\- ]", "", text.lower()).replace(" ", "-")


def sections(path):
    found, seen = set(), {}
    for _, line in prose(path):
        found.update(ANCHOR.findall(line))
        heading = HEADING.match(line)
        if heading:
            name = slug(heading.group(1))
            again = seen.get(name, 0)
            seen[name] = again + 1
            found.add(f"{name}-{again}" if again else name)
    return found


def links(path):
    for number, line in prose(path):
        for target in LINK.findall(CODE.sub("", line)):
            if not re.match(r"[a-z][a-z0-9+.-]*:", target):
                yield number, urllib.parse.unquote(target)


def wrong(path):
    """What is wrong with the links of one file, and the files it names."""
    faults, named = [], set()
    for number, target in links(path):
        name, _, section = target.partition("#")
        file = (path.parent / name).resolve() if name else path.resolve()
        named.add(file)
        if not file.exists():
            faults.append((number, f"{target}: there is no such file"))
        elif section and file.suffix == ".md" and section not in sections(file):
            faults.append((number, f"{target}: {file.name} has no such section"))
    return faults, named


def main(root):
    readme = root / "README.md"
    guides = sorted((root / "docs").glob("*.md"))
    problems = []
    for path in [readme, root / "CLAUDE.md", *guides]:
        faults, named = wrong(path)
        problems += [f"{path.relative_to(root)}:{number}: {text}" for number, text in faults]
        if path == readme:
            problems += [f"README.md doesn't link docs/{g.name}: put it under Guides" for g in guides if g.resolve() not in named]
    lines = len(readme.read_text(encoding="utf-8").splitlines())
    if lines > MOST_LINES:
        problems.append(f"README.md has {lines} lines, {MOST_LINES} are the most: what is more goes into a guide")
    print("\n".join(problems) or f"{len(guides)} guides, every link leads somewhere")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main(pathlib.Path(sys.argv[1]).resolve()))
