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

    # Where a node is a whole statement: the parent's kind, and which of its children (None: any).
    BODIES = {ci.CursorKind.COMPOUND_STMT: None, ci.CursorKind.IF_STMT: (1, 2), ci.CursorKind.FOR_STMT: (-1,),
              ci.CursorKind.WHILE_STMT: (-1,), ci.CursorKind.CXX_FOR_RANGE_STMT: (-1,), ci.CursorKind.DO_STMT: (0,)}

    def is_statement(self, cur):
        p = self.parent(cur)
        if p is None or p.kind not in self.BODIES:
            return False
        slots = self.BODIES[p.kind]
        if slots is None:
            return True
        kids = [self.conv.range(k) for k in p.get_children()]   # by range: a wrapper (ExprWithCleanups) may stand for cur
        me = self.conv.range(cur)
        return any(0 <= (i if i >= 0 else len(kids) + i) < len(kids) and kids[i] == me for i in slots)

    def need(self, header):
        self.includes.add(header)

    @staticmethod
    def member_ref(call):
        """The callee of a member call (obj.f / obj->f): the call's first child, not one of its arguments."""
        kids = list(call.get_children())
        if not kids:
            return None
        c = kids[0]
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
        kids = list(m.get_children())
        written = [c for c in kids if self.conv.written(c)]
        if written:
            w = written[0]
            if w.kind == ci.CursorKind.CALL_EXPR and w.spelling == "operator->":
                inner = [c for c in w.get_children() if self.conv.written(c)]
                return inner[0] if inner else w   # it->f(): the object is `it`, reached through ->
            return w
        return self.conv.receiver_macro(m) if kids else None

    def recv(self, call):
        """The receiver as a value: `*p` for p->f(), and the mapped value for a Qt map iterator (it->f())."""
        r = self.recv_raw(call)
        if r is None or self.arrow(call) != "->":
            return r
        node = self.receiver(call)
        t = self.type_of(node) if not isinstance(node, tuple) else ""
        if "iterator" in t and any(t.startswith(m) for m in ("QMap<", "QHash<", "QMultiMap<", "QMultiHash<")):
            return f"{r}->second"
        return f"(*{r})"

    def recv_raw(self, call):
        r = self.receiver(call)
        return self.text(r) if r is not None else None

    def arrow(self, call):
        r = self.receiver(call)
        if r is None:
            return "."
        _, e = r if isinstance(r, tuple) else self.conv.range(r)
        rest = self.conv.data[e:e + 8].decode(errors="replace").lstrip()
        return "->" if rest.startswith("->") else "."

    def args(self, call):
        """The arguments as written; one that is a whole macro (CMAKE_COMMAND_PATH, QStringLiteral(...)) counts."""
        return [a for a in call.get_arguments() if self.conv.written(a) or self.conv.whole_macro(a)]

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
        self._ranges = {}
        self.path = path
        self.tu = tu
        self.report = report
        self.data = open(path, "rb").read()
        self.src = Source(self.data.decode())
        self.parents = {}
        self.macros = self.find_macros()
        self.hits = []
        self.missing = collections.Counter()
        self.ctx = Context(self)
        self.stack = []

    # Where a node's tokens were written. For an argument that a macro hands on to another macro (doctest's REQUIRE
    # does), the expansion location of both ends is the outer macro's name; the spelling location is the argument.
    @staticmethod
    def spelled(loc):
        f, l, c, o = ci.c_object_p(), ci.c_uint(), ci.c_uint(), ci.c_uint()
        ci.conf.lib.clang_getSpellingLocation(loc, ci.byref(f), ci.byref(l), ci.byref(c), ci.byref(o))
        return (ci.File(f).name if f else None), int(o.value)

    @staticmethod
    def key(cur):
        """A node's identity across walks. The cursor hash alone is shared by every reference to one declaration."""
        (_, s), (_, e) = Converter.spelled(cur.extent.start), Converter.spelled(cur.extent.end)
        return cur.hash, cur.kind.value, cur.extent.start.offset, cur.extent.end.offset, s, e

    def range(self, cur):
        key = Converter.key(cur)
        r = self._ranges.get(key)
        if r is None:
            (fs, s), (fe, e) = Converter.spelled(cur.extent.start), Converter.spelled(cur.extent.end)
            outside = fs != self.path
            if fs != self.path:
                on = self.receiver_macro(self.member_of(cur)) if cur.kind == ci.CursorKind.CALL_EXPR else None
                fs, s = (self.path, on[0]) if on else self.macro_edge(cur.extent.start, fs, s, start=True)
            if fe != self.path:
                fe, e = self.macro_edge(cur.extent.end, fe, e, start=False)
            if outside and cur.kind != ci.CursorKind.CALL_EXPR:
                self._ranges[key] = (fs, s, fe, e)   # provisional: the siblings' and parent's ranges may ask for it
                fs, s, fe, e = self.nested_macro(cur, (fs, s, fe, e))
            r = self._ranges[key] = self.within_parent(cur, (fs, s, fe, e))
        return r[1], r[3]

    def nested_macro(self, cur, r):
        """An object-like macro (CMAKE_COMMAND_PATH) in another macro's argument has the outer macro's location, so its
        edges come out as the outer macro's: it is the one macro inside its parent that no sibling covers."""
        parent = self.parents.get(Converter.key(cur))
        if r[0] != self.path or parent is None or parent.kind == ci.CursorKind.TRANSLATION_UNIT:
            return r
        ps, pe = self.range(parent)
        if ps <= r[1] and r[3] <= pe:
            return r   # already inside its parent
        others = [self.range(k) for k in parent.get_children() if Converter.key(k) != Converter.key(cur)]
        free = [m for m in self.macros if ps <= m.start and m.end <= pe
                and not any(o[0] <= m.start and m.end <= o[1] for o in others if (o[0], o[1]) != (ps, pe))]
        return (self.path, free[0].start, self.path, free[0].end) if len(free) == 1 else r

    def expanded_here(self, cur):
        f = cur.extent.start.file
        return f is not None and f.name == self.path

    def macro_edge(self, loc, f, off, start):
        """An end spelled inside a macro body (QStringLiteral(...).arg(x) starts in one) or on the command line (a -D
        value): the instantiation's own edge in the file."""
        if loc.file is None or loc.file.name != self.path:
            return f, off
        for m in self.macros:
            if m.start == loc.offset:
                return self.path, (m.start if start else m.end)
        return f, off

    @staticmethod
    def member_of(call):
        kids = list(call.get_children())
        if not kids:
            return None
        if kids[0].kind == ci.CursorKind.MEMBER_REF_EXPR:
            return kids[0]
        for g in kids[0].get_children() if kids[0].kind == ci.CursorKind.UNEXPOSED_EXPR else []:
            if g.kind == ci.CursorKind.MEMBER_REF_EXPR:
                return g
        return None

    def receiver_macro(self, member):
        """(start, end) of the macro instantiation a member call is made on (QStringLiteral("..").arg(x)): the one
        that ends just before the '.' or '->' in front of the member's name. Found from the name's spelled place, as
        a macro nested in another one's argument has the outer one's expansion place."""
        if member is None:
            return None
        f, at = Converter.spelled(member.location)
        if f != self.path:
            return None
        for m in self.macros:
            if m.end <= at and re.fullmatch(rb"\s*(\.|->)\s*", self.data[m.end:at]):
                return (m.start, m.end)
        return None

    def whole_macro(self, cur):
        """Whether a node is exactly one macro instantiation in this file (its text is the macro as written)."""
        if not self.in_file(cur):
            return False
        r = self.range(cur)
        return any(m.start == r[0] and m.end == r[1] for m in self.macros)

    def within_parent(self, cur, r):
        """A reference inside a macro argument can be given the spelling of the first identical token in that
        argument list (libclang does so for type references): one that falls outside its parent is found again
        by name inside the parent."""
        exp = cur.extent.start
        if r[0] != self.path or (exp.file is not None and exp.file.name == self.path and exp.offset == r[1]):
            return r   # not from a macro argument: the spelling is the node's own
        parent = self.parents.get(Converter.key(cur))
        if parent is None or parent.kind == ci.CursorKind.TRANSLATION_UNIT:
            return r
        ps, pe = self.range(parent)
        if ps <= r[1] and r[3] <= pe:
            return r
        name = cur.spelling.split()[-1].split("::")[-1].encode() if cur.spelling else b""
        m = re.search(rb"\b" + re.escape(name) + rb"\b", self.data[ps:pe]) if name else None
        if m is None:
            return (None, r[1], None, r[3])   # not placed: never rewritten
        return (self.path, ps + m.start(), self.path, ps + m.end())

    def in_file(self, cur):
        self.range(cur)
        fs, _, fe, _ = self._ranges[Converter.key(cur)]
        return fs == self.path and fe == self.path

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
        return self.parents.get(Converter.key(cur))

    def collect(self):
        seen = {}
        todo = [self.tu.cursor]
        while todo:
            c = todo.pop()
            for k in c.get_children():
                if c.kind == ci.CursorKind.TRANSLATION_UNIT and not self.expanded_here(k):
                    continue   # a declaration from a header: nothing in it is rewritten here
                self.parents.setdefault(Converter.key(k), c)
                todo.append(k)
        for m in self.macros:
            rule = Rules.macro(m.name)
            if rule is not None:
                seen.setdefault((m.start, m.end), []).append(Hit(m, m.start, m.end, rule))
        nodes = (c for top in self.tu.cursor.get_children() if self.expanded_here(top) for c in top.walk_preorder())
        for cur in nodes:
            if not self.written(cur):
                continue
            rule = Rules.find(self.ctx, cur)
            if rule is None:
                k = Rules.qt_key(cur)
                if k is not None:
                    self.missing[k] += 1
                continue
            key = self.range(cur)
            seen.setdefault(key, []).append(Hit(cur, key[0], key[1], rule))
        # Nodes with one range (an implicit conversion and the call it wraps) chain: the outer rule applies first,
        # and the next one applies when the outer one renders its operand.
        self.hits = sorted(seen.values(), key=lambda g: (g[0].start, -g[0].end))

    def render(self, s, e):
        out, pos, last_end = [], s, s
        for group in self.hits:
            h = group[0]
            if h.start < s or h.end > e or h.start < last_end:
                continue
            free = [g for g in group if g not in self.stack]
            if not free:
                continue   # every rule for this range is being applied: what is inside it renders
            out.append(self.data[pos:h.start].decode())
            out.append(self.apply(free, h.start, h.end))
            pos = last_end = h.end
        out.append(self.data[pos:e].decode())
        return "".join(out)

    def apply(self, free, s, e):
        """The first rule for one range that gives a text. When none does, the range as written with what is inside
        it converted."""
        pushed = 0
        try:
            for h in free:
                self.stack.append(h)
                pushed += 1
                text = h.rule(self.ctx, h.cursor)
                if text is not None:
                    return text
            return self.render(s, e)
        finally:
            del self.stack[len(self.stack) - pushed:]

    def run(self):
        self.collect()
        self.add_text_hits()
        return self.render(0, len(self.data))

    def add_text_hits(self):
        """Code the preprocessor skips (another OS's branch) has no AST: it gets Inactive's textual rewrite, and every
        directive that names a Qt OS macro gets the compiler's own name for it."""
        skipped = Inactive.ranges(self.tu, self.path)
        for s, e in skipped:
            self.hits.append([Hit(None, s, e, lambda ctx, cur, s=s, e=e: Inactive.rewrite(self.data[s:e].decode()))])
        for m in re.finditer(rb"^[ \t]*#[ \t]*(if|ifdef|ifndef|elif)\b[^\n]*\bQ_(OS|PROCESSOR)_\w+[^\n]*", self.data, re.M):
            if not any(s <= m.start() < e for s, e in skipped):
                self.hits.append([Hit(None, m.start(), m.end(), lambda ctx, cur, t=m.group(0).decode(): Inactive.directive(t))])
        self.hits.sort(key=lambda g: (g[0].start, -g[0].end))


