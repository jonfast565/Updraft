# Runs once, after the first `cppherd fix` of this repository (see before_cppherd.py): what names files that have moved.
import os
import re
import sys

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
    for folder, folders, files in os.walk(os.path.join(root, "tests")):
        folders[:] = [f for f in folders if f not in SKIP]
        names.update({f.lower().replace("_", ""): f for f in files if f.startswith("Tst")})
    return names


def rename():
    known = suites()
    for folder, folders, files in os.walk(root):
        folders[:] = [f for f in folders if f not in SKIP]
        for file in files:
            path = os.path.join(folder, file)
            if not file.endswith(KINDS) or os.path.islink(path) or file in ("before_cppherd.py", "after_cppherd.py"):
                continue
            text = open(path, errors="surrogateescape").read()
            now = re.sub(r"\btst_\w+\.(?:cpp|mm)\b", lambda m: known.get(m[0].lower().replace("_", ""), m[0]), text)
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
