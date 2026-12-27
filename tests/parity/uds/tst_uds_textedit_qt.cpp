// IniText, JsonPath and EnvSnippet against the Qt code they replace (kept below in `reference`, as it was in
// OpsText.cpp and OpsEnvVars.cpp).
#include "updraft/uds/EnvSnippet.h"
#include "updraft/uds/TextEdit.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStringList>
#include "Test.h"
#include <QtCore>

using namespace updraft::uds;
using updraft::base::Json;

namespace reference
{

struct Ini
{
    QStringList lines;
    QString eol = QStringLiteral("\n");

    static Ini parse(const QByteArray& raw)
    {
        Ini ini;
        QString text = QString::fromUtf8(raw);

        if (text.contains(QStringLiteral("\r\n")))
        {
            ini.eol = QStringLiteral("\r\n");
        }

        text.remove(u'\r');
        ini.lines = text.split(u'\n');

        if (!ini.lines.isEmpty() && ini.lines.last().isEmpty())
        {
            ini.lines.removeLast();
        }

        return ini;
    }

    QByteArray serialize() const { return (lines.isEmpty() ? QString() : lines.join(eol) + eol).toUtf8(); }

    static bool header(const QString& line, QString* name)
    {
        const QString t = line.trimmed();

        if (t.size() < 2 || t.front() != u'[' || t.back() != u']')
        {
            return false;
        }

        *name = t.mid(1, t.size() - 2).trimmed();
        return true;
    }

    QPair<int, int> section(const QString& sec) const
    {
        for (int i = 0; i < lines.size(); ++i)
        {
            QString n;
            if (header(lines[i], &n) && n.compare(sec, Qt::CaseInsensitive) == 0)
            {
                int j = i + 1;

                while (j < lines.size() && !header(lines[j], &n))
                {
                    ++j;
                }

                return { i + 1, j };
            }
        }

        return { -1, -1 };
    }

    int findKey(int b, int e, const QString& key) const
    {
        for (int i = b; i < e; ++i)
        {
            const QString t = lines[i].trimmed();

            if (t.isEmpty() || t.startsWith(u';') || t.startsWith(u'#'))
            {
                continue;
            }

            const int eq = t.indexOf(u'=');
            if (eq > 0 && t.left(eq).trimmed().compare(key, Qt::CaseInsensitive) == 0)
            {
                return i;
            }
        }

        return -1;
    }

    void set(const QString& sec, const QString& key, const QString& val)
    {
        const auto [b, e] = section(sec);
        const QString line = key + u'=' + val;

        if (b < 0)
        {
            if (!lines.isEmpty() && !lines.last().trimmed().isEmpty())
            {
                lines << QString();
            }

            lines << u'[' + sec + u']' << line;
            return;
        }

        const int k = findKey(b, e, key);
        if (k >= 0)
        {
            lines[k] = line;
            return;
        }

        int at = e;

        while (at > b && lines[at - 1].trimmed().isEmpty())
        {
            --at;
        }

        lines.insert(at, line);
    }

    bool remove(const QString& sec, const QString& key)
    {
        const auto [b, e] = section(sec);

        if (b < 0)
        {
            return false;
        }

        const int k = findKey(b, e, key);

        if (k < 0)
        {
            return false;
        }

        lines.removeAt(k);
        return true;
    }

    std::optional<QString> get(const QString& sec, const QString& key) const
    {
        const auto [b, e] = section(sec);

        if (b < 0)
        {
            return std::nullopt;
        }

        const int k = findKey(b, e, key);

        if (k < 0)
        {
            return std::nullopt;
        }

        const QString t = lines[k].trimmed();
        return t.mid(t.indexOf(u'=') + 1).trimmed();
    }
};

struct Seg
{
    QString key;
    int index = -1;

