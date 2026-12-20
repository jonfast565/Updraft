"""The type pass's table: what each Qt type, member and macro becomes. A rule takes (ctx, cursor) and returns the
replacement text for the node's whole extent, or None when it does not apply there (the site stays and the file
is reported if it then fails to compile)."""
import re
from clangtu import ci

TEXT = '"updraft/base/Text.h"'
OPS = '"TextOps.h"'
FILES = '"Files.h"'
UTIL = '"Utility.h"'
JSON = '"JsonOps.h"'
CONT = '"ContainerOps.h"'
BJSON = '"updraft/base/Json.h"'


class Rules:
    QT_DIRS = ("/Qt/", "QtCore.framework", "QtTest.framework", "QtNetwork.framework")

    TYPES = {
        "QString": ("std::string", "<string>"),
        "QByteArray": ("std::string", "<string>"),
        "QStringList": ("std::vector<std::string>", "<vector>"),
        "QByteArrayList": ("std::vector<std::string>", "<vector>"),
        "QStringView": ("std::string_view", "<string_view>"),
        "QByteArrayView": ("std::string_view", "<string_view>"),
        "QLatin1String": ("std::string_view", "<string_view>"),
        "QLatin1StringView": ("std::string_view", "<string_view>"),
        "QAnyStringView": ("std::string_view", "<string_view>"),
        "QChar": ("char", None),
        "qint64": ("std::int64_t", "<cstdint>"),
        "quint64": ("std::uint64_t", "<cstdint>"),
        "qint32": ("std::int32_t", "<cstdint>"),
        "quint32": ("std::uint32_t", "<cstdint>"),
        "qint16": ("std::int16_t", "<cstdint>"),
        "quint16": ("std::uint16_t", "<cstdint>"),
        "qint8": ("std::int8_t", "<cstdint>"),
        "quint8": ("std::uint8_t", "<cstdint>"),
        "qsizetype": ("std::ptrdiff_t", "<cstddef>"),
        "quintptr": ("std::uintptr_t", "<cstdint>"),
        "qintptr": ("std::intptr_t", "<cstdint>"),
        "uchar": ("unsigned char", None),
        "QFile": ("::updraft::test::File", FILES),
        "QFileDevice": ("::updraft::test::File", FILES),
        "QIODevice": ("::updraft::test::File", FILES),
        "QIODeviceBase": ("::updraft::test::File", FILES),
        "QSaveFile": ("::updraft::test::File", FILES),
        "QFileInfo": ("::updraft::test::FileInfo", FILES),
        "QDir": ("::updraft::test::Dir", FILES),
        "QDirIterator": ("::updraft::test::DirIterator", FILES),
        "QTemporaryDir": ("::updraft::test::TempDir", FILES),
        "QRandomGenerator": ("::updraft::test::Random", UTIL),
        "QRandomGenerator64": ("::updraft::test::Random", UTIL),
        "QElapsedTimer": ("::updraft::test::ElapsedTimer", UTIL),
        "QDeadlineTimer": ("::updraft::test::DeadlineTimer", UTIL),
        "QRegularExpression": ("::updraft::test::Regex", UTIL),
        "QRegularExpressionMatch": ("::updraft::test::RegexMatch", UTIL),
        "QRegularExpressionMatchIterator": ("::updraft::test::RegexMatchIterator", UTIL),
        "QJsonObject": ("::updraft::base::Json", JSON),
        "QJsonArray": ("::updraft::base::Json", JSON),
        "QJsonValue": ("::updraft::base::Json", JSON),
        "QJsonValueRef": ("::updraft::base::Json", BJSON),
        "QJsonValueConstRef": ("::updraft::base::Json", BJSON),
        "QJsonDocument": ("::updraft::base::Json", JSON),
        "QJsonParseError": ("::updraft::test::JsonParseError", JSON),
        "QProcessEnvironment": ("::updraft::base::Environment", '"updraft/base/Process.h"'),
        "QVariantMap": ("::updraft::test::JsonMap", '"JsonOps.h"'),
        "QProcess": ("::updraft::test::Process", '"ChildProcess.h"'),
        "QTcpSocket": ("::updraft::test::TcpSocket", '"Sockets.h"'),
        "QAbstractSocket": ("::updraft::test::TcpSocket", '"Sockets.h"'),
        "QSslSocket": ("::updraft::test::TlsSocket", '"TlsSockets.h"'),
        "QSignalSpy": ("::updraft::test::Spy", '"Signals.h"'),
        "QUuid": ("::updraft::test::Uuid", UTIL),
        # libs/core's types and their base twins
        "Error": ("::updraft::base::Error", '"updraft/base/Result.h"'),
        "KeyPair": ("::updraft::base::Crypto::KeyPair", '"updraft/base/Crypto.h"'),
        "Version": ("::updraft::base::Version", '"updraft/base/Version.h"'),
        "VersionRange": ("::updraft::base::VersionRange", '"updraft/base/Version.h"'),
        "ProgressClock": ("::updraft::base::ProgressClock", '"updraft/base/Progress.h"'),
        "ConsoleProgress": ("::updraft::base::ConsoleProgress", '"updraft/base/Progress.h"'),
        "ProgressThrottle": ("::updraft::base::ProgressThrottle", '"updraft/base/Progress.h"'),
        "QUrl": ("::updraft::test::Url", '"Urls.h"'),
        "QDateTime": ("::updraft::test::DateTime", '"Dates.h"'),
        "QDate": ("::updraft::test::Date", '"Dates.h"'),
        "QTime": ("::updraft::test::Time", '"Dates.h"'),
        "QTimeZone": ("::updraft::test::DateTime", '"Dates.h"'),
        "qlonglong": ("std::int64_t", "<cstdint>"),
        "qulonglong": ("std::uint64_t", "<cstdint>"),
        "qreal": ("double", None),
        "ushort": ("unsigned short", None),
        "ulong": ("unsigned long", None),
        "uint": ("unsigned", None),
    }
    TEMPLATES = {
        "QList": ("std::vector", "<vector>"),
        "QVector": ("std::vector", "<vector>"),
        "QMap": ("std::map", "<map>"),
        "QHash": ("std::unordered_map", "<unordered_map>"),
        "QSet": ("std::set", "<set>"),
        "QPair": ("std::pair", "<utility>"),
        "Result": ("::updraft::base::Result", '"updraft/base/Result.h"'),
    }
    STRINGS = ("QString", "QByteArray")
    JSONS = ("QJsonObject", "QJsonArray", "QJsonValue", "QJsonValueRef", "QJsonValueConstRef", "QJsonDocument")
    MAPS = ("QMap", "QHash", "QMultiMap")
    CORE_DIRS = ("/libs/core/include/", "/tests/support/TestUtil.h", "/tests/gui/support/QtTestUtil.h")
    LISTS = ("QList", "QListSpecialMethods", "QListSpecialMethodsBase", "QStringList")

    @classmethod
    def is_qt(cls, cur):
        f = cur.location.file if cur is not None else None
        return f is not None and any(d in f.name for d in cls.QT_DIRS + cls.CORE_DIRS)

    @staticmethod
    def owner(decl):
        p = decl.semantic_parent
        return p.spelling if p is not None and p.kind != ci.CursorKind.TRANSLATION_UNIT else ""

    @classmethod
    def qt_key(cls, cur):
        """(kind, class, member) for a site that refers to Qt and has no rule; None for anything else."""
        ref = cur.referenced
        if ref is None or not cls.is_qt(ref) or ref.spelling.startswith("operator"):
            return None
        if cur.kind in (ci.CursorKind.TYPE_REF, ci.CursorKind.TEMPLATE_REF):
            return ("type", ref.spelling.replace("class ", ""), "")
        if cur.kind == ci.CursorKind.CALL_EXPR and ref.kind not in (ci.CursorKind.CONSTRUCTOR,):
            return ("member", cls.owner(ref), ref.spelling)
        return None

    # ---- dispatch ----

    @classmethod
    def find(cls, ctx, cur):
        if cur.kind in (ci.CursorKind.CHARACTER_LITERAL, ci.CursorKind.STRING_LITERAL):
            return cls.utf16_literal(ctx, cur)
        ref = cur.referenced
        if ref is None or not cls.is_qt(ref):
            return None
        k = cur.kind
        if k == ci.CursorKind.TYPE_REF:
            name = ref.spelling.replace("class ", "").replace("struct ", "")
            if name in cls.TYPES:
                return cls.type_rule(*cls.TYPES[name])
            return None
        if k == ci.CursorKind.TEMPLATE_REF:
            if ref.spelling in cls.TEMPLATES:
                return cls.type_rule(*cls.TEMPLATES[ref.spelling])
            return None
        if k == ci.CursorKind.DECL_REF_EXPR and ref.kind == ci.CursorKind.VAR_DECL and ref.spelling == "Uninitialized":
            return lambda ctx, cur: "'\\0'"   # QByteArray(n, Qt::Uninitialized): zeroed, as std::string(n, c) needs a byte
        if k == ci.CursorKind.DECL_REF_EXPR and ref.kind == ci.CursorKind.ENUM_CONSTANT_DECL:
            if ref.spelling in cls.DATE_ENUMS and cls.in_qt_namespace(ref):
                return cls.type_rule(f"::updraft::test::DateTime::{ref.spelling}", '"Dates.h"')
            if ref.spelling in ("Undefined", "Null") and cls.owner(ref) in ("QJsonValue", "Type"):
                return lambda ctx, cur: "nullptr"   # QJsonValue(QJsonValue::Undefined): base::Json has one null
            return None
        if k == ci.CursorKind.CALL_EXPR and ref.kind == ci.CursorKind.FUNCTION_DECL:
            core = Core.FUNCS.get(f"{cls.owner(ref)}::{ref.spelling}")
            if core is not None:
                return Members.static(*core)
        if k == ci.CursorKind.CALL_EXPR:
            if ref.kind == ci.CursorKind.CONSTRUCTOR:
                return Members.CTORS.get(cls.owner(ref))
            if cls.owner(ref) in ("test", "updraft", ""):
                return Members.FREE.get(ref.spelling)
            return Members.TABLE.get((cls.family(cls.owner(ref)), ref.spelling))   # members, and friends (operator+)
        return None

    @staticmethod
    def utf16_literal(ctx, cur):
        """u'x' and u"text" (QChar and QString literals) as plain ones, when they are ASCII."""
        t = ctx.conv.data[slice(*ctx.conv.range(cur))].decode()
        if len(t) < 3 or t[0] != "u" or t[1] not in "'\"" or not t.isascii():
            return None
        return lambda ctx, cur: t[1:]

    DATE_ENUMS = ("ISODate", "ISODateWithMs", "TextDate", "UTC", "LocalTime", "OffsetFromUTC")

    @staticmethod
    def in_qt_namespace(decl):
        p = decl.semantic_parent
        while p is not None and p.kind != ci.CursorKind.TRANSLATION_UNIT:
            if p.kind == ci.CursorKind.NAMESPACE and p.spelling == "Qt":
                return True
            p = p.semantic_parent
        return False

    @classmethod
    def family(cls, owner):
        if owner in cls.STRINGS:
            return "text"
        if owner in cls.LISTS:
            return "list"
        if owner in cls.JSONS:
            return "json"
        if owner in cls.MAPS:
            return "map"
        if owner in ("QSet",):
            return "set"
        if owner in ("iterator", "const_iterator", "key_value_iterator"):
            return "iter"
        return owner

    @staticmethod
    def type_rule(spelling, header):
        def rule(ctx, cur):
            if header:
                ctx.need(header)
            return spelling
        return rule

    @staticmethod
    def macro(name):
        return Macros.TABLE.get(name)


