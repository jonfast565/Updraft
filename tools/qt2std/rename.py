"""The rename pass: moves code off a library that is going away by renaming what each name refers to (from libclang,
so an enum member or a string that spells the same word is left alone) and rewriting its includes, from the tables
below. A reference already renamed refers to something not in the tables, so a second run changes nothing."""
import re

from clangtu import ClangTU, ci


class RenamePass:
    # A class whose references (the type name, its static members' qualifier) get a new simple name in the same
    # namespace, and the header that declares it.
    CLASSES = {
        "updraft::Version": ("QtVersion", '"updraft/qt_convert/QtVersion.h"'),
    }
    # A function whose references (with their qualifier) are replaced by a new qualified name.
    FUNCTIONS = {
        "updraft::crypto::generateKeyPair": ("::updraft::test::QtKeys::generate", '"QtTestUtil.h"'),
    }
    # Headers that moved (None: dropped once nothing needs it).
    INCLUDES = {
        "updraft/core/QtJson.h": '"updraft/qt_convert/QtJson.h"',
        "updraft/core/QtText.h": '"updraft/qt_convert/QtText.h"',
        "updraft/core/QtTime.h": '"updraft/qt_convert/QtTime.h"',
        "updraft/core/Version.h": None,
        "updraft/core/Crypto.h": None,
    }
    KINDS = (ci.CursorKind.TYPE_REF, ci.CursorKind.DECL_REF_EXPR, ci.CursorKind.MEMBER_REF_EXPR,
             ci.CursorKind.USING_DECLARATION)

    def __init__(self, root, report):
        self.root, self.report = root, report

    @staticmethod
    def qualified(c):
        parts = []
        while c is not None and c.kind != ci.CursorKind.TRANSLATION_UNIT:
            if c.spelling:
                parts.append(c.spelling)
            c = c.semantic_parent
        return "::".join(reversed(parts))

    def owned(self, path):
        return path.startswith(self.root + "/") and "/build/" not in path and "/libs/core/" not in path

    def edits_of(self, tu):
        """{path: {(start, end): new text}} and {path: headers to include}, for the references in files we own."""
        edits, needs = {}, {}
        for c in tu.cursor.walk_preorder():
            if c.kind not in self.KINDS or c.location.file is None or not self.owned(c.location.file.name):
                continue
            ref = c.referenced
            if ref is None:
                continue
            target = self.target(c, ref)
            if target is None:
                continue
            path = c.location.file.name
            start, end, old, new, header = target
            edits.setdefault(path, {})[(start, end, old)] = new
            needs.setdefault(path, set()).add(header)
        return edits, needs

    def target(self, c, ref):
        e = c.extent
        if e.start.file is None or e.start.file.name != c.location.file.name:
            return None   # from a macro body: left for the report
        name = self.qualified(ref)
        if c.kind == ci.CursorKind.USING_DECLARATION and name in self.CLASSES:   # using updraft::Version;
            new, header = self.CLASSES[name]
            at = e.end.offset - len(ref.spelling)
            return at, e.end.offset, ref.spelling, new, header
        if c.kind == ci.CursorKind.TYPE_REF and ref.kind in (ci.CursorKind.CLASS_DECL, ci.CursorKind.STRUCT_DECL) \
                and name in self.CLASSES:
            new, header = self.CLASSES[name]
            return e.end.offset - len(ref.spelling), e.end.offset, ref.spelling, new, header
        if ref.kind == ci.CursorKind.FUNCTION_DECL and name in self.FUNCTIONS:
            new, header = self.FUNCTIONS[name]
            return e.start.offset, e.end.offset, ref.spelling, new, header
        return None

    def apply(self, path, text, edits, needs):
        data = text.encode()
        for (start, end, old), new in sorted(edits.items(), reverse=True):
            piece = data[start:end].decode()
            # A reference inside a macro's arguments can carry the macro's extent: only text that ends in the name
            # is rewritten (a qualifier before it goes with it).
            if old is not None and not (piece == old or (piece.endswith("::" + old) and re.fullmatch(r"[\w:]+", piece))):
                self.report.items.append(f"{self.rel(path)}: at {start}: expected {old}, found {piece}: left")
                continue
            data = data[:start] + new.encode() + data[end:]
        return self.includes(data.decode(), needs)

    def includes(self, text, needs):
        for old, new in self.INCLUDES.items():
            pat = re.compile(r'^#include "' + re.escape(old) + r'"[ \t]*\n', re.M)
            if pat.search(text):
                text = pat.sub(f"#include {new}\n" if new else "", text, count=1)
        for h in sorted(needs or ()):
            if f"#include {h}" not in text:
                text = RenamePass.add_include(text, h)
        return text

    @staticmethod
    def add_include(text, header):
        """After the last #include of the file's first block."""
        last = None
        for m in re.finditer(r'^#include [<"].*\n', text, re.M):
            if last is not None and m.start() > last.end() + 200:
                break
            last = m
        at = last.end() if last else 0
        return text[:at] + f"#include {header}\n" + text[at:]

    def rel(self, path):
        return path.replace(self.root + "/", "")

    def run(self, sources):
        """sources: .cpp / .mm files with a compile command; the headers they include are renamed with them."""
        ClangTU.setup(self.root)
        edits, needs = {}, {}
        for src in sources:
            tu, errors = ClangTU.parse(src)
            if errors:
                self.report.items.append(f"{self.rel(src)}: not parsed: {errors[0]}")
                continue
            for inc in tu.get_includes():   # an included header may need only its includes moved
                if self.owned(inc.include.name):
                    needs.setdefault(inc.include.name, set())
            e, n = self.edits_of(tu)
            for p, d in e.items():
                edits.setdefault(p, {}).update(d)
            for p, h in n.items():
                needs.setdefault(p, set()).update(h)
            needs.setdefault(src, set())
        out = {}
        for path in set(edits) | set(needs):
            text = open(path).read()
            new = self.apply(path, text, edits.get(path, {}), needs.get(path))
            if new != text:
                out[path] = new
            if "updraft/core/" in new:
                self.report.items.append(f"{self.rel(path)}: still includes a core header")
        return out