    bool isIndex() const { return index >= 0; }
};

bool parsePath(const QString& path, QList<Seg>* out, QString* err)
{
    static const QRegularExpression part(QStringLiteral("^([^\\[\\]]*)((?:\\[[0-9]+\\])*)$"));
    static const QRegularExpression idx(QStringLiteral("\\[([0-9]+)\\]"));

    if (path.isEmpty())
    {
        *err = QStringLiteral("empty JSON path");
        return false;
    }

    for (const QString& p : path.split(u'.'))
    {
        const auto m = part.match(p);

        if (!m.hasMatch() || (m.captured(1).isEmpty() && m.captured(2).isEmpty()))
        {
            *err = QStringLiteral("invalid JSON path '%1'").arg(path);
            return false;
        }

        if (!m.captured(1).isEmpty())
        {
            out->append({ m.captured(1), -1 });
        }

        auto it = idx.globalMatch(m.captured(2));
        while (it.hasNext())
        {
            bool ok = false;
            const int n = it.next().captured(1).toInt(&ok);

            if (!ok || n > 100000)
            {
                *err = QStringLiteral("array index out of range in '%1'").arg(path);
                return false;
            }

            out->append({ QString(), n });
        }
    }

    return true;
}

QJsonValue setPath(const QJsonValue& cur, const QList<Seg>& segs, int i, const QJsonValue& val, QString* err)
{
    if (i == segs.size())
    {
        return val;
    }

    const Seg& s = segs[i];

    if (s.isIndex())
    {
        if (!cur.isArray() && !cur.isUndefined() && !cur.isNull())
        {
            *err = QStringLiteral("value is not an array at [%1]").arg(s.index);
            return {};
        }

        QJsonArray arr = cur.toArray();

        if (s.index > arr.size())
        {
            *err = QStringLiteral("array index %1 is past the end").arg(s.index);
            return {};
        }

        const QJsonValue child =
            setPath(s.index < arr.size() ? arr[s.index] : QJsonValue(QJsonValue::Undefined), segs, i + 1, val, err);

        if (!err->isEmpty())
        {
            return {};
        }

        if (s.index == arr.size())
        {
            arr.append(child);
        }
        else
        {
            arr[s.index] = child;
        }

        return arr;
    }

    if (!cur.isObject() && !cur.isUndefined() && !cur.isNull())
    {
        *err = QStringLiteral("value is not an object at '%1'").arg(s.key);
        return {};
    }

    QJsonObject obj = cur.toObject();
    const QJsonValue child = setPath(obj.value(s.key), segs, i + 1, val, err);

    if (!err->isEmpty())
    {
        return {};
    }

    obj[s.key] = child;
    return obj;
}

QJsonValue getPath(QJsonValue cur, const QList<Seg>& segs)
{
    for (const Seg& s : segs)
    {
        if (s.isIndex())
        {
            cur = cur.isArray() ? cur.toArray().at(s.index) : QJsonValue(QJsonValue::Undefined);
        }
        else
        {
            cur = cur.isObject() ? cur.toObject().value(s.key) : QJsonValue(QJsonValue::Undefined);
        }

        if (cur.isUndefined())
        {
            break;
        }
    }

    return cur;
}

// JsonSet's steps after the path: returns the written file, or the error.
QString jsonSet(const QByteArray* file, const QString& path, const QString& arg, QByteArray* written)
{
    QList<Seg> segs;
    QString err;

    if (!parsePath(path, &segs, &err))
    {
        return err;
    }

    QJsonValue val(arg);

    if (arg.startsWith(QStringLiteral("json:")))
    {
        QJsonParseError pe;
        const auto doc = QJsonDocument::fromJson("[" + arg.mid(5).toUtf8() + "]", &pe);

        if (pe.error != QJsonParseError::NoError || doc.array().size() != 1)
        {
            return QStringLiteral("invalid JSON value after 'json:'");
        }

        val = doc.array().at(0);
    }

    QJsonValue root{ QJsonObject() };

    if (file)
    {
        QJsonParseError pe;
        const auto doc = QJsonDocument::fromJson(*file, &pe);

        if (pe.error != QJsonParseError::NoError)
        {
            return QStringLiteral("not valid JSON");
        }

        root = doc.isArray() ? QJsonValue(doc.array()) : QJsonValue(doc.object());
    }

    const QJsonValue updated = setPath(root, segs, 0, val, &err);

    if (!err.isEmpty())
    {
        return err;
    }

    const QJsonDocument doc = updated.isArray() ? QJsonDocument(updated.toArray()) : QJsonDocument(updated.toObject());
    *written = doc.toJson(QJsonDocument::Indented);
    return {};
}

std::optional<QString> jsonGet(const QByteArray& file, const QString& path)
{
    QList<Seg> segs;

    QString err;
    if (!parsePath(path, &segs, &err))
    {
        return std::nullopt;
    }

    const auto doc = QJsonDocument::fromJson(file);

    if (doc.isNull())
    {
        return std::nullopt;
    }

    const QJsonValue v = getPath(doc.isArray() ? QJsonValue(doc.array()) : QJsonValue(doc.object()), segs);

    if (v.isUndefined())
    {
        return std::nullopt;
    }

    if (v.isString())
    {
        return v.toString();
    }

    if (v.isBool())
    {
        return v.toBool() ? QStringLiteral("true") : QStringLiteral("false");
    }

    if (v.isDouble())
    {
        return QString::number(v.toDouble(), 'g', 17);
    }

    if (v.isNull())
    {
        return QString();
    }

    return QString::fromUtf8(QJsonDocument(v.isArray() ? QJsonDocument(v.toArray()) : QJsonDocument(v.toObject()))
                                 .toJson(QJsonDocument::Compact));
}

struct Model
{
    QMap<QString, QString> vars;
    QStringList append;
    QStringList prepend;
};

QString shQuote(const QString& s)
{
    QString r = s;
    r.replace(u'\'', QStringLiteral("'\\''"));
    return u'\'' + r + u'\'';
}

Model loadModel(const QByteArray& raw)
{
    Model m;

    for (const QByteArray& line : raw.split('\n'))
    {
        static const QByteArray prefix = "# updraft-model: ";

        if (!line.startsWith(prefix))
        {
            continue;
        }

        const QJsonObject o = QJsonDocument::fromJson(line.mid(prefix.size())).object();

        const QJsonObject vars = o.value(u"vars").toObject();
        for (auto it = vars.begin(); it != vars.end(); ++it)
        {
            m.vars.insert(it.key(), it.value().toString());
        }

        for (const auto& v : o.value(u"append").toArray())
        {
            m.append << v.toString();
        }

        for (const auto& v : o.value(u"prepend").toArray())
        {
            m.prepend << v.toString();
        }

        break;
    }

    return m;
}

QByteArray renderShell(const Model& m, const QString& id)
{
    QJsonObject vars;

    for (auto it = m.vars.begin(); it != m.vars.end(); ++it)
    {
        vars[it.key()] = it.value();
    }

    const QJsonObject model
    {
        {
            "vars",
            vars
        },
        {
            "append",
            QJsonArray::fromStringList(m.append)
        },
        {
            "prepend",
            QJsonArray::fromStringList(m.prepend)
        }
    };

    QString s = QStringLiteral("# Managed by Updraft for '%1'. Edits are overwritten.\n").arg(id);
    s += QStringLiteral("# updraft-model: ") + QString::fromUtf8(QJsonDocument(model).toJson(QJsonDocument::Compact)) +
         u'\n';

    for (auto it = m.vars.begin(); it != m.vars.end(); ++it)
    {
        s += QStringLiteral("export %1=%2\n").arg(it.key(), shQuote(it.value()));
    }

    for (const QString& d : m.prepend)
    {
        s +=
            QStringLiteral(
                "__updraft_d=%1; case \":$PATH:\" in *\":$__updraft_d:\"*) ;; *) PATH=\"$__updraft_d:$PATH\" ;; esac\n")
                .arg(shQuote(d));
    }

    for (const QString& d : m.append)
    {
        s +=
            QStringLiteral(
                "__updraft_d=%1; case \":$PATH:\" in *\":$__updraft_d:\"*) ;; *) PATH=\"$PATH:$__updraft_d\" ;; esac\n")
                .arg(shQuote(d));
    }

    if (!m.append.isEmpty() || !m.prepend.isEmpty())
    {
        s += QStringLiteral("export PATH; unset __updraft_d\n");
    }

    return s.toUtf8();
}

QStringList pathsD(const QByteArray& raw)
{
    QStringList out;

    for (const QString& l : QString::fromUtf8(raw).split(u'\n', Qt::SkipEmptyParts))
    {
        out << l.trimmed();
    }

    return out;
}

} // namespace reference