class Macros:
    @staticmethod
    def string_literal(ctx, m):
        ctx.need("<string>")
        return f"std::string({ctx.text(m.args[0])})"

    @staticmethod
    def printable(ctx, m):
        return f"({ctx.text(m.args[0])}).c_str()"

    TABLE = {
        "QStringLiteral": string_literal,
        "QByteArrayLiteral": string_literal,
        "QLatin1String": string_literal,
        "qPrintable": printable,
        "qUtf8Printable": printable,
        "qWarning": lambda ctx, m: Macros.log(ctx, "warning"),
        "qInfo": lambda ctx, m: Macros.log(ctx, "info"),
        "qDebug": lambda ctx, m: Macros.log(ctx, "debug"),
        "qCritical": lambda ctx, m: Macros.log(ctx, "critical"),
        "qFatal": lambda ctx, m: Macros.log(ctx, "fatal"),
        "Q_ASSERT": lambda ctx, m: Macros.assertion(ctx, m),
        "Q_UNUSED": lambda ctx, m: f"(void)({ctx.text(m.args[0])});",   # Qt's carries its own semicolon
        "Q_DECLARE_METATYPE": lambda ctx, m: "",   # QVariant registration: nothing to register without Qt
    }

    @staticmethod
    def assertion(ctx, m):
        ctx.need("<cassert>")
        return f"assert({ctx.text(m.args[0])})"

    @staticmethod
    def log(ctx, level):
        ctx.need(UTIL)
        return f"::updraft::test::Log::{level}"


