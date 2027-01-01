#!/usr/bin/env python3
"""Writes installer/licences, which every package carries: Updraft's own licence (LICENSE, LICENSE-EXCEPTIONS.md), then what others wrote that Updraft is made with, and under which terms it may be passed on.
Reads the licences where Homebrew and Qt's own sources have them; run it again when a library is added or a major version changes.
  tools/release/licences.py [QT-SOURCES]      ~/Qt/6.11.0/Src if not given"""
import pathlib
import re
import shutil
import subprocess
import sys
import textwrap

ROOT = pathlib.Path(__file__).resolve().parents[2]
QT = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else pathlib.Path.home() / "Qt/6.11.0/Src")
SHARED = pathlib.Path(subprocess.check_output(["git", "-C", ROOT, "rev-parse", "--path-format=absolute", "--git-common-dir"], text=True).strip()).parent   # the main checkout
BREW = pathlib.Path("/opt/homebrew/opt")
OUT = ROOT / "installer/licences"

# name, licence, where its source is, file with the text (None: said in one line, or in a file of its own)
PARTS = [
    ("Qt 6 (Core, Gui, Network, OpenGL, Qml, Quick, Svg, Wayland, Widgets and their plugins)", "GNU LGPL, version 3: LGPL-3.0.txt, GPL-3.0.txt",
     "https://download.qt.io/official_releases/qt/", None),
    ("libidn2", "GNU LGPL, version 3 or later: LGPL-3.0.txt", "https://ftp.gnu.org/gnu/libidn/", None),
    ("libunistring", "GNU LGPL, version 3 or later: LGPL-3.0.txt", "https://ftp.gnu.org/gnu/libunistring/", None),
    ("libintl (GNU gettext), libiconv", "GNU LGPL, version 2.1 or later; passed on under version 3: LGPL-3.0.txt", "https://ftp.gnu.org/gnu/", None),
    ("curl", "curl licence", "https://curl.se", BREW / "curl/COPYING"),
    ("OpenSSL 3", "Apache 2.0", "https://openssl.org", BREW / "openssl@3/LICENSE.txt"),
    ("libsodium", "ISC", "https://libsodium.org", BREW / "libsodium/LICENSE"),
    ("Zstandard", "BSD", "https://github.com/facebook/zstd", BREW / "zstd/LICENSE"),
    ("Opus", "BSD", "https://opus-codec.org", BREW / "opus/COPYING"),
    ("SpeexDSP", "BSD", "https://gitlab.xiph.org/xiph/speexdsp", BREW / "speexdsp/COPYING"),
    ("miniaudio", "MIT No Attribution or public domain", "https://miniaud.io", BREW / "miniaudio/LICENSE"),
    ("PCRE2", "BSD, with an exception", "https://github.com/PCRE2Project/pcre2", BREW / "pcre2/LICENCE.md"),
    ("libpng", "libpng licence, version 2", "http://www.libpng.org/pub/png/libpng.html", BREW / "libpng/LICENSE"),
    ("zlib", "zlib licence", "https://zlib.net", ROOT / "libs/legacy/cross/zlib/LICENSE"),
    ("pugixml", "MIT", "https://pugixml.org", BREW / "pugixml/LICENSE.md"),
    ("utf8proc", "MIT, Unicode", "https://github.com/JuliaStrings/utf8proc", BREW / "utf8proc/LICENSE.md"),
    ("libvterm", "MIT", "https://www.leonerd.org.uk/code/libvterm/", BREW / "libvterm/LICENSE"),
    ("PostgreSQL's libpq", "PostgreSQL licence", "https://www.postgresql.org", BREW / "libpq/COPYRIGHT"),
    ("Boost", "Boost Software Licence 1.0", "https://www.boost.org", QT / "qtbase/LICENSES/BSL-1.0.txt"),
    ("Mbed TLS (clients for old systems)", "Apache 2.0, the text under OpenSSL", "https://github.com/Mbed-TLS/mbedtls", None),
    # its licence wants people told where the source is (2.2 d); cmake/Windows16.cmake says it in the programs, too
    ("Open Watcom's run-time library (small parts, in the 16-bit programs for Windows 3.1)",
     "Sybase Open Watcom Public License 1.0. The source code of these parts is available under it, unchanged, at the address below",
     "https://github.com/open-watcom/open-watcom-v2", SHARED / "build/watcom/license.txt"),
    ("UnixLib (client for RISC OS), whose licence is the one of PThreadTicker", "BSD, revised", "https://github.com/adyoull/riscos-crossdev",
     SHARED / "build/riscos-toolchain/gcc/riscos-crossdev-toolchain-gcc16-1.21-x86_64-linux/riscos/PThreadTicker-Licence,fff"),
    ("SQLite", "public domain", "https://sqlite.org", None),
]
LINE = "=" * 100
HEAD = """What others wrote that is in Updraft. Not every package has all of it.

Qt and the GNU libraries are under the GNU Lesser General Public License. Where they come with Updraft they are files of their own, unchanged,
beside its programs. You may replace them with your own builds of a compatible version, and take Updraft's programs apart to find out why such a
build doesn't work. Which version it is, each file says; its source is at the address below.
The programs for Windows have none of the GNU libraries in them.
Qt is Copyright (C) The Qt Company Ltd. and other contributors, and holds works of others in turn: https://doc.qt.io/qt-6/licenses-used-in-qt.html
"""


def own():   # plain text, for people whose viewer knows no Markdown
    beyond = re.sub(r"\[(.*?)\]\(.*?\)", r"\1", (ROOT / "LICENSE-EXCEPTIONS.md").read_text(encoding="utf-8"))
    beyond = "\n".join(textwrap.fill(line, 100) for line in re.sub(r"[*`]|^# ", "", beyond).strip().splitlines())
    return f"{beyond}\n\nThe source code: https://github.com/jonfast565/Updraft\nThe text of the GNU Affero General Public License is at the end.\n\n{LINE}\n"


def main():
    missing = [str(p[3]) for p in PARTS if p[3] and not p[3].is_file()]
    if missing:
        sys.exit("not found: " + ", ".join(missing))
    OUT.mkdir(parents=True, exist_ok=True)
    for name in ("LGPL-3.0", "GPL-3.0"):
        shutil.copyfile(QT / f"qtbase/LICENSES/{name}-only.txt", OUT / f"{name}.txt")
    text = [own(), HEAD] + [f"- {n}\n  {licence}\n  {source}" for n, licence, source, _ in PARTS]
    for n, _, _, file in PARTS:
        if file:
            body = file.read_text(encoding="utf-8", errors="replace").strip()
            text.append(f"\n{LINE}\n{n}\n{LINE}\n\n{body}")
    text.append(f"\n{LINE}\nUpdraft\n{LINE}\n\n{(ROOT / 'LICENSE').read_text(encoding='utf-8').strip()}")
    (OUT / "THIRD-PARTY.txt").write_text("\n".join(text) + "\n", encoding="utf-8")
    print(f"{OUT}: {len(PARTS)} parts")


main()