namespace
{

QString q(const std::string& s)
{
    return QString::fromStdString(s);
}

// The std side of JsonSet, as OpsText runs it.
QString jsonSet(const QByteArray* file, const QString& path, const QString& arg, QByteArray* written)
{
    std::string err;
    const auto jp = JsonPath::parse(path.toStdString(), &err);

    if (!jp)
    {
        return q(err);
    }

    auto val = JsonPath::value(arg.toStdString(), &err);

    if (!val)
    {
        return q(err);
    }

    Json root = Json::Object{};

    if (file)
    {
        auto doc = JsonPath::document(file->toStdString(), &err);

        if (!doc)
        {
            return QStringLiteral("not valid JSON");
        }

        root = std::move(*doc);
    }

    if (!jp->set(root, std::move(*val), &err))
    {
        return q(err);
    }

    *written = QByteArray::fromStdString(JsonPath::write(root));
    return {};
}

std::optional<QString> jsonGet(const QByteArray& file, const QString& path)
{
    std::string err;
    const auto jp = JsonPath::parse(path.toStdString(), &err);

    if (!jp)
    {
        return std::nullopt;
    }

    const auto doc = JsonPath::document(file.toStdString(), &err);

    if (!doc)
    {
        return std::nullopt;
    }

    const Json* v = jp->get(*doc);
    return v ? std::optional<QString>(q(JsonPath::text(*v))) : std::nullopt;
}

class Gen
{
public:
    explicit Gen(quint32 seed)
        : m_r(seed)
    {}

