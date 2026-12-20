"""The type pass: rewrites Qt types and calls in a test source to standard C++ and base, deciding each site by what
the AST says it refers to (rules.py has the table). A file is written only when the rewritten text parses with no
errors, so a file the rules cannot finish stays as it was and is reported with what is missing; adding rules and
running again on that file picks it up."""
import collections
import os
import re

from clangtu import ClangTU, ci
from cxxscan import Source
from rules import Rules


class Hit:
    """A node a rule rewrites: [start, end) in the file's bytes."""

    def __init__(self, cursor, start, end, rule):
        self.cursor, self.start, self.end, self.rule = cursor, start, end, rule


class Macro:
    """A macro instantiation in the file: the whole range and the ranges of its arguments."""

    def __init__(self, name, start, end, args):
        self.name, self.start, self.end, self.args = name, start, end, args

    def inside_args(self, s, e):
        return any(a <= s and e <= b for a, b in self.args)


class Context:
    """What a rule sees: rendered text of sub-expressions, the call's parts, and the includes it needs."""

    def __init__(self, conv):
        self.conv = conv
        self.includes = set()

    def text(self, cur_or_range):
        s, e = cur_or_range if isinstance(cur_or_range, tuple) else self.conv.range(cur_or_range)
        return self.conv.render(s, e)

    def raw(self, cur):
        s, e = self.conv.range(cur)
        return self.conv.data[s:e].decode()

    def parent(self, cur):
        """The nearest enclosing node that is not an implicit wrapper."""
        p = self.conv.parent(cur)
        while p is not None and p.kind in (ci.CursorKind.UNEXPOSED_EXPR,) and self.conv.range(p) == self.conv.range(cur):
            p = self.conv.parent(p)
        return p

    def is_statement(self, cur):
        p = self.parent(cur)
        return p is not None and p.kind == ci.CursorKind.COMPOUND_STMT

    def need(self, header):
        self.includes.add(header)

    @staticmethod
    def member_ref(call):
        for c in call.get_children():
            if c.kind == ci.CursorKind.MEMBER_REF_EXPR:
                return c
            if c.kind == ci.CursorKind.UNEXPOSED_EXPR:
                for g in c.get_children():
                    if g.kind == ci.CursorKind.MEMBER_REF_EXPR:
                        return g
        return None

    def receiver(self, call):
        """The object a member call is on, or None for an implicit this."""
        m = call if call.kind == ci.CursorKind.MEMBER_REF_EXPR else self.member_ref(call)
        if m is None:
            return None
        kids = [c for c in m.get_children() if self.conv.written(c)]
        return kids[0] if kids else None

    def recv(self, call):
        r = self.receiver(call)
        return self.text(r) if r is not None else None

    def arrow(self, call):
        r = self.receiver(call)
        if r is None:
            return "."
        _, e = self.conv.range(r)
        rest = self.conv.data[e:e + 8].decode(errors="replace").lstrip()
        return "->" if rest.startswith("->") else "."

    def args(self, call):
        return [a for a in call.get_arguments() if self.conv.written(a)]

    def arg_texts(self, call):
        return [self.text(a) for a in self.args(call)]

    @staticmethod
    def type_of(cur):
        t = cur.type.get_canonical()
        while t.kind in (ci.TypeKind.LVALUEREFERENCE, ci.TypeKind.RVALUEREFERENCE):
            t = t.get_pointee()
        return t.spelling.replace("const ", "").replace("volatile ", "").strip()

    def is_text(self, cur):
        """True for an expression that is a QString or QByteArray (or, after conversion, a std::string)."""
        t = self.type_of(cur)
        return t in ("QString", "QByteArray", "std::string", "std::basic_string<char>") or t.startswith("const char")


