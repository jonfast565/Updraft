"""A small C++ source scanner for qt2std: finds macro calls and balanced spans while skipping strings, character
literals, raw strings and comments, and splits arguments as the preprocessor does (only parentheses nest)."""

import re

_IDENT = re.compile(r"[A-Za-z_][A-Za-z_0-9]*")


class Source:
    def __init__(self, text):
        self.text = text
        self.code = self._mask(text)   # same length; strings, chars and comments blanked to spaces

    @staticmethod
    def _mask(t):
        out = list(t)
        i, n = 0, len(t)
        def blank(a, b):
            for k in range(a, b):
                if out[k] != "\n":
                    out[k] = " "
        while i < n:
            c = t[i]
            if t.startswith("//", i):
                j = t.find("\n", i)
                j = n if j < 0 else j
                blank(i, j)
                i = j
            elif t.startswith("/*", i):
                j = t.find("*/", i + 2)
                j = n if j < 0 else j + 2
                blank(i, j)
                i = j
            elif c == 'R' and t.startswith('R"', i) and (i == 0 or not (t[i - 1].isalnum() or t[i - 1] == "_")):
                m = re.match(r'R"([^(\s]*)\(', t[i:])
                if not m:
                    i += 1
                    continue
                end = t.find(")" + m.group(1) + '"', i + m.end())
                end = n if end < 0 else end + len(m.group(1)) + 2
                blank(i + 2, end - 1)   # keep R" and the closing quote so the token stays a literal
                i = end
            elif c in "\"'":
                if c == "'" and Source._in_number(t, i):
                    i += 1   # digit separator 1'000 (not u'0', a prefixed character literal)
                    continue
                j = i + 1
                while j < n and t[j] != c:
                    j += 2 if t[j] == "\\" else 1
                blank(i + 1, j)
                i = j + 1
            else:
                i += 1
        return "".join(out)

    @staticmethod
    def _in_number(t, i):
        k = i
        while k > 0 and (t[k - 1].isalnum() or t[k - 1] in "_'."):
            k -= 1
        return k < i and t[k].isdigit() and i + 1 < len(t) and t[i + 1].isalnum()

    def find_calls(self, name, start=0, end=None):
        """Yields (start, open_paren, close_paren) for `name(` not preceded by an identifier character."""
        end = len(self.code) if end is None else end
        pat = re.compile(r"(?<![A-Za-z0-9_:])" + re.escape(name) + r"\s*\(")
        for m in pat.finditer(self.code, start, end):
            close = self.match(m.end() - 1)
            if close is not None:
                yield m.start(), m.end() - 1, close

    def match(self, open_i):
        pairs = {"(": ")", "[": "]", "{": "}"}
        want = pairs[self.code[open_i]]
        depth = 0
        opener = self.code[open_i]
        for k in range(open_i, len(self.code)):
            ch = self.code[k]
            if ch == opener:
                depth += 1
            elif ch == want:
                depth -= 1
                if depth == 0:
                    return k
        return None

    def split_args(self, open_i, close_i):
        """Macro arguments of the call whose parentheses are at open_i / close_i, as (start, end) spans."""
        spans, depth, s = [], 0, open_i + 1
        for k in range(open_i + 1, close_i):
            ch = self.code[k]
            if ch == "(":
                depth += 1
            elif ch == ")":
                depth -= 1
            elif ch == "," and depth == 0:
                spans.append((s, k))
                s = k + 1
        spans.append((s, close_i))
        return spans

    def split_top(self, a, b, sep):
        """Splits code[a:b] on `sep` at bracket depth 0 (all bracket kinds), as spans."""
        spans, depth, s, k = [], 0, a, a
        while k < b:
            ch = self.code[k]
            if ch in "([{":
                depth += 1
            elif ch in ")]}":
                depth -= 1
            elif depth == 0 and self.code.startswith(sep, k):
                spans.append((s, k))
                k += len(sep)
                s = k
                continue
            k += 1
        spans.append((s, b))
        return spans

    def statement_end(self, i):
        """Index of the ';' ending the statement that starts at i (bracket depth 0)."""
        depth = 0
        for k in range(i, len(self.code)):
            ch = self.code[k]
            if ch in "([{":
                depth += 1
            elif ch in ")]}":
                depth -= 1
            elif ch == ";" and depth == 0:
                return k
        return None

    def line_of(self, i):
        return self.text.count("\n", 0, i) + 1


class Edits:
    """Non-overlapping replacements applied back to front."""

    def __init__(self):
        self.items = []

    def replace(self, a, b, text):
        self.items.append((a, b, text))

    def apply(self, text):
        out = text
        last = None
        for a, b, t in sorted(self.items, key=lambda e: (e[0], e[1]), reverse=True):
            if last is not None and b > last:
                raise ValueError(f"overlapping edits at {a}..{b} and {last}")
            out = out[:a] + t + out[b:]
            last = a
        return out