    int below(int n) { return int(m_r.bounded(quint32(n))); }

    template <typename T, std::size_t N>
    const T& pick(const T (&a)[N])
    {
        return a[below(int(N))];
    }

    QByteArray ini()
    {
        static const char* lines[] =
        {
            "[Main]",    " [ main ] ", "[Other]",
            "[Ä]",       "[ä]",        "key=val",
            " Key = v ", "KEY=",       "a=b=c",
            "; comment", "# hash",     "",
            "   ",       "noequals",   "=x",
            "ä=1",       "Ä = 2",      "[]",
            "[x",        "x]",         "\t[Main]\t",
            "dup=1",     "dup=2",      "\xc2\xa0spaced\xc2\xa0=\xc2\xa0nbsp\xc2\xa0"
        };

        const char* eol = below(3) == 0 ? "\r\n" : "\n";
        QByteArray out;

        const int n = below(14);
        for (int i = 0; i < n; ++i)
        {
            out += QByteArray(pick(lines)) + eol;
        }

        if (below(4) == 0 && !out.isEmpty())
        {
            out.chop(int(qstrlen(eol))); // no final line ending
        }

        return out;
    }

    QString name()
    {
        static const char* names[] =
        {
            "Main", "main", "MAIN", "Other", "Ä", "ä", "key", "Key", "dup", "a", "ä", "spaced", "new", " main"
        };

        return QString::fromUtf8(pick(names));
    }

    Json json(int depth = 0)
    {
        const int kind = below(depth > 3 ? 5 : 7);
        switch (kind)
        {
        case 0:
            return Json(nullptr);
        case 1:
            return Json(below(2) == 0);
        case 2:
        {
            static const double nums[] = { 0, 1, -1, 0.5, 0.1, 1e20, 123456789012, -3.25, 1e-7, 2.5e300 };
            return Json(pick(nums));
        }
        case 3:
        case 4:
        {
            static const char* s[] = { "", "x", "é", "a\"b", "line\nbreak", "\\", "\xf0\x9f\x98\x80" };
            return Json(pick(s));
        }
        case 5:
        {
            Json::Array a;

            for (int i = below(4); i > 0; --i)
            {
                a.push_back(json(depth + 1));
            }

            return Json(std::move(a));
        }
        default:
        {
            Json o = Json::Object{};

            for (int i = below(4); i > 0; --i)
            {
                o.set(key().toStdString(), json(depth + 1));
            }

            return o;
        }
        }
    }

    QString key()
    {
        static const char* k[] = { "a", "b", "c", "é", "Z", "a b", "k1" };
        return QString::fromUtf8(pick(k));
    }

    QString path()
    {
        static const char* good[] =
        {
            "a", "b", "c", "é", "Z", "a b", "[0]", "a[0]", "b[1]", "c[2][0]", "[3]", "[0][1]", "a[1]", "[1]"
        };

        static const char* bad[] =
        {
            "", "x]", "a[", "a[x]", "a[100000]", "a[100001]", "a[99999999999]", "a[]", "[-1]"
        };

        QStringList ps;

        for (int i = below(3) + 1; i > 0; --i)
        {
            ps << QString::fromUtf8(below(8) == 0 ? pick(bad) : pick(good));
        }

        return ps.join(u'.');
    }

