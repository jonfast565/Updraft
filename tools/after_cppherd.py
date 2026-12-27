# Runs once, after the first `cppherd fix` of this repository (see before_cppherd.py): what names files that have moved.
import json
import os
import re
import sys
import textwrap

root = sys.argv[1]
SKIP = {"build", ".git", ".claude", ".vm", "node_modules"}
KINDS = (".md", ".py", ".sh", ".cmake", ".txt", ".yml", ".cpp", ".h", ".mm")


def edit(path, change):
    full = os.path.join(root, path)
    before = open(full).read()
    after = change(before)
    assert after != before, path
    open(full, "w").write(after)


def suites():
    """tst_key_ring.cpp is TstKeyRing.cpp now."""
    names = {}
    kept = set()   # a main() stays where it was
    for folder, folders, files in os.walk(os.path.join(root, "tests")):
        folders[:] = [f for f in folders if f not in SKIP]
        names.update({f.lower().replace("_", ""): f for f in files if f.startswith("Tst")})
        kept.update(f for f in files if f.startswith("tst_"))
    return names, kept


def rename():
    known, kept = suites()
    for folder, folders, files in os.walk(root):
        folders[:] = [f for f in folders if f not in SKIP]
        for file in files:
            path = os.path.join(folder, file)
            if not file.endswith(KINDS) or os.path.islink(path) or file in ("before_cppherd.py", "after_cppherd.py"):
                continue
            text = open(path, errors="surrogateescape").read()
            now = re.sub(r"\btst_\w+\.(?:cpp|mm)\b", lambda m: m[0] if m[0] in kept else known.get(m[0].lower().replace("_", ""), m[0]), text)
            if now != text:
                open(path, "w", errors="surrogateescape").write(now)


rename()
# Qemu.h is no header of Qt.
edit("tests/qt_free_lint.cmake", lambda s: s.replace('#include \\"Q|#include \\"Gui', '#include \\"Q(t|uick)|#include \\"Gui'))
MOVED = '''    ("libs/accounts/src/KeySet.cpp", "", "OpenID Connect"),
    ("libs/model/src/InstallerSpec.cpp", "signer ", "code signature: a field of the manifest"),
    ("libs/rollout/src/Reader.cpp", "signed: ", "the name of a field"),
    ("apps/updraftctl/AppBuild.cpp", "signing step", "code signature"),
    ("apps/updraftctl/ExternalCommand.cpp", "", "code signature"),
    ("apps/updraftctl/Tools.cpp", "--sign-cmd", "code signature"),
'''
edit("tests/words_lint.py", lambda s: s.replace('    # A check of bytes failed, or', MOVED + '    # A check of bytes failed, or', 1))


def wayland(s):
    s = s.replace("linux/PortalTypes.h", "linux/PortalFacts.h")
    s = s.replace("/src/tests/desk/wayland/desk.cpp", "/src/tests/desk/wayland/desk.cpp /src/tests/desk/wayland/Harness.cpp")
    parts = " ".join(f"$L/{name}.cpp" for name in ("Append", "Bus", "BusMessage", "EisInput", "Fd", "Layout", "PortalFacts", "PortalStream"))
    return s.replace("$L/Bus.cpp $L/EisInput.cpp $L/PortalTypes.cpp", parts)


edit("tests/desk/wayland/build.sh", wayland)


def describe():
    """Headers whose class has no comment: what header_descriptions.json says goes into the box."""
    table = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "header_descriptions.json")))
    row = re.compile(r"^// \| Description: (?:The (?:class|enum)|What belongs to) \w+ *\|\n", re.M)
    left = []

    for path, said in table.items():
        full = os.path.join(root, path)
        text = open(full).read() if os.path.exists(full) else ""
        lines = textwrap.wrap(said, 83, break_long_words=False, break_on_hyphens=False)
        rows = "".join(f"// | {'Description:' if i == 0 else '':<13}{line:<83} |\n" for i, line in enumerate(lines))
        now, count = row.subn(lambda _: rows, text, count=1)

        if count:
            open(full, "w").write(now)
        else:
            left.append(path)

    print(f"{len(table) - len(left)} descriptions written.", *(f"Not used: {path}" for path in left), sep="\n")


describe()