class Converter:
    def __init__(self, path, tu, report):
        self.path = path
        self.tu = tu
        self.report = report
        self.data = open(path, "rb").read()
        self.src = Source(self.data.decode())
        self.macros = self.find_macros()
        self.hits = []
        self.missing = collections.Counter()
        self.ctx = Context(self)
        self.stack = []
        self.parents = {}

    def range(self, cur):
        return cur.extent.start.offset, cur.extent.end.offset

    def in_file(self, cur):
        f = cur.extent.start.file
        return f is not None and f.name == self.path and cur.extent.end.file is not None and cur.extent.end.file.name == self.path

    def written(self, cur):
        """A node whose text is in the file as written: not from a macro body or a default argument."""
        if not self.in_file(cur):
            return False
        s, e = self.range(cur)
        if e <= s:
            return False
        for m in self.macros:
            if e <= m.start or s >= m.end:
                continue                          # no overlap
            if s <= m.start and m.end <= e and not (s == m.start and e == m.end):
                continue                          # contains the whole instantiation
            if m.inside_args(s, e):
                continue
            return False
        return True

    def find_macros(self):
        out = []
        text = self.src.text
        bstart = self.char_to_byte()
        for cur in self.tu.cursor.get_children():
            if cur.kind != ci.CursorKind.MACRO_INSTANTIATION or not self.in_file(cur):
                continue
            s, e = self.range(cur)
            cs = self.byte_to_char(s)
            ce = self.byte_to_char(e)
            args = []
            lp = text.find("(", cs + len(cur.spelling), ce + 1)
            function_like = ce > cs + len(cur.spelling)
            if function_like and lp != -1 and text[cs + len(cur.spelling):lp].strip() == "":
                rp = self.src.match(lp)
                if rp is not None:
                    parts = self.src.split_args(lp, rp)
                    args = [(bstart[a], bstart[b]) for a, b in parts]
                    e = bstart[rp + 1]
            out.append(Macro(cur.spelling, s, e, args))
        return out

    def char_to_byte(self):
        table, pos = [], 0
        for ch in self.src.text:
            table.append(pos)
            pos += len(ch.encode())
        table.append(pos)
        return table

    def byte_to_char(self, b):
        if not hasattr(self, "_b2c"):
            self._b2c = {v: i for i, v in enumerate(self.char_to_byte())}
        return self._b2c[b]

    def parent(self, cur):
        return self.parents.get(cur.hash)

    def collect(self):
        seen = {}
        todo = [self.tu.cursor]
        while todo:
            c = todo.pop()
            for k in c.get_children():
                self.parents.setdefault(k.hash, c)
                todo.append(k)
        for m in self.macros:
            rule = Rules.macro(m.name)
            if rule is not None:
                seen[(m.start, m.end)] = Hit(m, m.start, m.end, rule)
        for cur in self.tu.cursor.walk_preorder():
            if not self.written(cur):
                continue
            rule = Rules.find(self.ctx, cur)
            if rule is None:
                k = Rules.qt_key(cur)
                if k is not None:
                    self.missing[k] += 1
                continue
            key = self.range(cur)
            if key not in seen:
                seen[key] = Hit(cur, key[0], key[1], rule)
        self.hits = sorted(seen.values(), key=lambda h: (h.start, -h.end))

    def render(self, s, e):
        out, pos, last_end = [], s, s
        for h in self.hits:
            if h.start < s or h.end > e or h.start < last_end:
                continue
            if (h.start, h.end) == (s, e) and h in self.stack:
                continue
            out.append(self.data[pos:h.start].decode())
            self.stack.append(h)
            try:
                text = h.rule(self.ctx, h.cursor)
            finally:
                self.stack.pop()
            out.append(text if text is not None else self.data[h.start:h.end].decode())
            pos = last_end = h.end
        out.append(self.data[pos:e].decode())
        return "".join(out)

    def run(self):
        self.collect()
        return self.render(0, len(self.data))


class Report:
    def __init__(self):
        self.items = []


class Pool:
    """A process pool for libclang work, made once and kept for the run."""
    _pool = None

    @classmethod
    def map(cls, fn, jobs):
        if len(jobs) <= 1:
            return [fn(j) for j in jobs]
        if cls._pool is None:
            import multiprocessing
            cls._pool = multiprocessing.get_context("spawn").Pool(max(1, (os.cpu_count() or 2) - 1))
        return cls._pool.map(fn, jobs, chunksize=1)