    QString value()
    {
        static const char* v[] =
        {
            "plain", "", "json:1", "json:\"s\"", "json:[1,2]", "json:{\"z\":null}", "json:", "json:1,2", "json:{bad",
            "json:true", "json:0.1", "json:{\"d\":1,\"d\":2}", "é"
        };

        return QString::fromUtf8(pick(v));
    }

private:
    QRandomGenerator m_r;
};

} // namespace

class TstUdsTextEdit : public QObject
{
public:
    void iniMatchesQt()
    {
        Gen g(20261219);
        for (int round = 0; round < 4000; ++round)
        {
            const QByteArray raw = g.ini();
            reference::Ini ref = reference::Ini::parse(raw);
            IniText ini = IniText::parse(raw.toStdString());
            UPDRAFT_COMPARE(QByteArray::fromStdString(ini.serialize()), ref.serialize());

            for (int step = 0; step < 6; ++step)
            {
                const QString sec = g.name(), key = g.name(), val = g.name();
                switch (g.below(3))
                {
                case 0:
                    ref.set(sec, key, val);
                    ini.set(sec.toStdString(), key.toStdString(), val.toStdString());
                    break;
                case 1:
                    UPDRAFT_COMPARE(ini.remove(sec.toStdString(), key.toStdString()), ref.remove(sec, key));
                    break;
                default:
                {
                    const auto a = ref.get(sec, key);
                    const auto b = ini.get(sec.toStdString(), key.toStdString());
                    UPDRAFT_COMPARE(bool(b), bool(a));

                    if (a)
                    {
                        UPDRAFT_COMPARE(q(*b), *a);
                    }
                }
                }

                REQUIRE_MESSAGE(QByteArray::fromStdString(ini.serialize()) == ref.serialize(), raw.constData());
            }
        }
    }

    void jsonSetAndGetMatchQt()
    {
        Gen g(42);
        int written = 0, refused = 0;

        for (int round = 0; round < 6000; ++round)
        {
            Json docJson = g.below(4) == 0   ? Json(Json::Array{ g.json(1), g.json(1) })
                           : g.below(6) == 0 ? g.json()
                                             : Json(Json::Object{});

            if (docJson.isObject())
            {
                for (int k = g.below(4); k > 0; --k)
                {
                    docJson.set(g.key().toStdString(), g.json(1));
                }
            }

            const QByteArray file = QByteArray::fromStdString(docJson.dump(g.below(2) ? -1 : 2));
            const bool fileIsContainer = docJson.isObject() || docJson.isArray();
            const QByteArray* maybe = g.below(5) == 0 ? nullptr : &file;

            if (maybe && !fileIsContainer)
            {
                continue; // Qt reads a bare value as an empty object; such files are refused now
            }

            const QString path = g.path(), value = g.value();
            QByteArray a, b;
            const QString ea = reference::jsonSet(maybe, path, value, &a);
            const QString eb = jsonSet(maybe, path, value, &b);
            REQUIRE_MESSAGE(ea == eb, qPrintable(path + " " + value + ": " + ea + " | " + eb));
            REQUIRE_MESSAGE(a == b, qPrintable(path + " " + value + "\n" + a + "\n" + b));
            (ea.isEmpty() ? written : refused)++;
            const auto ga = reference::jsonGet(file, path);
            const auto gb = jsonGet(file, path);
            REQUIRE_MESSAGE(bool(ga) == bool(gb), qPrintable(path + " in " + file));

            if (ga)
            {
                REQUIRE_MESSAGE(*ga == *gb, qPrintable(path + ": " + *ga + " | " + *gb));
            }
        }

        REQUIRE_MESSAGE((written > 600 && refused > 500),
                        qPrintable(QString("%1 written, %2 refused").arg(written).arg(refused)));
    }