class Inactive:
    """The textual fallback for preprocessor-skipped code, where libclang has no types to go by: type names from the
    rule table, QStringLiteral / qPrintable / toStdString, and the OS macros. Enough for the few lines of other OSes'
    branches; what it leaves fails that OS's build, not this one's."""
    OS = [(r"!\s*defined\s*\(\s*Q_OS_UNIX\s*\)", "defined(_WIN32)"),
          (r"defined\s*\(\s*Q_OS_UNIX\s*\)", "!defined(_WIN32)"),
          (r"#(\s*)ifdef\s+Q_OS_UNIX\b", r"#\1ifndef _WIN32"),
          (r"#(\s*)ifndef\s+Q_OS_UNIX\b", r"#\1ifdef _WIN32"),
          (r"\bQ_OS_WIN\b", "_WIN32"), (r"\bQ_OS_MACOS\b", "__APPLE__"), (r"\bQ_OS_LINUX\b", "__linux__")]

    @classmethod
    def directive(cls, line):
        for pat, rep in cls.OS:
            line = re.sub(pat, rep, line)
        return line

    @classmethod
    def rewrite(cls, text):
        out = []
        for line in text.split("\n"):
            out.append(cls.directive(line) if line.lstrip().startswith("#") else cls.code(line))
        return "\n".join(out)

    @classmethod
    def code(cls, line):
        line = re.sub(r"\.toStdString\(\)|\.fromStdString\(", lambda m: "" if m.group(0).startswith(".to") else "(", line)
        line = cls.call(line, "QStringLiteral", lambda a: f"std::string({a})")
        line = cls.call(line, "qPrintable", lambda a: f"({a}).c_str()")
        for name, (target, _) in Rules.TYPES.items():
            if name.startswith("Q"):   # not core's plain names (Version, Error): they also appear in UDS text
                line = re.sub(rf"\b{name}\b", target, line)
        return line

    @staticmethod
    def call(line, name, fn):
        """name(args) -> fn(args), with the parentheses matched."""
        at = 0
        while (m := re.compile(rf"\b{name}\s*\(").search(line, at)) is not None:
            depth, i = 1, m.end()
            while i < len(line) and depth:
                depth += {"(": 1, ")": -1}.get(line[i], 0)
                i += 1
            if depth:
                return line
            rep = fn(line[m.end():i - 1])
            line, at = line[:m.start()] + rep + line[i:], m.start() + len(rep)
        return line

    @staticmethod
    def ranges(tu, path):
        lib = ci.conf.lib
        if not hasattr(lib.clang_getAllSkippedRanges, "_typed"):
            lib.clang_getAllSkippedRanges.restype = ci.POINTER(SkippedRanges)
            lib.clang_getAllSkippedRanges.argtypes = [ci.TranslationUnit]
            lib.clang_disposeSourceRangeList.argtypes = [ci.POINTER(SkippedRanges)]
            lib.clang_getAllSkippedRanges._typed = True
        sr = lib.clang_getAllSkippedRanges(tu)
        out = []
        for i in range(sr.contents.count):
            r = sr.contents.ranges[i]
            if r.start.file is not None and r.start.file.name == path:
                out.append((r.start.offset, r.end.offset))
        lib.clang_disposeSourceRangeList(sr)
        return out