class TypePass:
    """Converts a set of sources and the helper headers they include as one change: every rewrite is computed from
    the same starting state, then a file is written only if each source that sees it (GUI suites included) still
    compiles with the new texts. A source that does not compile keeps its old text, and so do the headers it
    needs; the rest goes ahead."""
    QT_LEFT = re.compile(r"\bQ[A-Z]\w+|\bq(Printable|Utf8Printable|int\d+|uint\d+|putenv|getenv|EnvironmentVariable\w*)\b")

    def __init__(self, root, report, force=False):
        self.root = root
        self.report = report
        self.force = force
        ClangTU.setup(root)

    def rel(self, path):
        return os.path.relpath(path, self.root)

    def convert_file(self, path, tu):
        conv = Converter(path, tu, self.report)
        text = conv.run()
        if text == conv.data.decode():
            return None, conv
        return Includes.fix(text, conv.ctx.includes), conv

    def headers_of(self, tu, helpers):
        return {i.include.name for i in tu.get_includes() if i.include is not None and i.include.name in helpers}

    def run(self, sources, helpers, watchers):
        """sources: .cpp files to convert; helpers: header paths that convert with them; watchers: other sources
        (the GUI suites) that include helpers and must keep compiling. Returns {path: new text} to write. The files
        are parsed in a pool of processes (libclang parses are independent)."""
        new, includes, missing = {}, {}, {}
        jobs = [(self.root, src, sorted(helpers), True) for src in sources]
        jobs += [(self.root, w, sorted(helpers), False) for w in watchers]
        for src, outcome in Pool.map(TypePass.convert_job, jobs):
            if "error" in outcome:
                if src in sources:
                    self.report.items.append(f"{self.rel(src)}: not parsed: {outcome['error']}")
                continue
            includes[src] = set(outcome["includes"])
            for path, text in outcome["texts"].items():
                new.setdefault(path, text)
            for path, m in outcome["missing"].items():
                missing.setdefault(path, m)
        return self.settle(new, includes, missing)

    @staticmethod
    def convert_job(job):
        """In a worker: parses one file and converts it (sources only) and the helpers it includes."""
        root, src, helpers, convert = job
        ClangTU.setup(root)
        tu, errors = ClangTU.parse(src)
        if errors:
            return src, {"error": errors[0]}
        tp = TypePass.__new__(TypePass)
        tp.root, tp.report, tp.force = root, Report(), False
        hs = tp.headers_of(tu, set(helpers))
        texts, missing = {}, {}
        for path in ([src] if convert else []) + sorted(hs if convert else []):
            text, conv = tp.convert_file(path, tu)
            missing[path] = conv.missing
            if text is not None:
                texts[path] = text
        return src, {"includes": sorted(hs), "texts": texts, "missing": missing}

    @staticmethod
    def check_job(job):
        root, src, texts = job
        ClangTU.setup(root)
        return src, ClangTU.parse_many(src, texts)[1]

    def settle(self, new, includes, missing):
        """Drops rewrites until every source that sees one compiles. Each round parses (in the pool) only the sources
        whose set of rewrites changed since they last compiled."""
        held, passed = set(), {}
        while True:
            round_ = []
            for src, hs in includes.items():
                seen = frozenset(p for p in new if p == src or p in hs)
                if src not in held and seen and passed.get(src) != seen:
                    round_.append((src, seen))
            if not round_:
                return new
            results = dict(Pool.map(TypePass.check_job, [(self.root, src, {p: new[p] for p in seen}) for src, seen in round_]))
            for src, seen in round_:
                errors = results[src]
                if not errors:
                    passed[src] = seen
                    continue
                held.add(src)
                self.explain(src, errors, missing.get(src))
                new.pop(src, None)
                for h in includes[src]:
                    new.pop(h, None)

    def explain(self, src, errors, missing):
        rel = self.rel(src)
        self.report.items.append(f"{rel}: held back: {len(errors)} error(s); first: {self.short(errors[0])}")
        if missing is not None:
            for k, n in missing.most_common(12):
                self.report.items.append(f"{rel}:   no rule for {k[0]} {k[1]}::{k[2]} ({n})")
        for e in errors[1:6]:
            self.report.items.append(f"{rel}:   error: {self.short(e)}")

    def short(self, e):
        return e.replace(self.root + "/", "")


class Includes:
    """Adds the standard and base headers the rewritten code uses, and drops Qt includes nothing needs any more."""
    QT_INCLUDE = re.compile(r"^#include <Q\w*(/\w+)?>[ \t]*\n", re.M)

    SUITE_BASE = re.compile(r"^(class \w+)\s*:\s*public QObject\s*\{", re.M)

    @classmethod
    def fix(cls, text, needed):
        if not TypePass.QT_LEFT.search(cls.SUITE_BASE.sub("", cls.QT_INCLUDE.sub("", text))):
            text = cls.SUITE_BASE.sub(r"\1 {", text)
        if not TypePass.QT_LEFT.search(cls.QT_INCLUDE.sub("", text)):
            text = cls.QT_INCLUDE.sub("", text)
        missing = [h for h in sorted(needed) if f"#include {h}" not in text]
        if not missing:
            return text
        block = "".join(f"#include {h}\n" for h in missing)
        m = list(re.finditer(r"^#include [<\"].*$\n", text, re.M))
        at = m[-1].end() if m else 0
        return text[:at] + block + text[at:]