class Members:
    """Rules for calls to Qt members, by (family, name): family is "text" for QString / QByteArray, "list" for the
    list types, else the Qt class."""

    @staticmethod
    def same(ctx, cur):
        return ctx.recv(cur)

    @staticmethod
    def call(name):
        """r.name(args...) with the same arguments."""
        def rule(ctx, cur):
            r = ctx.recv_raw(cur)
            return None if r is None else f"{r}{ctx.arrow(cur)}{name}({', '.join(ctx.arg_texts(cur))})"
        return rule

    @staticmethod
    def std_call(ctx, cur, fn, header):
        ctx.need(header)
        return f"{fn}({', '.join(ctx.arg_texts(cur))})"

    @staticmethod
    def std_hash(ctx, cur):
        """qHash(x) where tests only need a stable distinct number: std::hash of x's (converted) type."""
        a = ctx.args(cur)
        if len(a) != 1:
            return None
        ctx.need("<functional>")
        return f"std::hash<std::string>{{}}({ctx.text(a[0])})" if ctx.is_text(a[0]) else None

    ENDIAN_TYPES = {"quint16": "std::uint16_t", "quint32": "std::uint32_t", "quint64": "std::uint64_t",
                    "qint16": "std::int16_t", "qint32": "std::int32_t", "qint64": "std::int64_t"}

    @staticmethod
    def endian(ctx, cur, fn):
        """qToLittleEndian<quint32>(v, p): the template argument says how many bytes are written."""
        m = re.match(r"\s*\w+\s*<\s*(\w+)\s*>", ctx.raw(cur))
        if m is None or m.group(1) not in Members.ENDIAN_TYPES:
            return None
        ctx.need(UTIL)
        return f"::updraft::test::Bytes::{fn}<{Members.ENDIAN_TYPES[m.group(1)]}>({', '.join(ctx.arg_texts(cur))})"

    @staticmethod
    def set_shift(ctx, cur):
        """set << x as a statement: set.insert(x). An operator call's arguments are the set and x."""
        a = ctx.arg_texts(cur)
        r = ctx.recv(cur) or (a[0] if len(a) == 2 else None)
        if r is None or not ctx.is_statement(cur):
            return None
        return f"{r}.insert({a[-1]})"

    SIGNED = {"int", "long", "long long", "short", "signed char"}
    COMPARE = {"<", ">", "<=", ">=", "==", "!="}

    @staticmethod
    def size():
        """r.size(): Qt's sizes are signed (qsizetype), so where the size meets a signed value in arithmetic or a
        comparison (i < s.size(), s.size() - 1) it becomes std::ssize(r), which keeps the sign and Qt's results."""
        def rule(ctx, cur):
            r = ctx.recv(cur)
            if r is None or ctx.args(cur):
                return None
            if not Members.meets_signed(ctx, cur):
                return f"{ctx.recv_raw(cur)}{ctx.arrow(cur)}size()"
            ctx.need("<iterator>")
            return f"std::ssize({r})"
        return rule

    @staticmethod
    def meets_signed(ctx, cur):
        p = ctx.parent(cur)
        if p is None or p.kind not in (ci.CursorKind.BINARY_OPERATOR, ci.CursorKind.COMPOUND_ASSIGNMENT_OPERATOR):
            return False
        kids = list(p.get_children())
        if len(kids) != 2:
            return False
        me = ctx.conv.range(cur)
        other = kids[1] if ctx.conv.range(kids[0]) == me else kids[0]
        (_, e0), (s1, _) = ctx.conv.range(kids[0]), ctx.conv.range(kids[1])
        op = ctx.conv.data[e0:s1].decode(errors="replace").strip()
        if op == "-":
            return True   # s.size() - 1 is -1 for an empty Qt string
        if ctx.type_of(other) not in Members.SIGNED:
            return False
        literal = ctx.raw(other).strip()
        return not (op in Members.COMPARE and literal.isdigit())   # s.size() > 0 means the same either way

    @staticmethod
    def static(fn, header=None):
        """fn(r, args...) for a member, fn(args...) for a static call."""
        def rule(ctx, cur):
            if header:
                ctx.need(header)
            r = ctx.recv(cur)
            args = ([r] if r is not None else []) + ctx.arg_texts(cur)
            return f"{fn}({', '.join(args)})"
        return rule

    @staticmethod
    def as_text(ctx, cur):
        """A Text / char / number argument as a std::string expression."""
        t = ctx.type_of(cur)
        text = ctx.text(cur)
        if t in ("char", "QChar", "char16_t"):
            return f"std::string(1, {text})"
        if t in ("int", "long", "long long", "unsigned int", "unsigned long", "unsigned long long", "short", "unsigned short"):
            return f"std::to_string({text})"
        if t in ("double", "float"):
            ctx.need(OPS)
            return f"::updraft::test::TextOps::number({text})"
        if t == "bool":
            return f"std::string(({text}) ? \"1\" : \"0\")"   # as Qt's arg(bool): an integer
        return text

    @classmethod
    def arg(cls, ctx, cur):
        args = ctx.args(cur)
        r = ctx.recv(cur)
        if r is None or not args:
            return None
        if len(args) > 1 and cls.is_number(ctx, args[0]):
            ctx.need(TEXT)                    # arg(n, fieldWidth, base, fill)
            ctx.need(OPS)
            return f"::updraft::base::Text::qtArg({r}, ::updraft::test::TextOps::formatNumber({', '.join(ctx.text(a) for a in args)}))"
        if len(args) > 1:
            ctx.need(OPS)                     # arg(a1, a2, ...): one pass, nothing put in is searched again
            return f"::updraft::test::TextOps::args({r}, {{{', '.join(cls.as_text(ctx, a) for a in args)}}})"
        ctx.need(TEXT)
        return f"::updraft::base::Text::qtArg({r}, {cls.as_text(ctx, args[0])})"

    @staticmethod
    def is_number(ctx, cur):
        return ctx.type_of(cur) in ("int", "long", "long long", "double", "float", "unsigned int", "unsigned long",
                                    "unsigned long long", "short", "unsigned short")

    @classmethod
    def contains(cls, ctx, cur):
        r, args = ctx.recv(cur), ctx.args(cur)
        if r is not None and len(args) == 2 and ctx.text(args[1]).endswith("CaseInsensitive"):
            ctx.need(OPS)                     # contains(x, Qt::CaseInsensitive)
            return f"::updraft::test::TextOps::containsIgnoreCase({r}, {ctx.text(args[0])})"
        if r is None or len(args) != 1:
            return None
        a = args[0]
        if ctx.type_of(a) in ("char", "QChar"):
            return f"({r}.find({ctx.text(a)}) != std::string::npos)"
        ctx.need(TEXT)
        return f"::updraft::base::Text::contains({r}, {ctx.text(a)})"

    @staticmethod
    def index_of(ctx, cur):
        r, a = ctx.recv(cur), ctx.arg_texts(cur)
        if r is None or not a:
            return None
        ctx.need("<cstdint>")
        return f"static_cast<std::int64_t>({r}.find({', '.join(a)}))"

    @staticmethod
    def from_text(ctx, cur):
        """QString::fromUtf8 / fromStdString / fromLatin1 and friends: a std::string."""
        a = ctx.args(cur)
        if not a:
            return None
        texts = [ctx.text(x) for x in a]
        if len(a) == 1 and ctx.type_of(a[0]) in ("std::string", "std::basic_string<char>"):
            return texts[0]
        return f"std::string({', '.join(texts)})"

    @staticmethod
    def number(ctx, cur):
        a = ctx.args(cur)
        if len(a) == 2 and ctx.type_of(a[0]) not in ("double", "float"):
            ctx.need(OPS)                     # number(n, base)
            return f"::updraft::test::TextOps::formatNumber({ctx.text(a[0])}, 0, {ctx.text(a[1])})"
        if len(a) != 1:
            return None
        t = ctx.type_of(a[0])
        if t in ("double", "float"):
            ctx.need(OPS)
            return f"::updraft::test::TextOps::number({ctx.text(a[0])})"
        return f"std::to_string({ctx.text(a[0])})"

    @staticmethod
    def mid(ctx, cur):
        r, a = ctx.recv(cur), ctx.arg_texts(cur)
        if r is None:
            return None
        ctx.need(OPS)
        return f"::updraft::test::TextOps::mid({r}, {', '.join(a)})"

    @staticmethod
    def left(ctx, cur):
        r, a = ctx.recv(cur), ctx.arg_texts(cur)
        return None if r is None else f"{r}.substr(0, {a[0]})"

    @staticmethod
    def mutate(fn):
        """A Qt member that changes the string and returns it: r = fn(r, ...) as a statement, fn(r, ...) otherwise."""
        def rule(ctx, cur):
            r, args = ctx.recv(cur), ctx.args(cur)
            if r is None or (args and Members.is_number(ctx, args[0])):
                return None   # the (position, length, ...) forms have no rule
            ctx.need(TEXT)
            call = f"{fn}({', '.join([r] + [Members.as_text(ctx, a) for a in args])})"
            return f"{r} = {call}" if ctx.is_statement(cur) else call
        return rule

    @staticmethod
    def append(ctx, cur):
        r, a = ctx.recv(cur), ctx.arg_texts(cur)
        if r is None or len(a) != 1:
            return None
        return f"{r} += {a[0]}" if ctx.is_statement(cur) else f"({r} += {a[0]})"

    @staticmethod
    def split(ctx, cur):
        r, args = ctx.recv(cur), ctx.args(cur)
        if r is None or len(args) != 1:
            return None
        sep = ctx.text(args[0])
        if ctx.type_of(args[0]) not in ("char", "QChar"):
            if not (sep.startswith('"') and len(sep) == 3 or sep.startswith('std::string("') and len(sep) == 16):
                return None
            sep = "'" + sep.split('"')[1] + "'"
        ctx.need(TEXT)
        return f"::updraft::base::Text::split({r}, {sep})"

    @staticmethod
    def join(ctx, cur):
        r, args = ctx.recv(cur), ctx.args(cur)
        if r is None or len(args) != 1:
            return None
        ctx.need(TEXT)
        sep = ctx.text(args[0])
        if ctx.type_of(args[0]) in ("char", "QChar"):
            sep = f"std::string(1, {sep})"
        return f"::updraft::base::Text::join({r}, {sep})"

    @staticmethod
    def list_contains(ctx, cur):
        r, a = ctx.recv(cur), ctx.arg_texts(cur)
        if r is None or len(a) != 1:
            return None
        ctx.need("<algorithm>")
        return f"(std::find({r}.begin(), {r}.end(), {a[0]}) != {r}.end())"

    @staticmethod
    def list_push(ctx, cur):
        r, a = ctx.recv(cur), ctx.arg_texts(cur)
        if r is None or len(a) != 1:
            return None
        return f"{r}.push_back({a[0]})" if ctx.is_statement(cur) else None

    @staticmethod
    def char_ctor(ctx, cur):
        """QChar(c): the char; a code point past ASCII (QChar(0x661)) is its UTF-8 bytes as a string literal."""
        a = ctx.arg_texts(cur)
        if len(a) != 1:
            return None
        t = a[0]
        if t.startswith("u'") and t.isascii():
            return t[1:]
        m = re.fullmatch(r"(0[xX][0-9a-fA-F]+|[0-9]+)[uU]?", t.strip())
        if m and int(m.group(1), 0) > 0x7F:
            return '"' + "".join(f"\\x{b:02X}" for b in chr(int(m.group(1), 0)).encode()) + '"'
        return t

    @staticmethod
    def map_index(ctx, cur):
        """m[k] on a const QMap reads (a default value when absent); std::map has no const []."""
        if not cur.referenced.is_const_method():
            return None
        a = ctx.arg_texts(cur)
        if len(a) != 2:
            return None
        ctx.need(CONT)
        return f"::updraft::test::MapOps::value({a[0]}, {a[1]})"

    @staticmethod
    def text_remove(ctx, cur):
        """remove(pos, n) erases; remove(text) takes out every occurrence."""
        r, args = ctx.recv(cur), ctx.args(cur)
        if r is None:
            return None
        if len(args) == 2 and Members.is_number(ctx, args[0]):
            return f"{r}.erase({ctx.text(args[0])}, {ctx.text(args[1])})"
        if len(args) == 1 and not Members.is_number(ctx, args[0]):
            ctx.need(TEXT)
            call = f"::updraft::base::Text::replaceAll({r}, {Members.as_text(ctx, args[0])}, \"\")"
            return f"{r} = {call}" if ctx.is_statement(cur) else call
        return None

    @staticmethod
    def text_insert(ctx, cur):
        r, args = ctx.recv(cur), ctx.args(cur)
        if r is None or len(args) != 2:
            return None
        if ctx.type_of(args[1]) in ("char", "QChar", "char16_t"):
            return f"{r}.insert({ctx.text(args[0])}, 1, {ctx.text(args[1])})"
        return f"{r}.insert({ctx.text(args[0])}, {ctx.text(args[1])})"

    @staticmethod
    def list_init_var(ctx, cur, text):
        """(name, {...}) when cur is the direct-list-initialisation of a variable: its range starts at the name."""
        m = re.fullmatch(r"(\w+)\s*(\{.*\})", text, re.S)
        if m is None:
            return None
        node = cur
        for _ in range(3):
            node = ctx.conv.parent(node)
            if node is None:
                return None
            if node.kind == ci.CursorKind.VAR_DECL:
                return (m.group(1), m.group(2)) if node.spelling == m.group(1) else None
        return None

    @staticmethod
    def default_var(ctx, cur, text):
        """Whether cur is the default construction of a variable (`QJsonArray a;`): its range is the name alone."""
        p = ctx.conv.parent(cur)
        return p is not None and p.kind == ci.CursorKind.VAR_DECL and p.spelling == text and re.fullmatch(r"\w+", text) is not None

    @staticmethod
    def list_concat(ctx, cur):
        a = ctx.arg_texts(cur)
        if len(a) != 2:
            return None
        ctx.need(CONT)
        return f"::updraft::test::ListOps::concat({a[0]}, {a[1]})"

    @staticmethod
    def json_iter(ctx, cur, end):
        """QJsonObject / QJsonArray iterators: over the object's (key, value) entries or the array's values."""
        r = ctx.recv(cur)
        if r is None:
            return None
        part = "array" if Rules.owner(cur.referenced) == "QJsonArray" else "object"
        return f"{r}.{part}().{end}()"

    @staticmethod
    def text_compare(ctx, cur):
        r, a = ctx.recv(cur), ctx.arg_texts(cur)
        if r is None or not a or len(a) > 2:
            return None
        if len(a) == 2:
            if not a[1].endswith("CaseInsensitive"):
                return f"{r}.compare({a[0]})" if a[1].endswith("CaseSensitive") else None
            ctx.need(OPS)
            return f"::updraft::test::TextOps::compareCi({r}, {a[0]})"
        return f"{r}.compare({a[0]})"

    @staticmethod
    def normalized(ctx, cur):
        """normalized(NormalizationForm_C / _D): base::Text's NFC / NFD (the K forms have no twin)."""
        r, a = ctx.recv(cur), ctx.arg_texts(cur)
        if r is None or len(a) != 1 or not a[0].endswith(("Form_C", "Form_D")):
            return None
        ctx.need(TEXT)
        return f"::updraft::base::Text::{'nfc' if a[0].endswith('Form_C') else 'nfd'}({r})"

    @staticmethod
    def list_sort(ctx, cur):
        r = ctx.recv(cur)
        if r is None or ctx.args(cur):
            return None
        ctx.need("<algorithm>")
        return f"std::sort({r}.begin(), {r}.end())"

    @staticmethod
    def list_at(ctx, cur, op):
        """insert(i, x) / removeAt(i): by index, as std::vector takes an iterator."""
        r, a = ctx.recv(cur), ctx.arg_texts(cur)
        want = 2 if op == "insert" else 1
        if r is None or len(a) != want:
            return None
        rest = f", {a[1]}" if op == "insert" else ""
        return f"{r}.{op}({r}.begin() + {a[0]}{rest})"

    DIGESTS = {"Sha256": ("::updraft::base::Crypto::sha256", '"updraft/base/Crypto.h"'),
               "Md5": ("::updraft::base::LegacyDigest::md5", '"updraft/base/LegacyDigest.h"'),
               "Sha1": ("::updraft::base::LegacyDigest::sha1", '"updraft/base/LegacyDigest.h"')}

    @staticmethod
    def digest(ctx, cur):
        a = ctx.arg_texts(cur)
        if len(a) != 2:
            return None
        fn = Members.DIGESTS.get(a[1].rsplit("::", 1)[-1])
        if fn is None:
            return None
        ctx.need(fn[1])
        return f"{fn[0]}({a[0]})"

    TABLE = {}
    CTORS = {}
    FREE = {}

    # ---- json ----

    @staticmethod
    def call_args(ctx, cur):
        return ctx.args(cur)

    @staticmethod
    def json_index(ctx, cur):
        r, a = ctx.recv(cur), ctx.arg_texts(cur)
        return None if r is None or len(a) != 1 else f"{r}[{a[0]}]"

    @staticmethod
    def json_as(name, cast=None):
        """toString / toInt / toDouble / toBool, with Qt's default argument when given."""
        def rule(ctx, cur):
            r, a = ctx.recv(cur), ctx.arg_texts(cur)
            if r is None:
                return None
            if name == "asString" and a:
                return f"({r}.isString() ? {r}.asString() : std::string({a[0]}))"
            call = f"{r}.{name}({', '.join(a)})"
            return f"{cast}({call})" if cast else call
        return rule

    @staticmethod
    def json_assign(ctx, cur):
        """o[k] = v on an object (QJsonValueRef::operator=) is o.set(k, v); other assignments stay."""
        a = ctx.args(cur)
        if len(a) != 2:
            return None
        lhs = a[0]
        inner = lhs
        while inner.kind == ci.CursorKind.UNEXPOSED_EXPR and len(list(inner.get_children())) == 1:
            inner = next(inner.get_children())
        ref = inner.referenced
        if inner.kind == ci.CursorKind.CALL_EXPR and ref is not None and ref.spelling == "operator[]":
            parts = ctx.args(inner)
            if len(parts) == 2 and Members.is_number(ctx, parts[1]):
                ctx.need(JSON)                     # a[i] = v on an array
                return f"::updraft::test::JsonOps::setAt({ctx.text(parts[0])}, {ctx.text(parts[1])}, {ctx.text(a[1])})"
            if len(parts) == 2:
                return f"{ctx.text(parts[0])}.set({ctx.text(parts[1])}, {ctx.text(a[1])})"
        return f"{ctx.text(lhs)} = {ctx.text(a[1])}"

    @staticmethod
    def json_ctor(kind):
        """QJsonObject{...} / QJsonArray{...} / QJsonObject() / QJsonValue(x) / QJsonDocument(x)."""
        def rule(ctx, cur):
            s, e = ctx.conv.range(cur)
            kids = [c for c in cur.get_children() if c.kind in (ci.CursorKind.TYPE_REF, ci.CursorKind.TEMPLATE_REF)]
            after = ctx.conv.range(kids[0])[1] if kids else s
            rest = ctx.text((after, e)).strip()
            named = Members.list_init_var(ctx, cur, rest) if not kids else None
            if named is not None and kind in ("object", "array"):
                ctx.need(JSON)                     # T name{...}: base::Json has no list constructor
                return f"{named[0]} = ::updraft::test::JsonOps::{kind}({named[1]})"
            if not kids and kind in ("object", "array") and Members.default_var(ctx, cur, rest):
                ctx.need(JSON)                     # T name; is an empty T, but a default base::Json is null
                return f"{rest} = ::updraft::test::JsonOps::{kind}()"
            if not kids and not rest.startswith("{"):
                return None                        # an implicit conversion: base::Json converts the same way
            ctx.need(JSON)
            if kind in ("object", "array"):
                if rest in ("", "()", "{}"):
                    return f"::updraft::test::JsonOps::{kind}()"
                if rest.startswith("{"):
                    return f"::updraft::test::JsonOps::{kind}({rest})"
                return f"::updraft::base::Json{rest}"
            if rest in ("", "()", "{}"):
                return "::updraft::base::Json()"
            return f"::updraft::base::Json{rest}" if kind == "value" else rest[1:-1] if rest.startswith("(") else None
        return rule

    @staticmethod
    def to_json(ctx, cur):
        r, a = ctx.recv(cur), ctx.arg_texts(cur)
        if r is None:
            return None
        if a and "Compact" in a[0]:
            return f"{r}.dump()"
        return f"{r}.dumpPretty()"

    @staticmethod
    def from_json(ctx, cur):
        ctx.need(JSON)
        return f"::updraft::test::JsonOps::parse({', '.join(ctx.arg_texts(cur))})"

    # ---- lists, maps, sets ----

    @staticmethod
    def list_shift(ctx, cur):
        """l << a << b: appends items and whole lists; a statement changes l, an expression gives the longer list."""
        lists = ("QList", "QStringList", "QVector", "QByteArrayList")
        items, base = [], cur
        while True:
            a = ctx.args(base)
            ref = base.referenced
            if base.kind != ci.CursorKind.CALL_EXPR or ref is None or ref.spelling != "operator<<" or len(a) != 2:
                break
            if ctx.type_of(a[0]).split("<")[0] not in lists:
                break
            items.insert(0, (ctx.type_of(a[1]).split("<")[0] in lists, ctx.text(a[1])))
            base = a[0]
            while base.kind == ci.CursorKind.UNEXPOSED_EXPR and len(list(base.get_children())) == 1:
                base = next(base.get_children())
        if not items:
            return None
        ctx.need(CONT)
        statement = ctx.is_statement(cur)
        out, run = ctx.text(base), []
        for is_list, text in items + [(True, None)]:
            if not is_list:
                run.append(text)
                continue
            if run:
                op = "append" if statement else "with"
                out = f"::updraft::test::ListOps::{op}({out}, {{{', '.join(run)}}})"
                run = []
            if text is not None:
                op = "appendAll" if statement else "concat"
                out = f"::updraft::test::ListOps::{op}({out}, {text})"
        return out

    @staticmethod
    def ops(fn, header=CONT):
        def rule(ctx, cur):
            ctx.need(header)
            r = ctx.recv(cur)
            return None if r is None else f"{fn}({', '.join([r] + ctx.arg_texts(cur))})"
        return rule

    @staticmethod
    def empty_size(ctx, cur):
        r = ctx.recv(cur)
        return None if r is None else f"({r}.size() == 0)"

    @staticmethod
    def iter_part(member):
        def rule(ctx, cur):
            r = ctx.recv(cur)
            return None if r is None else f"{r}->{member}"
        return rule

    @staticmethod
    def map_insert(ctx, cur):
        r, a = ctx.recv(cur), ctx.arg_texts(cur)
        return None if r is None or len(a) != 2 else f"{r}.insert_or_assign({a[0]}, {a[1]})"

    # ---- core and the test bridges ----

    @staticmethod
    def identity(ctx, cur):
        a = ctx.arg_texts(cur)
        return a[0] if len(a) == 1 else None


