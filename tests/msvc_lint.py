"""Finds, without Windows, what Microsoft's compiler refuses in a class exported from a DLL and the others take:
  - several constants in one declaration (`static constexpr int kA = 1, kB = 2;` is error C2487 for kB)
  - a nested class with functions in a .cpp that is not exported itself: its functions can't be linked from outside
  - a container of unique_ptr in a class that doesn't say it can't be copied: its copy functions are exported too (error C2672)
  - an exported class whose header no source of its library includes: the DLL then doesn't have it, and whoever uses it can't be linked
Usage: msvc_lint.py <source directory>"""
import pathlib
import re
import sys


class Lint:
    EXPORTED = re.compile(r"^[ \t]*(?:class|struct) UPDRAFT_\w+_EXPORT (\w+)[^;{]*\{", re.M)
    SEVERAL = re.compile(r"^[ \t]+(?:inline )?static (?:inline )?const(?:expr)? [^;(]*?,\s*\*?k[A-Z]\w*\s*[={]", re.M)
    DEFINED = re.compile(r"^(?![ \t#/]).*?\b(\w+)::([A-Z]\w+)::~?(?:\w+|operator\S+)\(", re.M)

    HOLDS = re.compile(r"^[ \t]+std::(?:vector|map|unordered_map|list|deque)<[^;(]*unique_ptr<[^;(]*;", re.M)

    def __init__(self, source):
        self.problems = []
        for lib in sorted((source / "libs").iterdir()):
            self.check(lib)

    def check(self, lib):
        code = "".join(f.read_text(encoding="utf-8") for kind in ("*.cpp", "*.mm") for f in (lib / "src").rglob(kind))
        defined = set(self.DEFINED.findall(code))
        self.unseen(lib)
        for header in sorted((lib / "include").rglob("*.h")):
            text = header.read_text(encoding="utf-8")
            classes = list(self.EXPORTED.finditer(text))
            if classes:
                self.several(header, text)
            for c in classes:
                self.nested(header, text[c.end():], c.group(1), defined)
                self.copied(header, self.body(text, c.end()), c.group(1))

    def unseen(self, lib):
        headers = {f.relative_to(lib / "include").as_posix(): f.read_text(encoding="utf-8") for f in (lib / "include").rglob("*.h")}
        waiting = [f.read_text(encoding="utf-8") for kind in ("*.cpp", "*.mm", "*.h") for f in (lib / "src").rglob(kind)]
        seen = set()
        while waiting:
            for name in re.findall(r'^#include "([^"]+)"', waiting.pop(), re.M):
                if name in headers and name not in seen:
                    seen.add(name)
                    waiting.append(headers[name])
        for name in sorted(headers.keys() - seen):
            if self.EXPORTED.search(headers[name]):
                self.problems.append(f"{lib / 'include' / name}: no source of this library includes it, so the DLL doesn't have its class")

    def several(self, header, text):
        for m in self.SEVERAL.finditer(text):
            line = text.count("\n", 0, m.start()) + 1
            self.problems.append(f"{header}:{line}: one constant for each declaration")

    def nested(self, header, body, outer, defined):
        for name in sorted(inner for o, inner in defined if o == outer):
            if re.search(rf"^[ \t]+(?:class|struct) {name}\b[^;{{]*\{{", body, re.M):
                self.problems.append(f"{header}: {outer}::{name} has functions in a .cpp and needs the library's export macro")

    @staticmethod
    def body(text, start):
        depth = 1
        for i in range(start, len(text)):
            depth += (text[i] == "{") - (text[i] == "}")
            if depth == 0:
                return text[start:i]
        return text[start:]

    def copied(self, header, body, name):
        if self.HOLDS.search(body) and "Q_OBJECT" not in body and not re.search(rf"\b{name}\(const {name} ?&", body):
            self.problems.append(f"{header}: {name} holds unique_ptrs in a container and needs {name}(const {name} &) = delete")


if __name__ == "__main__":
    lint = Lint(pathlib.Path(sys.argv[1]))
    print("\n".join(lint.problems))
    sys.exit(1 if lint.problems else 0)
