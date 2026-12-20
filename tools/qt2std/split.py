"""The split pass: cases that check std code against the Qt code it replaced keep Qt as their oracle, so they move
to a Qt-side suite in tests/parity before the type pass, which would otherwise turn the oracle into the code under
test. A parity case is one whose name says it matches Qt (PARITY). The backend file loses those cases, their _data
functions and whatever only they used; the parity file is the original with only those cases. Both must compile, or
nothing is written. A file with no parity case left is not touched, so the pass can be rerun."""
import os
import re
import subprocess

from clangtu import ClangTU, ci

PARITY = re.compile(r"(Qt|QUrl|QString|QSysInfo|QLocale|OldCode)")
# Cases that check against Qt without saying so in their name (reviewed by hand: their assertions compare with what
# a Qt API computes).
ORACLES = {
    "tests/base/tst_base_url.cpp": {"resolvesReferences"},
    "tests/base/tst_base_json.cpp": {"mutatedDocumentsNeverCrashAndRoundTrip"},
    "tests/base/tst_platform.cpp": {"machineIdIsUnchanged"},
    "tests/agent/tst_telemetry.cpp": {"telemetryEntryShape"},
    "tests/agent/tst_stored_values.cpp": {"pendingRecordsRoundTrip"},
    "tests/base/tst_base_xml.cpp": {"writtenTreesReadBackTheSame", "plistsAreWhatLaunchdReads"},   # QXmlStreamReader
    "tests/base/tst_base_crypto.cpp": {"legacyDigestsMatchQtAtEveryLength"},   # QCryptographicHash
    "tests/base/tst_apppaths.cpp": {"*"},       # against the QStandardPaths code it replaced
    "tests/fleet/tst_rule_parity.cpp": {"*"},   # against the Qt rule engine it replaced
    "tests/uds/tst_uds_strings_parity.cpp": {"compareValuesAgrees", "compareVersionsAgrees", "interpolationAgrees", "normalizePathAgrees"},
}
REG = re.compile(r"^[ \t]*UPDRAFT_(?:DATA_)?CASE\((\w+),\s*(\w+)\)[ \t]*\n", re.M)
SPECIAL = {"init", "cleanup", "initTestCase", "initTestCase_data", "cleanupTestCase", "main"}
PRUNABLE = (ci.CursorKind.CXX_METHOD, ci.CursorKind.FUNCTION_DECL, ci.CursorKind.FUNCTION_TEMPLATE,
            ci.CursorKind.VAR_DECL, ci.CursorKind.STRUCT_DECL, ci.CursorKind.CLASS_DECL, ci.CursorKind.TYPE_ALIAS_DECL,
            ci.CursorKind.TYPEDEF_DECL, ci.CursorKind.ENUM_DECL)


class Splitter:
    def __init__(self, root, report):
        self.root = root
        self.report = report
        ClangTU.setup(root)

    def parity_cases(self, rel, text):
        extra = ORACLES.get(rel, set())
        return [(c, f) for c, f in REG.findall(text) if PARITY.search(f) or f in extra or "*" in extra]

    def parity_path(self, path):
        p = os.path.join(self.root, "tests/parity", os.path.relpath(path, os.path.join(self.root, "tests")))
        return p[:-4] + "_qt.cpp"

    def before_split(self, rel, ppath):
        """The file as it was before its parity file was first made (so a second split starts from all its cases)."""
        prel = os.path.relpath(ppath, self.root)
        added = subprocess.run(["git", "log", "--diff-filter=A", "--format=%H", "--", prel], cwd=self.root,
                               capture_output=True, text=True).stdout.split()
        if not added:
            return None
        old = subprocess.run(["git", "show", f"{added[-1]}^:{rel}"], cwd=self.root, capture_output=True, text=True)
        return old.stdout if old.returncode == 0 else None

    def only_split_since(self, path, rel, before, ppath):
        """Whether both halves are still exactly what splitting `before` by the existing parity file's cases gives: a
        later edit to either (the type pass, a hand fix) would be lost by splitting again from `before`."""
        moved = {f for _, f in REG.findall(open(ppath).read())}
        regs = REG.findall(before)
        if not regs:
            return False
        suite = regs[0][0]
        rest = {f for c, f in regs if c == suite} - moved
        backend = Pruner(path, before, self.report).without(suite, moved) if rest else ""
        current = open(path).read() if os.path.exists(path) else ""
        parity = Pruner(path, before, self.report, as_path=ppath).without(suite, rest)
        parity = Includes.relocate(parity, path, ppath) if parity is not None else None
        if backend == current and parity == open(ppath).read():
            return True
        self.report.items.append(f"{rel}: a half changed since its split; move any further parity cases by hand")
        return False

    def split(self, path):
        """(backend_text, parity_path, parity_text) or None."""
        rel = os.path.relpath(path, self.root)
        text = open(path).read()
        ppath = self.parity_path(path)
        if os.path.exists(ppath):
            text = self.before_split(rel, ppath)
            if text is None:
                self.report.items.append(f"{rel}: has a parity file but no version from before the split")
                return None
            if not self.only_split_since(path, rel, text, ppath):
                return None
        cases = self.parity_cases(rel, text)
        if not cases:
            return None
        suite = cases[0][0]
        parity_names = {f for _, f in cases}
        all_names = {f for c, f in REG.findall(text) if c == suite}
        if not all_names - parity_names:
            backend = ""   # every case checks against Qt: the whole suite moves
        else:
            backend = Pruner(path, text, self.report).without(suite, parity_names)
        if backend == open(path).read() and os.path.exists(ppath):
            return None
        if backend is None:
            return None
        parity = Pruner(path, text, self.report, as_path=ppath).without(suite, all_names - parity_names)
        if parity is None:
            return None
        parity = Includes.relocate(parity, path, ppath)
        _, errors = ClangTU.parse(ppath, parity, flags_of=path)
        if errors:
            self.report.items.append(f"{rel}: parity half does not compile: {errors[0]}")
            return None
        return backend, ppath, parity