Members.TABLE.update({
    ("text", "isEmpty"): Members.call("empty"),
    ("text", "isNull"): Members.call("empty"),
    ("text", "size"): Members.size(),
    ("text", "length"): Members.size(),
    ("text", "count"): lambda ctx, cur: Members.size()(ctx, cur) if not ctx.args(cur) else None,
    ("text", "toStdString"): Members.same,
    ("text", "toUtf8"): Members.same,
    ("text", "toLatin1"): Members.same,
    ("text", "toLocal8Bit"): Members.same,
    ("text", "constData"): Members.call("c_str"),
    ("text", "data"): Members.call("data"),
    ("text", "fromStdString"): Members.from_text,
    ("text", "fromUtf8"): Members.from_text,
    ("text", "fromLatin1"): Members.from_text,
    ("text", "fromLocal8Bit"): Members.from_text,
    ("text", "fromRawData"): Members.from_text,
    ("text", "arg"): Members.arg,
    ("text", "contains"): Members.contains,
    ("text", "startsWith"): Members.call("starts_with"),
    ("text", "endsWith"): Members.call("ends_with"),
    ("text", "indexOf"): Members.index_of,
    ("text", "number"): Members.number,
    ("text", "mid"): Members.mid,
    ("text", "left"): Members.left,
    ("text", "first"): Members.left,
    ("text", "trimmed"): Members.static("::updraft::base::Text::trimmed", TEXT),
    ("text", "toLower"): Members.static("::updraft::base::Text::lowerUnicode", TEXT),
    ("text", "toUpper"): Members.static("::updraft::base::Text::upperUnicode", TEXT),
    ("text", "replace"): Members.mutate("::updraft::base::Text::replaceAll"),
    ("text", "append"): Members.append,
    ("text", "split"): Members.split,
    ("text", "at"): lambda ctx, cur: f"{ctx.recv(cur)}[{ctx.arg_texts(cur)[0]}]",
    ("text", "toInt"): Members.static("::updraft::test::TextOps::toInt", OPS),
    ("text", "toLongLong"): Members.static("::updraft::test::TextOps::toInt", OPS),
    ("list", "size"): Members.size(),
    ("list", "count"): lambda ctx, cur: Members.size()(ctx, cur) if not ctx.args(cur) else None,
    ("list", "length"): Members.size(),
    ("list", "isEmpty"): Members.call("empty"),
    ("list", "first"): Members.call("front"),
    ("list", "last"): Members.call("back"),
    ("list", "constFirst"): Members.call("front"),
    ("list", "constLast"): Members.call("back"),
    ("list", "at"): Members.call("at"),
    ("list", "append"): Members.list_push,
    ("list", "push_back"): Members.call("push_back"),
    ("list", "join"): Members.join,
    ("list", "contains"): Members.list_contains,
    ("list", "clear"): Members.call("clear"),
    ("QChar", "toLatin1"): Members.same,
    ("QChar", "unicode"): Members.same,
})
Members.CTORS.update({
    "QChar": Members.char_ctor,
    "QLatin1Char": Members.char_ctor,
})