class SkippedRanges(ci.Structure):
    _fields_ = [("count", ci.c_uint), ("ranges", ci.POINTER(ci.SourceRange))]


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
    QT_LEFT = re.compile(r"\bQt(Reactor|Scheduler|Network|HttpClient)\b|\bQ[A-Z]\w+|\bq(Printable|Utf8Printable|int\d+|uint\d+|putenv|getenv|EnvironmentVariable\w*)\b")

    def __init__(self, root, report, force=False):
        self.root = root
        self.report = report
        self.force = force
        ClangTU.setup(root)

    def rel(self, path):
        return os.path.relpath(path, self.root)

    def convert_file(self, path, tu):
        conv = Converter(path, tu, self.report)
        # a qualifier left in front of a rewritten type (crypto::KeyPair -> crypto::::updraft::...) goes
        text = re.sub(r"\b[A-Za-z_]\w*::(::updraft::)", r"\1", conv.run())
        # libs/core's namespaces go with its headers (a use left behind fails the compile check)
        text = re.sub(r"^using namespace updraft::(net|crypto|paths);\n", "", text, flags=re.M)
        text = Includes.fix(text, conv.ctx.includes)   # also tidies a file whose last Qt use went earlier
        return (None if text == conv.data.decode() else text), conv

    def headers_of(self, tu, helpers):
        """{normalized path: the path as libclang spells it} for the helpers a TU includes. libclang keeps the path
        as reached ("tests/gui/setup/../../setup/SetupFixture.h"): helpers are keyed normalized, nodes by the spelling."""
        out = {}
        for i in tu.get_includes():
            if i.include is not None and os.path.normpath(i.include.name) in helpers:
                out.setdefault(os.path.normpath(i.include.name), i.include.name)
        return out

    @staticmethod
    def with_companion(header, text, companion):
        """A shared helper's std text, plus the Qt forwarding overloads the GUI suites call it with, for Qt suites only."""
        rel = os.path.relpath(companion, os.path.dirname(header))
        hook = f'\n#ifdef UPDRAFT_QT_TEST\n#include "{rel}"   // the Qt overloads the GUI suites call\n#endif\n'
        return text if hook in text else text.rstrip("\n") + "\n" + hook

    def run(self, sources, helpers, watchers, replace=None, companions=None):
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
        if getattr(self, "dump", None):
            for path, text in new.items():   # every rewrite before settling, to read the errors against
                out = os.path.join(self.dump, self.rel(path))
                os.makedirs(os.path.dirname(out), exist_ok=True)
                open(out, "w").write(text)
        seen = set().union(*includes.values()) if includes else set()
        for h, text in (replace or {}).items():
            if h in seen:
                new[h] = text   # a hand-written std version stands in for what the rules made of it
        for h, c in (companions or {}).items():
            if h in new:
                new[h] = TypePass.with_companion(h, new[h], c)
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
            text, conv = tp.convert_file(hs.get(path, path), tu)
            missing[path] = conv.missing
            if text is not None:
                texts[path] = text
        return src, {"includes": sorted(hs), "texts": texts, "missing": missing}

    @staticmethod
    def qt_free(text):
        """Whether a converted source builds without the QT flag (the test CMakeFlags uses)."""
        return text is not None and not re.search(r"#include\s*<Q", text) and not Includes.qt_left(text)

    @staticmethod
    def check_job(job):
        root, src, texts, std = job
        ClangTU.setup(root)
        return src, ClangTU.parse_many(src, texts, std)[1]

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
            results = dict(Pool.map(TypePass.check_job, [(self.root, src, {p: new[p] for p in seen}, TypePass.qt_free(new.get(src)))
                                                            for src, seen in round_]))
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
    QT_HELPER = re.compile(r'^#include "(?:[\w.]+/)*(Qt\w+)\.h"[ \t]*\n', re.M)   # QtPump.h, once nothing names QtPump
    CORE_INCLUDE = re.compile(r'^#include "updraft/core/\w+\.h"[ \t]*\n', re.M)

    SUITE_BASE = re.compile(r"^(class \w+)\s*:\s*public QObject\s*\{", re.M)
    # An own main() that only made a Qt application so the Qt event loop could pump: a std suite needs neither.
    QT_APP_LINES = re.compile(r"^[ \t]*(Q(Core|Gui)?Application \w+\(argc, argv\);|::updraft::test::QtPump::install\(\);)[ \t]*\n", re.M)
    COMMENT_OR_STRING = re.compile(r'//[^\n]*|/\*.*?\*/|"(\\.|[^"\\\n])*"', re.S)

    @classmethod
    def qt_left(cls, text):
        """Qt names in the code: a comment or a string that mentions one (\"like QProcess::startDetached\") is not a use."""
        return TypePass.QT_LEFT.search(cls.COMMENT_OR_STRING.sub(" ", text)) is not None

    @classmethod
    def fix(cls, text, needed):
        bare = lambda t: cls.QT_APP_LINES.sub("", cls.SUITE_BASE.sub("", cls.QT_INCLUDE.sub("", t)))
        if not cls.qt_left(bare(text)):
            text = cls.QT_APP_LINES.sub("", cls.SUITE_BASE.sub(r"\1 {", text))
        if not cls.qt_left(cls.QT_INCLUDE.sub("", text)):
            text = cls.CORE_INCLUDE.sub("", cls.QT_INCLUDE.sub("", text))   # every core use has a base rule
            dropped = cls.QT_HELPER.sub(lambda m: m.group(0) if text.count(m.group(1)) > 1 else "", text)
            if dropped != text and '"Test.h"' not in dropped:
                needed = set(needed) | {'"Test.h"'}   # the Qt helpers brought in the harness
            text = dropped
        missing = [h for h in sorted(needed) if f"#include {h}" not in text]
        if not missing:
            return text
        block = "".join(f"#include {h}\n" for h in missing)
        m = list(re.finditer(r"^#include [<\"].*$\n", text, re.M))
        once = re.search(r"^#pragma once[ \t]*\n", text, re.M)
        at = m[-1].end() if m else (once.end() if once else 0)   # never above #pragma once
        return text[:at] + block + text[at:]
