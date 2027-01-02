#!/usr/bin/env python3
"""Keeps the help (help/*.md) in step with the windows.

What is bold in an article is the name of something on the screen, so it has to be a text of the windows; and the wording rules of words_lint.py hold for articles, too.
That links, pictures and the contents are whole is checked by tst_help_book, which reads the book as the programs do."""
import pathlib
import re
import sys

import words_lint

TEXT = re.compile(r'\b(?:tr|qsTr|QT_TR_NOOP|QT_TRANSLATE_NOOP|QCoreApplication::translate)\(\s*(?:"[^"\n]*"\s*,\s*)?"((?:[^"\\\n]|\\.)*)"')
BOLD = re.compile(r"\*\*(.+?)\*\*")
WINDOWS = ("libs/fleet_ui", "libs/fleet_forms", "libs/console_core", "libs/session_ui", "libs/catalog_ui", "libs/people_ui",
           "libs/ui", "libs/ui_style", "libs/quick_style", "libs/packager_ui", "libs/ide_ui", "libs/settings_ui", "libs/software_ui", "libs/help_ui", "libs/code_edit",
           "libs/setup_ui", "apps/updraft", "apps/updraft-fleet")
SETTINGS = "libs/settings/src"   # their names are plain texts there
UNSEEN = re.compile(r'\b(?:Accessible\.\w+|name|about):\s*qsTr\("[^"]*"\)(?!,\s*glyph)')   # for screen readers only: nobody finds a button by it
LITERAL = re.compile(r'"((?:[^"\\\n]|\\.)*)"')


def shown(root):
    found = set()
    for folder in WINDOWS:
        for path in (root / folder).rglob("*"):
            if path.suffix in {".cpp", ".h", ".qml", ".mm"}:
                text = path.read_text(encoding="utf-8", errors="replace")
                found.update(TEXT.findall(UNSEEN.sub("", text) if path.suffix == ".qml" else text))
    for path in (root / SETTINGS).glob("*.cpp"):
        found.update(LITERAL.findall(path.read_text(encoding="utf-8", errors="replace")))
    return found


OLD = ("apps/updraft9x/window/window.rc", "apps/updraft-macosx/window/MainMenu.mm", "apps/updraft-macos9/src/updraft.r", "apps/updraft-riscos/src/MainWindow.cpp", "libs/legacy/src/Contents.cpp", "libs/legacy/src/Questions.cpp", "libs/legacy/src/SettingsBook.cpp", "libs/legacy/src/engine/ClientEngine.cpp", "libs/legacy/src/engine/Restarts.cpp", "libs/settings/src/SettingWords.cpp")


def shown_on_old(root):
    """The texts of the old clients' windows, without the marks of keys: "&Check Now\\tF5" is Check Now."""
    found = set()
    for name in OLD:
        for text in LITERAL.findall((root / name).read_text(encoding="utf-8")):
            found.add(re.sub(r"\\t.*", "", text).replace("&", "").replace(r"\$C9", "...").rstrip(":"))
    return found


def topics_asked(root):
    """The articles that windows open by name: a bubble's More, and the steps of a new fleet."""
    for folder in WINDOWS:
        for path in sorted((root / folder).rglob("*.qml")):
            for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
                for name in re.findall(r'\barticle: "([^"]+)"', line):
                    yield f"{path.relative_to(root).as_posix()}:{number}", name


def misses(root):
    for where, name in topics_asked(root):
        if not (root / "help" / f"{name}.md").is_file():
            yield f"{where}: there is no article {name}"
    texts = shown(root)
    old = shown_on_old(root)
    patterns = [re.compile(re.sub(r"%\d", ".+", re.escape(text).replace("\\%", "%"))) for text in texts if "%" in text and len(re.sub(r"%\d", "", text)) > 3]
    for path in sorted((root / "help").rglob("*.md")):
        for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
            where = f"{path.relative_to(root).as_posix()}:{number}"
            if path.parent.name == "old":
                if not line.isascii():
                    yield f"{where}: old systems show plain ASCII only"
                yield from (f"{where}: no old window says “{name}”" for name in BOLD.findall(line) if name not in old)
                continue
            for name in BOLD.findall(line):
                if name not in texts and not any(pattern.fullmatch(name) for pattern in patterns):
                    yield f"{where}: no window says “{name}”"
            if re.search(r"…\*\*\.", line):
                yield f"{where}: a full stop after “…”"
            if words_lint.WORD.search(words_lint.SIGN_IN.sub("", line)):
                yield f"{where}: say approve or deny: {line}"


if __name__ == "__main__":
    found = list(misses(pathlib.Path(sys.argv[1])))
    print("\n".join(found))
    sys.exit(1 if found else 0)
