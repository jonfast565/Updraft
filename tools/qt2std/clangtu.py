"""Parses one source file with libclang using its compile command from build/mac-debug/compile_commands.json.
A translation unit with error diagnostics is not trusted: its types can be wrong, so callers skip it."""
import os
import shlex
import subprocess
import sys

LLVM = "/opt/homebrew/opt/llvm"
sys.path.insert(0, f"{LLVM}/lib/python3.12/site-packages")
import clang.cindex as ci  # noqa: E402

ci.Config.set_library_file(f"{LLVM}/lib/libclang.dylib")


class ClangTU:
    _db = None
    _resource = None
    _index = None
    _sdk = None

    @classmethod
    def setup(cls, root):
        if cls._db is not None:
            return
        cls._db = ci.CompilationDatabase.fromDirectory(os.path.join(root, "build/mac-debug"))
        cls._resource = subprocess.run([f"{LLVM}/bin/clang", "-print-resource-dir"], capture_output=True,
                                       text=True, check=True).stdout.strip()
        cls._index = ci.Index.create()
        cls._sdk = subprocess.run(["xcrun", "--show-sdk-path"], capture_output=True, text=True, check=True).stdout.strip()

    @classmethod
    def args_for(cls, path):
        """The compiler arguments for path, without the compiler, -c, -o and the file itself. A header gets the
        command of a source in its directory that includes the same paths."""
        cmds = list(cls._db.getCompileCommands(path) or [])
        if not cmds:
            return None
        args, skip = [], False
        for a in list(cmds[0].arguments)[1:]:
            if skip:
                skip = False
                continue
            if a in ("-o", "-MF", "-MT", "-MQ"):
                skip = True
                continue
            if a == "-c" or a == path or a.endswith((".cpp", ".mm", ".o")) or a.startswith("-fcolor"):
                continue
            args.append(a)
        # The build's own libc++ and SDK (libclang would look beside itself); LLVM's builtin headers.
        sysroot = [] if "-isysroot" in args else ["-isysroot", cls._sdk]
        return args + sysroot + ["-nostdinc++", "-isystem", f"{cls._sdk}/usr/include/c++/v1",
                                 "-resource-dir", cls._resource, "-Wno-everything"]

    @classmethod
    def parse(cls, path, text=None, flags_of=None):
        """(tu, errors): errors lists the error diagnostics; a non-empty list means the TU is not usable. flags_of
        names the source whose compile command to use, for a file not in the build yet."""
        args = cls.args_for(flags_of or path)
        if args is None:
            return None, [f"{path}: no compile command"]
        unsaved = [(path, text)] if text is not None else None
        opts = ci.TranslationUnit.PARSE_DETAILED_PROCESSING_RECORD
        tu = cls._index.parse(path, args=args, unsaved_files=unsaved, options=opts)
        errors = [str(d) for d in tu.diagnostics if d.severity >= ci.Diagnostic.Error]
        return tu, errors

    @classmethod
    def parse_many(cls, path, texts, std=False):
        """parse() with several files replaced by new text (a source and the headers it includes). std: as the suite
        builds once converted, without the Qt test overloads (CMakeFlags drops its QT flag)."""
        args = cls.args_for(path)
        if args is None:
            return None, [f"{path}: no compile command"]
        if std:
            args = [a for a in args if a != "-DUPDRAFT_QT_TEST"] + ["-UUPDRAFT_QT_TEST"]
        tu = cls._index.parse(path, args=args, unsaved_files=list(texts.items()),
                              options=ci.TranslationUnit.PARSE_DETAILED_PROCESSING_RECORD)
        return tu, [str(d) for d in tu.diagnostics if d.severity >= ci.Diagnostic.Error]