    void envSnippetMatchesQt()
    {
        QRandomGenerator r(99);
        static const char* names[] = { "JAVA_HOME", "A", "a", "Z_1", "_x", "LANG" };
        static const char* values[] = { "", "/opt/a b", "it's", "é", "$HOME", "a'b'c", "line\nbreak", "%s %1" };
        static const char* dirs[] = { "/opt/acme/bin", "/a b", "/it's", "/é", " /pad ", "/x\ty" };
        for (int round = 0; round < 3000; ++round)
        {
            reference::Model ref;
            EnvSnippet mine;

            for (int i = r.bounded(4); i > 0; --i)
            {
                const char *n = names[r.bounded(int(std::size(names)))], *v = values[r.bounded(int(std::size(values)))];
                ref.vars.insert(QString::fromUtf8(n), QString::fromUtf8(v));
                mine.vars[n] = v;
            }

            for (int i = r.bounded(3); i > 0; --i)
            {
                const char* d = dirs[r.bounded(int(std::size(dirs)))];
                (r.bounded(2) ? ref.append : ref.prepend) << QString::fromUtf8(d);
            }

            for (const QString& d : ref.append)
            {
                mine.append.push_back(d.toStdString());
            }

            for (const QString& d : ref.prepend)
            {
                mine.prepend.push_back(d.toStdString());
            }

            const QByteArray shell = reference::renderShell(ref, "acme.app");
            UPDRAFT_COMPARE(QByteArray::fromStdString(mine.toShell("acme.app")), shell);
            // read back what Qt wrote: the same model
            const EnvSnippet back = EnvSnippet::fromShell(shell.toStdString());
            UPDRAFT_COMPARE(back.toShell("acme.app"), mine.toShell("acme.app"));
            // a mangled model line reads as Qt read it (no raw control characters: Qt took those inside strings, which
            // JSON forbids; Updraft never writes them, it escapes them)
            QByteArray bad = shell;

            if (!bad.isEmpty())
            {
                bad[r.bounded(int(bad.size()))] = "{}[]\",:x"[r.bounded(8)];
            }

            // Qt also took JSON that is not JSON (unknown escapes such as "\}"): such a line now reads as no model
            const QByteArray mine2 = QByteArray::fromStdString(EnvSnippet::fromShell(bad.toStdString()).toShell("i"));
            const QByteArray qt2 = reference::renderShell(reference::loadModel(bad), "i");
            const QByteArray none = QByteArray::fromStdString(EnvSnippet().toShell("i"));
            const int at = bad.indexOf("# updraft-model: ");
            const QByteArray line = at < 0 ? QByteArray() : bad.mid(at + 17, bad.indexOf('\n', at) - at - 17);
            updraft::base::Json::ParseOptions lax;
            lax.refuseDuplicateKeys = false;

            if (at >= 0 && !Json::parse(line.toStdString(), nullptr, lax))
            {
                UPDRAFT_COMPARE(mine2, none);
            }
            else
            {
                UPDRAFT_COMPARE(mine2, qt2);
            }

            // paths.d
            QByteArray list;

            for (const QString& d : ref.prepend + ref.append)
            {
                list += d.toUtf8() + (r.bounded(5) ? "\n" : "\n\n");
            }

            QStringList got;

            for (const std::string& d : EnvSnippet::fromPathsD(list.toStdString()).append)
            {
                got << QString::fromStdString(d);
            }

            UPDRAFT_COMPARE(got, reference::pathsD(list));
        }
    }

    // Changes from the Qt code, on purpose.
    void refusesWhatQtMisread()
    {
        std::string err;
        REQUIRE(!JsonPath::document("5", &err)); // Qt took a bare value for an empty object and overwrote it
        REQUIRE(!JsonPath::document("{\"a\":1} x", &err));
        const auto dup = JsonPath::document("{\"a\":1,\"a\":2}", &err);
        REQUIRE(dup);
        UPDRAFT_COMPARE((*dup)["a"].asNumber(), 2.0); // the last one wins, as in Qt
        // INI text that is not UTF-8 keeps its bytes (Qt replaced them with U+FFFD on every write)
        IniText ini = IniText::parse("[S]\nraw=\xff\xfe\n");
        ini.set("S", "k", "v");
        UPDRAFT_COMPARE(ini.serialize(), std::string("[S]\nraw=\xff\xfe\nk=v\n"));
    }
};

UPDRAFT_CASE(TstUdsTextEdit, iniMatchesQt)
UPDRAFT_CASE(TstUdsTextEdit, jsonSetAndGetMatchQt)
UPDRAFT_CASE(TstUdsTextEdit, envSnippetMatchesQt)
UPDRAFT_CASE(TstUdsTextEdit, refusesWhatQtMisread)
