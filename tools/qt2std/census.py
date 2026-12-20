"""Counts how the backend test sources use Qt, by what each site refers to in the AST: (class, member) for
members, constructors and types. The result is the type pass's rule table in priority order."""
import collections
import os

from clangtu import ClangTU, ci


class Census:
    QT_DIRS = ("/Qt/", "QtCore.framework", "QtTest.framework", "QtNetwork.framework")

    def __init__(self, root, owned):
        self.root = root
        self.owned = owned            # absolute paths whose sites count (the converted sources)
        self.counts = collections.Counter()
        self.where = collections.defaultdict(list)

    @classmethod
    def is_qt(cls, cursor):
        loc = cursor.location.file
        return loc is not None and any(d in loc.name for d in cls.QT_DIRS)

    @staticmethod
    def owner(decl):
        parent = decl.semantic_parent
        return parent.spelling if parent is not None and parent.kind != ci.CursorKind.TRANSLATION_UNIT else ""

    def key(self, cur):
        ref = cur.referenced
        if ref is None or not self.is_qt(ref):
            return None
        if cur.kind in (ci.CursorKind.TYPE_REF, ci.CursorKind.TEMPLATE_REF):
            return ("type", ref.spelling.replace("class ", ""), "")
        if cur.kind == ci.CursorKind.MEMBER_REF_EXPR or (cur.kind == ci.CursorKind.DECL_REF_EXPR and self.owner(ref)):
            return ("member", self.owner(ref), ref.spelling)
        if cur.kind == ci.CursorKind.CALL_EXPR and ref.kind == ci.CursorKind.CONSTRUCTOR:
            return ("ctor", self.owner(ref), "")
        if cur.kind == ci.CursorKind.DECL_REF_EXPR:
            return ("free", "", ref.spelling)
        if cur.kind == ci.CursorKind.MACRO_INSTANTIATION:
            return ("macro", "", cur.spelling)
        return None

    def visit(self, tu):
        seen = set()
        for cur in tu.cursor.walk_preorder():
            f = cur.location.file
            if f is None or f.name not in self.owned:
                continue
            k = self.key(cur)
            if k is None:
                continue
            site = (f.name, cur.location.line, cur.location.column, k)
            if site in seen:
                continue
            seen.add(site)
            self.counts[k] += 1
            if len(self.where[k]) < 3:
                self.where[k].append(f"{os.path.relpath(f.name, self.root)}:{cur.location.line}")

    def report(self, out, limit=400):
        total = sum(self.counts.values())
        acc = 0
        for k, n in self.counts.most_common(limit):
            acc += n
            out.write(f"{n:6d} {100 * acc / total:5.1f}%  {k[0]:6s} {k[1]}::{k[2]}  {' '.join(self.where[k])}\n")
        out.write(f"{total} sites, {len(self.counts)} distinct\n")
