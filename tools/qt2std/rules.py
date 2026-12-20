"""The type pass's table: what each Qt type, member and macro becomes. A rule takes (ctx, cursor) and returns the
replacement text for the node's whole extent, or None when it does not apply there (the site stays and the file
is reported if it then fails to compile)."""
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
        "QJsonObject": ("::updraft::base::Json", BJSON),
        "QJsonArray": ("::updraft::base::Json", BJSON),
        "QJsonValue": ("::updraft::base::Json", BJSON),
        "QJsonValueRef": ("::updraft::base::Json", BJSON),
        "QJsonValueConstRef": ("::updraft::base::Json", BJSON),
        "QJsonDocument": ("::updraft::base::Json", BJSON),
        "QJsonParseError": ("::updraft::test::JsonParseError", JSON),
        "QProcessEnvironment": ("::updraft::base::Environment", '"updraft/base/Process.h"'),
        "QVariantMap": ("std::map<std::string, std::string>", "<map>"),
        "QProcess": ("::updraft::test::Process", '"ChildProcess.h"'),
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
    }
    STRINGS = ("QString", "QByteArray")
    JSONS = ("QJsonObject", "QJsonArray", "QJsonValue", "QJsonValueRef", "QJsonValueConstRef", "QJsonDocument")
    MAPS = ("QMap", "QHash", "QMultiMap")
    CORE_DIRS = ("/libs/core/include/", "/tests/support/TestUtil.h")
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
        if k == ci.CursorKind.DECL_REF_EXPR and ref.kind == ci.CursorKind.ENUM_CONSTANT_DECL:
            if ref.spelling in cls.DATE_ENUMS and cls.in_qt_namespace(ref):
                return cls.type_rule(f"::updraft::test::DateTime::{ref.spelling}", '"Dates.h"')
            return None
        if k == ci.CursorKind.CALL_EXPR:
            if ref.kind == ci.CursorKind.CONSTRUCTOR:
                return Members.CTORS.get(cls.owner(ref))
            if ref.kind == ci.CursorKind.FUNCTION_DECL or cls.owner(ref) in ("test", "updraft", ""):
                return Members.FREE.get(ref.spelling) if cls.owner(ref) in ("test", "updraft", "") else None
            return Members.TABLE.get((cls.family(cls.owner(ref)), ref.spelling))
        return None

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
    }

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
            r = ctx.recv(cur)
            return None if r is None else f"{r}{ctx.arrow(cur)}{name}({', '.join(ctx.arg_texts(cur))})"
        return rule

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
        if t in ("int", "long", "long long", "unsigned int", "unsigned long", "unsigned long long", "short"):
            return f"std::to_string({text})"
        if t in ("double", "float"):
            ctx.need(OPS)
            return f"::updraft::test::TextOps::number({text})"
        return text

    @classmethod
    def arg(cls, ctx, cur):
        args = ctx.args(cur)
        r = ctx.recv(cur)
        if r is None or not args:
            return None
        if len(args) > 1 and cls.is_number(ctx, args[0]):
            return None                       # field width / format: no rule
        ctx.need(TEXT)
        out = r
        for a in args:
            out = f"::updraft::base::Text::qtArg({out}, {cls.as_text(ctx, a)})"
        return out

    @staticmethod
    def is_number(ctx, cur):
        return ctx.type_of(cur) in ("int", "long", "long long", "double", "float", "unsigned int", "unsigned long long")

    @classmethod
    def contains(cls, ctx, cur):
        r, args = ctx.recv(cur), ctx.args(cur)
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
            r = ctx.recv(cur)
            if r is None:
                return None
            ctx.need(TEXT)
            call = f"{fn}({', '.join([r] + ctx.arg_texts(cur))})"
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
        a = ctx.arg_texts(cur)
        return a[0] if len(a) == 1 else None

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
        """l << a << b: appends; a statement changes l, an expression gives the longer list."""
        items, base = [], cur
        while True:
            a = ctx.args(base)
            ref = base.referenced
            if base.kind != ci.CursorKind.CALL_EXPR or ref is None or ref.spelling != "operator<<" or len(a) != 2:
                break
            if ctx.type_of(a[0]).split("<")[0] not in ("QList", "QStringList", "QVector", "QByteArrayList"):
                break
            if ctx.type_of(a[1]).split("<")[0] in ("QList", "QStringList", "QVector"):
                return None
            items.insert(0, ctx.text(a[1]))
            base = a[0]
            while base.kind == ci.CursorKind.UNEXPOSED_EXPR and len(list(base.get_children())) == 1:
                base = next(base.get_children())
        if not items:
            return None
        ctx.need(CONT)
        b = ctx.text(base)
        if ctx.is_statement(cur):
            return f"::updraft::test::ListOps::append({b}, {{{', '.join(items)}}})"
        return f"::updraft::test::ListOps::with({b}, {{{', '.join(items)}}})"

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
    ("text", "size"): Members.call("size"),
    ("text", "length"): Members.call("size"),
    ("text", "count"): lambda ctx, cur: Members.call("size")(ctx, cur) if not ctx.args(cur) else None,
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
    ("list", "size"): Members.call("size"),
    ("list", "count"): lambda ctx, cur: Members.call("size")(ctx, cur) if not ctx.args(cur) else None,
    ("list", "length"): Members.call("size"),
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
    ("json", "count"): Members.call("size"),
    ("json", "length"): Members.call("size"),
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
    ("QtTime", "toStd"): Members.identity,
    ("QtTime", "fromStd"): Members.identity,
    ("QProcessEnvironment", "systemEnvironment"): lambda ctx, cur: "::updraft::base::Environment::system()",
    ("QStandardPaths", "findExecutable"): Members.static("::updraft::base::Process::findExecutable", '"updraft/base/Process.h"'),
    ("QCoreApplication", "applicationPid"): lambda ctx, cur: "::updraft::base::Process::currentPid()",
    ("QSysInfo", "machineHostName"): lambda ctx, cur: "::updraft::base::Platform::hostName()",
    ("text", "toHex"): Members.static("::updraft::base::Crypto::toHex", '"updraft/base/Crypto.h"'),
    ("QCryptographicHash", "hash"): lambda ctx, cur: (f"::updraft::base::Crypto::sha256({ctx.arg_texts(cur)[0]})"
                                                      if ctx.arg_texts(cur)[-1].endswith("Sha256") else None),
})
Members.TABLE = {k: v for k, v in Members.TABLE.items() if v is not None}
Members.CTORS.update({
    "QJsonObject": Members.json_ctor("object"),
    "QJsonArray": Members.json_ctor("array"),
    "QJsonValue": Members.json_ctor("value"),
    "QJsonDocument": Members.json_ctor("document"),
})
Members.FREE.update({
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
    ("text", "compare"): lambda ctx, cur: f"{ctx.recv(cur)}.compare({ctx.arg_texts(cur)[0]})" if len(ctx.args(cur)) == 1 else None,
    ("text", "toDouble"): Members.static("::updraft::test::TextOps::toDouble", OPS),
    ("text", "isUpper"): None,
})
Members.TABLE = {k: v for k, v in Members.TABLE.items() if v is not None}