class ParityCMake:
    """Registers tests/parity/<area>/tst_x_qt.cpp as tst_x_qt: a copy of tst_x's add-test line and of the target_*
    and add_dependencies lines that follow it, on the parity source."""

    def __init__(self, root):
        self.path = os.path.join(root, "tests/CMakeLists.txt")

    def add(self, backend_rel, parity_rel):
        text = open(self.path).read()
        src = os.path.relpath(backend_rel, "tests")
        new_src = os.path.relpath(parity_rel, "tests")
        m = re.search(rf"^([ \t]*)updraft_add_test\((tst_\w+)\b([^\n]*?)\b{re.escape(src)}\b([^\n]*)\)\n", text, re.M)
        if m is None:
            return f"{backend_rel}: no updraft_add_test line names it"
        name = m.group(2)
        qt_name = name + "_qt"
        if re.search(rf"updraft_add_test\({qt_name}\b", text):
            return None
        flags = m.group(3)
        if "QT_APP" not in flags and "OWN_MAIN" not in flags:
            flags = flags.replace(" QT ", " QT QT_APP ") if " QT " in flags else " QT QT_APP" + flags
        line = f"{m.group(1)}updraft_add_test({qt_name}{flags}{new_src}{m.group(4)})\n"
        extra, end = [], m.end()
        for follow in re.finditer(rf"^[ \t]*(target_\w+|add_dependencies)\({name}\b[^\n]*\n", text[end:], re.M):
            if follow.start() != sum(len(x) for x in extra):
                break
            extra.append(follow.group(0))
        copies = "".join(x.replace(f"({name} ", f"({qt_name} ").replace(f"({name})", f"({qt_name})") for x in extra)
        at = end + sum(len(x) for x in extra)
        open(self.path, "w").write(text[:at] + line + copies + text[at:])
        return None

    def remove(self, backend_rel):
        """Drops tst_x (a suite that moved whole): its add-test line and the target_* / add_dependencies lines after it."""
        text = open(self.path).read()
        src = re.escape(os.path.relpath(backend_rel, "tests"))
        m = re.search(rf"^[ \t]*updraft_add_test\((tst_\w+)\b[^\n]*?\b{src}\b[^\n]*\)\n", text, re.M)
        if m is None:
            return
        name, end = m.group(1), m.end()
        while True:
            f = re.match(rf"[ \t]*(target_\w+|add_dependencies)\({name}\b[^\n]*\n", text[end:])
            if f is None:
                break
            end += f.end()
        open(self.path, "w").write(text[:m.start()] + text[end:])


class Includes:
    @staticmethod
    def relocate(text, old, new):
        """Quoted includes relative to the old file, rewritten relative to the new one."""
        od, nd = os.path.dirname(old), os.path.dirname(new)

        def fix(m):
            target = os.path.normpath(os.path.join(od, m.group(1)))
            if not os.path.exists(target):
                return m.group(0)
            return f'#include "{os.path.relpath(target, nd)}"'
        return re.sub(r'^#include "([^"]+)"', fix, text, flags=re.M)