Members.TABLE.update({
    ("json", "value"): Members.json_index,
    ("json", "at"): Members.json_index,
    ("json", "toString"): Members.json_as("asString"),
    ("json", "toInt"): Members.json_as("asInt", "int"),
    ("json", "toInteger"): Members.json_as("asInt"),
    ("json", "toDouble"): Members.json_as("asNumber"),
    ("json", "toBool"): Members.json_as("asBool"),
    ("json", "toObject"): Members.same,
    ("json", "toArray"): Members.same,
    ("json", "object"): Members.same,
    ("json", "array"): Members.same,
    ("json", "isDouble"): Members.call("isNumber"),
    ("json", "isUndefined"): Members.call("isNull"),
    ("json", "isEmpty"): Members.empty_size,
    ("json", "size"): Members.size(),
    ("json", "count"): Members.size(),
    ("json", "length"): Members.size(),
    ("json", "insert"): lambda ctx, cur: (f"{ctx.recv(cur)}.set({', '.join(ctx.arg_texts(cur))})"
                                          if len(ctx.args(cur)) == 2 else None),
    ("json", "remove"): Members.call("erase"),
    ("json", "append"): Members.call("push"),
    ("json", "push_back"): Members.call("push"),
    ("json", "keys"): Members.ops("::updraft::test::JsonOps::keys", JSON),
    ("json", "toJson"): Members.to_json,
    ("json", "fromJson"): Members.from_json,
    ("json", "operator="): Members.json_assign,
    ("json", "first"): lambda ctx, cur: f"{ctx.recv(cur)}[0]",
    ("json", "toVariantList"): None,
    ("list", "operator<<"): Members.list_shift,
    ("list", "mid"): Members.ops("::updraft::test::ListOps::mid"),
    ("list", "indexOf"): Members.ops("::updraft::test::ListOps::indexOf"),
    ("list", "removeAll"): Members.ops("::updraft::test::ListOps::removeAll"),
    ("list", "takeFirst"): Members.ops("::updraft::test::ListOps::takeFirst"),
    ("list", "takeLast"): Members.ops("::updraft::test::ListOps::takeLast"),
    ("list", "value"): Members.ops("::updraft::test::ListOps::value"),
    ("list", "removeFirst"): lambda ctx, cur: f"{ctx.recv(cur)}.erase({ctx.recv(cur)}.begin())",
    ("list", "removeLast"): Members.call("pop_back"),
    ("list", "prepend"): lambda ctx, cur: f"{ctx.recv(cur)}.insert({ctx.recv(cur)}.begin(), {ctx.arg_texts(cur)[0]})",
    ("list", "constBegin"): Members.call("cbegin"),
    ("list", "constEnd"): Members.call("cend"),
    ("list", "reserve"): Members.call("reserve"),
    ("list", "resize"): Members.call("resize"),
    ("list", "back"): Members.call("back"),
    ("list", "front"): Members.call("front"),
    ("list", "begin"): Members.call("begin"),
    ("list", "end"): Members.call("end"),
    ("list", "cbegin"): Members.call("cbegin"),
    ("list", "cend"): Members.call("cend"),
    ("list", "data"): Members.call("data"),
    ("list", "emplace_back"): Members.call("emplace_back"),
    ("list", "operator[]"): None,
    ("map", "value"): Members.ops("::updraft::test::MapOps::value"),
    ("map", "keys"): Members.ops("::updraft::test::MapOps::keys"),
    ("map", "values"): Members.ops("::updraft::test::MapOps::values"),
    ("map", "insert"): Members.map_insert,
    ("map", "isEmpty"): Members.call("empty"),
    ("map", "size"): Members.call("size"),
    ("map", "count"): lambda ctx, cur: Members.call("size")(ctx, cur) if not ctx.args(cur) else Members.call("count")(ctx, cur),
    ("map", "remove"): Members.call("erase"),
    ("map", "constFind"): Members.call("find"),
    ("map", "constBegin"): Members.call("cbegin"),
    ("map", "constEnd"): Members.call("cend"),
    ("map", "contains"): Members.call("contains"),
    ("set", "isEmpty"): Members.call("empty"),
    ("set", "remove"): Members.call("erase"),
    ("set", "size"): Members.call("size"),
    ("set", "count"): Members.call("size"),
    ("iter", "key"): Members.iter_part("first"),
    ("iter", "value"): Members.iter_part("second"),
    ("QtJson", "toQt"): Members.identity,
    ("QtJson", "fromQt"): Members.identity,
    ("QtJson", "parse"): lambda ctx, cur: f"::updraft::base::Json::parse({', '.join(ctx.arg_texts(cur))})",
    ("QtText", "toStd"): Members.identity,
    ("QtText", "fromStd"): Members.identity,
    ("QtText", "view"): Members.identity,
    ("QtText", "text"): Members.identity,
    ("QtText", "shellQuote"): Members.static("::updraft::base::Text::shellQuote", TEXT),
    ("QtText", "bytesIec"): Members.static("::updraft::base::Text::bytesIec", TEXT),
    ("QtText", "bytesSi"): Members.static("::updraft::base::Text::bytesSi", TEXT),
    ("QtTime", "toStd"): Members.static("::updraft::test::DateTime::toStd", '"Dates.h"'),
    ("QtTime", "fromStd"): Members.static("::updraft::test::DateTime::fromStd", '"Dates.h"'),
    ("QtBytes", "view"): lambda ctx, cur: f"std::string_view({ctx.arg_texts(cur)[0]})",
    ("QtBytes", "fromStd"): lambda ctx, cur: f"std::string({ctx.arg_texts(cur)[0]})",
    ("QtBytes", "toStd"): Members.identity,
    ("QtBytes", "text"): lambda ctx, cur: f"std::string({ctx.arg_texts(cur)[0]})",
    ("QProcessEnvironment", "systemEnvironment"): lambda ctx, cur: "::updraft::base::Environment::system()",
    ("QStandardPaths", "findExecutable"): Members.static("::updraft::base::Process::findExecutable", '"updraft/base/Process.h"'),
    ("QCoreApplication", "applicationPid"): Members.static("::updraft::test::Sys::pid", UTIL),
    # one round of the suite's loop: Wait::pump runs Qt's under a Qt main and the std loop's otherwise
    ("QThread", "msleep"): lambda ctx, cur: (ctx.need("<thread>"), ctx.need("<chrono>"), f"std::this_thread::sleep_for(std::chrono::milliseconds({ctx.arg_texts(cur)[0]}))")[2],
    ("QCoreApplication", "processEvents"): lambda ctx, cur: (ctx.need('"Test.h"'), ctx.need("<chrono>"), f"::updraft::test::Wait::pump(std::chrono::milliseconds({ctx.arg_texts(cur)[1] if len(ctx.arg_texts(cur)) > 1 else '0'}))")[2],
    ("QSysInfo", "machineHostName"): lambda ctx, cur: "::updraft::base::Platform::hostName()",
    ("QSysInfo", "currentCpuArchitecture"): Members.static("::updraft::test::Sys::cpuArchitecture", UTIL),
    ("text", "toHex"): Members.static("::updraft::base::Crypto::toHex", '"updraft/base/Crypto.h"'),
    ("text", "fromHex"): Members.static("::updraft::test::TextOps::fromHex", OPS),
    ("text", "section"): Members.static("::updraft::test::TextOps::section", OPS),
    ("text", "count"): lambda ctx, cur: (Members.static("::updraft::test::TextOps::count", OPS)(ctx, cur)
                                         if len(ctx.args(cur)) == 1 else Members.call("size")(ctx, cur)),
    ("text", "toNSString"): lambda ctx, cur: f"[NSString stringWithUTF8String:{ctx.recv(cur)}.c_str()]",
    ("text", "fromNSString"): lambda ctx, cur: (lambda a: f"std::string([{a} UTF8String] ? [{a} UTF8String] : \"\")")(ctx.arg_texts(cur)[0]),
    ("list", "operator+"): lambda ctx, cur: Members.list_concat(ctx, cur),
    ("json", "begin"): lambda ctx, cur: Members.json_iter(ctx, cur, "begin"),
    ("json", "end"): lambda ctx, cur: Members.json_iter(ctx, cur, "end"),
    ("json", "constBegin"): lambda ctx, cur: Members.json_iter(ctx, cur, "begin"),
    ("json", "constEnd"): lambda ctx, cur: Members.json_iter(ctx, cur, "end"),
    ("QCryptographicHash", "hash"): lambda ctx, cur: Members.digest(ctx, cur),
})
Members.TABLE.update({
    ("json", "fromVariantMap"): lambda ctx, cur: f"::updraft::base::Json({ctx.arg_texts(cur)[0]})",
    ("map", "operator[]"): lambda ctx, cur: Members.map_index(ctx, cur),
    ("text", "remove"): lambda ctx, cur: Members.text_remove(ctx, cur),
    ("text", "insert"): lambda ctx, cur: Members.text_insert(ctx, cur),
    ("text", "toBase64"): Members.static("::updraft::test::TextOps::toBase64", OPS),
    ("text", "fromBase64"): Members.static("::updraft::test::TextOps::fromBase64", OPS),
})
Members.TABLE = {k: v for k, v in Members.TABLE.items() if v is not None}
Members.CTORS.update({
    "QJsonObject": Members.json_ctor("object"),
    "QJsonArray": Members.json_ctor("array"),
    "QJsonValue": Members.json_ctor("value"),
    "QJsonDocument": Members.json_ctor("document"),
})
Members.FREE.update({
    "qAbs": lambda ctx, cur: Members.std_call(ctx, cur, "std::abs", "<cstdlib>"),
    "qQNaN": lambda ctx, cur: (ctx.need("<limits>"), "std::numeric_limits<double>::quiet_NaN()")[1],
    "qInf": lambda ctx, cur: (ctx.need("<limits>"), "std::numeric_limits<double>::infinity()")[1],
    "qMakePair": lambda ctx, cur: Members.std_call(ctx, cur, "std::make_pair", "<utility>"),
    "qHash": lambda ctx, cur: Members.std_hash(ctx, cur),
    "qToLittleEndian": lambda ctx, cur: Members.endian(ctx, cur, "toLittleEndian"),
    "qFromLittleEndian": lambda ctx, cur: Members.endian(ctx, cur, "fromLittleEndian"),
    "q": Members.identity,
    "u8": Members.identity,
    "qputenv": Members.static("::updraft::test::Env::set", UTIL),
    "qunsetenv": Members.static("::updraft::test::Env::unset", UTIL),
    "qgetenv": Members.static("::updraft::test::Env::get", UTIL),
    "qEnvironmentVariable": Members.static("::updraft::test::Env::get", UTIL),
    "qEnvironmentVariableIsSet": Members.static("::updraft::test::Env::isSet", UTIL),
    "qEnvironmentVariableIsEmpty": Members.static("::updraft::test::Env::isEmpty", UTIL),
    "qEnvironmentVariableIntValue": Members.static("::updraft::test::Env::intValue", UTIL),
})
Members.TABLE.update({
    ("text", "fromUcs4"): Members.static("::updraft::test::TextOps::fromUcs4", OPS),
    ("text", "toUInt"): Members.static("::updraft::test::TextOps::toUInt", OPS),
    ("text", "toULongLong"): Members.static("::updraft::test::TextOps::toUInt", OPS),
    ("text", "toUShort"): Members.static("::updraft::test::TextOps::toUInt", OPS),
    ("QStringView", "toString"): lambda ctx, cur: f"std::string({ctx.recv(cur)})",
    ("text", "chopped"): lambda ctx, cur: f"{ctx.recv(cur)}.substr(0, {ctx.recv(cur)}.size() - {ctx.arg_texts(cur)[0]})",
    ("text", "right"): Members.static("::updraft::test::TextOps::right", OPS),
    ("text", "repeated"): Members.static("::updraft::test::TextOps::repeated", OPS),
    ("text", "chop"): lambda ctx, cur: f"{ctx.recv(cur)}.resize({ctx.recv(cur)}.size() - {ctx.arg_texts(cur)[0]})",
    ("text", "truncate"): Members.call("resize"),
    ("text", "clear"): Members.call("clear"),
    ("text", "reserve"): Members.call("reserve"),
    ("text", "resize"): Members.call("resize"),
    ("text", "prepend"): lambda ctx, cur: f"{ctx.recv(cur)}.insert(0, {ctx.arg_texts(cur)[0]})",
    ("text", "back"): Members.call("back"),
    ("text", "front"): Members.call("front"),
    ("text", "simplified"): Members.static("::updraft::test::TextOps::simplified", OPS),
    ("text", "lastIndexOf"): lambda ctx, cur: f"static_cast<std::int64_t>({ctx.recv(cur)}.rfind({', '.join(ctx.arg_texts(cur))}))",
    ("text", "compare"): lambda ctx, cur: Members.text_compare(ctx, cur),
    ("text", "normalized"): lambda ctx, cur: Members.normalized(ctx, cur),
    ("list", "insert"): lambda ctx, cur: Members.list_at(ctx, cur, "insert"),
    ("list", "sort"): lambda ctx, cur: Members.list_sort(ctx, cur),
    ("list", "removeAt"): lambda ctx, cur: Members.list_at(ctx, cur, "erase"),
    # set << x: an operator call's arguments are the set and x
    ("set", "operator<<"): lambda ctx, cur: Members.set_shift(ctx, cur),
    ("QProcessEnvironment", "remove"): Members.call("remove"),
    ("QProcessEnvironment", "toStringList"): Members.call("entries"),
    ("text", "toDouble"): Members.static("::updraft::test::TextOps::toDouble", OPS),
    ("text", "isUpper"): None,
})
Members.TABLE.update({
    ("json", "fromVariantMap"): lambda ctx, cur: f"::updraft::base::Json({ctx.arg_texts(cur)[0]})",
    ("map", "operator[]"): lambda ctx, cur: Members.map_index(ctx, cur),
    ("text", "remove"): lambda ctx, cur: Members.text_remove(ctx, cur),
    ("text", "insert"): lambda ctx, cur: Members.text_insert(ctx, cur),
    ("text", "toBase64"): Members.static("::updraft::test::TextOps::toBase64", OPS),
    ("text", "fromBase64"): Members.static("::updraft::test::TextOps::fromBase64", OPS),
})
Members.TABLE = {k: v for k, v in Members.TABLE.items() if v is not None}