class Pruner:
    """Removes the given cases (their registrations, methods and _data methods) from a suite file, then every
    definition in the file that nothing left refers to, until nothing more goes."""

    def __init__(self, path, text, report, as_path=None):
        self.path = path
        self.text = text
        self.report = report
        self.as_path = as_path

    def without(self, suite, names):
        text = REG.sub(lambda m: "" if m.group(1) == suite and m.group(2) in names else m.group(0), self.text)
        doomed = set(names) | {n + "_data" for n in names}
        for _ in range(8):
            tu, errors = ClangTU.parse(self.path, text)
            if errors:
                self.report.items.append(f"{os.path.relpath(self.path)}: split does not compile: {errors[0]}")
                return None
            spans = self.spans(tu, text, suite, doomed)
            if not spans:
                return text
            text = Cut.apply(text, spans)
            doomed = set()
        return text

    def spans(self, tu, text, suite, doomed):
        data = text.encode()
        refs, names = self.referenced(tu)
        out = []
        for cur in self.definitions(tu):
            name = cur.spelling
            if name in SPECIAL or (cur.semantic_parent is not None and cur.semantic_parent.spelling == suite
                                   and cur.kind == ci.CursorKind.CLASS_DECL):
                continue
            if cur.kind in (ci.CursorKind.CLASS_DECL, ci.CursorKind.STRUCT_DECL) and name == suite:
                continue
            gone = name in doomed and self.member_of(cur, suite)
            unused = cur.get_usr() not in refs and name not in names and not self.is_virtual(cur)
            if gone or unused:
                out.append(Cut.span(data, cur))
        return [s for s in out if s is not None]

    def definitions(self, tu):
        for cur in tu.cursor.walk_preorder():
            if cur.kind not in PRUNABLE or cur.location.file is None or cur.location.file.name != self.path:
                continue
            if cur.kind in (ci.CursorKind.CXX_METHOD, ci.CursorKind.FUNCTION_DECL, ci.CursorKind.FUNCTION_TEMPLATE) and not cur.is_definition():
                continue
            if cur.kind == ci.CursorKind.VAR_DECL and cur.semantic_parent is not None and cur.semantic_parent.kind in (
                    ci.CursorKind.FUNCTION_DECL, ci.CursorKind.CXX_METHOD, ci.CursorKind.FUNCTION_TEMPLATE, ci.CursorKind.LAMBDA_EXPR):
                continue
            if not self.at_scope(cur):
                continue
            yield cur

    @staticmethod
    def at_scope(cur):
        p = cur.semantic_parent
        return p is not None and p.kind in (ci.CursorKind.TRANSLATION_UNIT, ci.CursorKind.NAMESPACE,
                                             ci.CursorKind.CLASS_DECL, ci.CursorKind.STRUCT_DECL)

    @staticmethod
    def member_of(cur, suite):
        p = cur.semantic_parent
        return p is not None and p.spelling == suite

    @staticmethod
    def is_virtual(cur):
        return cur.kind == ci.CursorKind.CXX_METHOD and (cur.is_virtual_method() or "operator" in cur.spelling)

    def referenced(self, tu):
        """USRs of everything referred to in the file, other than a definition naming itself, and the names of
        overload sets and dependent calls (a template's calls are not resolved to one declaration)."""
        refs, names = set(), set()
        for cur in tu.cursor.walk_preorder():
            if cur.location.file is None or cur.location.file.name != self.path:
                continue
            if cur.kind in (ci.CursorKind.OVERLOADED_DECL_REF, ci.CursorKind.MEMBER_REF_EXPR, ci.CursorKind.DECL_REF_EXPR) and cur.referenced is None:
                names.add(cur.spelling)
            if cur.kind == ci.CursorKind.OVERLOADED_DECL_REF:
                names.add(cur.spelling)
            ref = cur.referenced
            if ref is None or ref == cur:
                continue
            if cur.kind in PRUNABLE and cur.is_definition():
                continue
            refs.add(ref.get_usr())
            names.add(ref.spelling)          # a call to a template names the instantiation, not the template
            if ref.kind == ci.CursorKind.CONSTRUCTOR or ref.kind == ci.CursorKind.DESTRUCTOR:
                refs.add(ref.semantic_parent.get_usr())
        return refs, names


class Cut:
    @staticmethod
    def span(data, cur):
        """The byte range of a definition: whole lines, with the comment lines just above it and a trailing ';'."""
        s, e = cur.extent.start.offset, cur.extent.end.offset
        if e <= s:
            return None
        rest = data[e:]
        m = re.match(rb"[ \t]*;", rest)
        if m:
            e += m.end()
        ls = data.rfind(b"\n", 0, s) + 1
        if data[ls:s].strip():
            return None                                  # shares its line with other code: leave it
        le = data.find(b"\n", e)
        le = len(data) if le == -1 else le + 1
        if data[e:le].strip():
            return None
        while ls > 0:
            prev = data.rfind(b"\n", 0, ls - 1) + 1
            if data[prev:ls].lstrip().startswith(b"//"):
                ls = prev
            else:
                break
        return ls, le

    @staticmethod
    def apply(text, spans):
        data = text.encode()
        keep, pos = [], 0
        for s, e in sorted(set(spans)):
            if s < pos:
                continue
            keep.append(data[pos:s])
            pos = e
        keep.append(data[pos:])
        return b"".join(keep).decode()