class Core:
    """libs/core's free functions: each has a twin among base's (or the test helpers') static members."""
    CRYPTO = '"updraft/base/Crypto.h"'
    PLATFORM = '"updraft/base/Platform.h"'
    PATHS = '"updraft/base/AppPaths.h"'
    PROGRESS = '"updraft/base/Progress.h"'
    TRUSTED = '"updraft/base/TrustedPath.h"'
    FUNCS = {}
    for _f in ("init", "generateKeyPair", "sign", "verify", "toBase64", "fromBase64", "sha256", "sha256Hex"):
        FUNCS[f"crypto::{_f}"] = (f"::updraft::base::Crypto::{_f}", CRYPTO)
    for _f in ("currentOs", "currentArch", "osName", "archName", "currentPlatformId", "machineId"):
        FUNCS[f"updraft::{_f}"] = (f"::updraft::base::Platform::{_f}", PLATFORM)
    for _f in ("stateDir", "cacheDir", "logDir", "databaseFile", "ipcSocketName"):
        FUNCS[f"paths::{_f}"] = (f"::updraft::base::AppPaths::{_f}", PATHS)
    FUNCS["updraft::formatDuration"] = ("::updraft::base::ProgressText::duration", PROGRESS)
    FUNCS["updraft::textProgressBar"] = ("::updraft::base::ProgressText::bar", PROGRESS)
    FUNCS["updraft::isTrustedPath"] = ("::updraft::base::TrustedPath::isTrusted", TRUSTED)
    FUNCS["updraft::isOwnedByUs"] = ("::updraft::base::TrustedPath::isOwnedByUs", TRUSTED)
    FUNCS["updraft::makePrivateDir"] = ("::updraft::base::TrustedPath::makePrivateDir", TRUSTED)
    FUNCS["net::sameOrigin"] = ("::updraft::test::Url::sameOrigin", '"Urls.h"')
    FUNCS["net::checkRedirect"] = ("::updraft::test::Url::checkRedirect", '"Urls.h"')
    for _f in ("permissionsFromMode", "modeFromPermissions", "normalizedMode"):
        FUNCS[f"updraft::{_f}"] = (f"::updraft::test::Perm::{_f}", '"Files.h"')
    del _f
