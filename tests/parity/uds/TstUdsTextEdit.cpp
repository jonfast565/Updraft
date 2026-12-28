// IniText, JsonPath and EnvSnippet against the Qt code they replace (kept below in `reference`, as it was in
// OpsText.cpp and OpsEnvVars.cpp).
#include "Gen.h"
#include "Ini.h"
#include "Model.h"
#include "Seg.h"
#include "support/Test.h"
#include "updraft/uds/EnvSnippet.h"
#include "updraft/uds/IniText.h"
#include "updraft/uds/JsonPath.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStringList>
#include <QtCore>
#include <QJsonValue>
#include <QList>
#include <QObject>

using namespace updraft::uds;
using updraft::base::Json;

namespace reference
{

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
        const auto match = part.match(p);

        if (!match.hasMatch() || (match.captured(1).isEmpty() && match.captured(2).isEmpty()))
        {
            *err = QStringLiteral("invalid JSON path '%1'").arg(path);

            return false;
        }

        if (!match.captured(1).isEmpty())
        {
            out->append({ match.captured(1), -1 });
        }

        auto it = idx.globalMatch(match.captured(2));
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

    const Seg& seg = segs[i];

    if (seg.isIndex())
    {
        if (!cur.isArray() && !cur.isUndefined() && !cur.isNull())
        {
            *err = QStringLiteral("value is not an array at [%1]").arg(seg.index);

            return {};
        }

        QJsonArray arr = cur.toArray();

        if (seg.index > arr.size())
        {
            *err = QStringLiteral("array index %1 is past the end").arg(seg.index);

            return {};
        }

        const QJsonValue child =
            setPath(seg.index < arr.size() ? arr[seg.index] : QJsonValue(QJsonValue::Undefined), segs, i + 1, val, err);

        if (!err->isEmpty())
        {
            return {};
        }

        if (seg.index == arr.size())
        {
            arr.append(child);
        }
        else
        {
            arr[seg.index] = child;
        }

        return arr;
    }

    if (!cur.isObject() && !cur.isUndefined() && !cur.isNull())
    {
        *err = QStringLiteral("value is not an object at '%1'").arg(seg.key);

        return {};
    }

    QJsonObject obj = cur.toObject();
    const QJsonValue child = setPath(obj.value(seg.key), segs, i + 1, val, err);

    if (!err->isEmpty())
    {
        return {};
    }

    obj[seg.key] = child;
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

    const QJsonValue object = getPath(doc.isArray() ? QJsonValue(doc.array()) : QJsonValue(doc.object()), segs);

    if (object.isUndefined())
    {
        return std::nullopt;
    }

    if (object.isString())
    {
        return object.toString();
    }

    if (object.isBool())
    {
        return object.toBool() ? QStringLiteral("true") : QStringLiteral("false");
    }

    if (object.isDouble())
    {
        return QString::number(object.toDouble(), 'g', 17);
    }

    if (object.isNull())
    {
        return QString();
    }

    return QString::fromUtf8(
        QJsonDocument(object.isArray() ? QJsonDocument(object.toArray()) : QJsonDocument(object.toObject()))
            .toJson(QJsonDocument::Compact));
}

QString shQuote(const QString& s)
{
    QString text = s;

    text.replace(u'\'', QStringLiteral("'\\''"));
    return u'\'' + text + u'\'';
}

Model loadModel(const QByteArray& raw)
{
    Model model;

    for (const QByteArray& line : raw.split('\n'))
    {
        static const QByteArray prefix = "# updraft-model: ";

        if (!line.startsWith(prefix))
        {
            continue;
        }

        const QJsonObject document = QJsonDocument::fromJson(line.mid(prefix.size())).object();

        const QJsonObject vars = document.value(u"vars").toObject();
        for (auto it = vars.begin(); it != vars.end(); ++it)
        {
            model.vars.insert(it.key(), it.value().toString());
        }

        for (const auto& v : document.value(u"append").toArray())
        {
            model.append << v.toString();
        }

        for (const auto& v : document.value(u"prepend").toArray())
        {
            model.prepend << v.toString();
        }

        break;
    }

    return model;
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

    QString text = QStringLiteral("# Managed by Updraft for '%1'. Edits are overwritten.\n").arg(id);
    text += QStringLiteral("# updraft-model: ") +
            QString::fromUtf8(QJsonDocument(model).toJson(QJsonDocument::Compact)) + u'\n';

    for (auto it = m.vars.begin(); it != m.vars.end(); ++it)
    {
        text += QStringLiteral("export %1=%2\n").arg(it.key(), shQuote(it.value()));
    }

    for (const QString& d : m.prepend)
    {
        text +=
            QStringLiteral(
                "__updraft_d=%1; case \":$PATH:\" in *\":$__updraft_d:\"*) ;; *) PATH=\"$__updraft_d:$PATH\" ;; esac\n")
                .arg(shQuote(d));
    }

    for (const QString& d : m.append)
    {
        text +=
            QStringLiteral(
                "__updraft_d=%1; case \":$PATH:\" in *\":$__updraft_d:\"*) ;; *) PATH=\"$PATH:$__updraft_d\" ;; esac\n")
                .arg(shQuote(d));
    }

    if (!m.append.isEmpty() || !m.prepend.isEmpty())
    {
        text += QStringLiteral("export PATH; unset __updraft_d\n");
    }

    return text.toUtf8();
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

    const Json* json = jp->get(*doc);

    return json ? std::optional<QString>(q(JsonPath::text(*json))) : std::nullopt;
}

}

class TstUdsTextEdit : public QObject
{
public:
    void iniMatchesQt()
    {
        Gen gen(20261219);
        for (int round = 0; round < 4000; ++round)
        {
            const QByteArray raw = gen.ini();
            reference::Ini ref = reference::Ini::parse(raw);
            IniText ini = IniText::parse(raw.toStdString());

            UPDRAFT_COMPARE(QByteArray::fromStdString(ini.serialize()), ref.serialize());

            for (int step = 0; step < 6; ++step)
            {
                changeBoth(gen, ref, ini);
                REQUIRE_MESSAGE(QByteArray::fromStdString(ini.serialize()) == ref.serialize(), raw.constData());
            }
        }
    }

    void jsonSetAndGetMatchQt()
    {
        Gen gen(42);
        int written = 0;
        int refused = 0;

        for (int round = 0; round < 6000; ++round)
        {
            Json docJson = gen.below(4) == 0   ? Json(Json::Array{ gen.json(1), gen.json(1) })
                           : gen.below(6) == 0 ? gen.json()
                                               : Json(Json::Object{});

            if (docJson.isObject())
            {
                for (int k = gen.below(4); k > 0; --k)
                {
                    docJson.set(gen.key().toStdString(), gen.json(1));
                }
            }

            const QByteArray file = QByteArray::fromStdString(docJson.dump(gen.below(2) ? -1 : 2));
            const bool fileIsContainer = docJson.isObject() || docJson.isArray();
            const QByteArray* maybe = gen.below(5) == 0 ? nullptr : &file;

            if (maybe && !fileIsContainer)
            {
                continue; // Qt reads a bare value as an empty object; such files are refused now
            }

            const QString path = gen.path();
            const QString value = gen.value();
            QByteArray text;
            QByteArray otherText;
            const QString ea = reference::jsonSet(maybe, path, value, &text);
            const QString eb = jsonSet(maybe, path, value, &otherText);

            REQUIRE_MESSAGE(ea == eb, qPrintable(path + " " + value + ": " + ea + " | " + eb));
            REQUIRE_MESSAGE(text == otherText, qPrintable(path + " " + value + "\n" + text + "\n" + otherText));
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
        QRandomGenerator generator(99);
        static const char* names[] = { "JAVA_HOME", "A", "a", "Z_1", "_x", "LANG" };
        static const char* values[] = { "", "/opt/a b", "it's", "é", "$HOME", "a'b'c", "line\nbreak", "%s %1" };
        static const char* dirs[] = { "/opt/acme/bin", "/a b", "/it's", "/é", " /pad ", "/x\ty" };
        for (int round = 0; round < 3000; ++round)
        {
            reference::Model ref;
            EnvSnippet mine;

            for (int i = generator.bounded(4); i > 0; --i)
            {
                const char* n = names[generator.bounded(int(std::size(names)))];
                const char* v = values[generator.bounded(int(std::size(values)))];

                ref.vars.insert(QString::fromUtf8(n), QString::fromUtf8(v));
                mine.vars[n] = v;
            }

            for (int i = generator.bounded(3); i > 0; --i)
            {
                const char* d = dirs[generator.bounded(int(std::size(dirs)))];

                (generator.bounded(2) ? ref.append : ref.prepend) << QString::fromUtf8(d);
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
                bad[generator.bounded(int(bad.size()))] = "{}[]\",:x"[generator.bounded(8)];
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
                list += d.toUtf8() + (generator.bounded(5) ? "\n" : "\n\n");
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

private:
    // One random step, the same for both: a value is set, removed or read.
    static void changeBoth(Gen& gen, reference::Ini& ref, IniText& ini)
    {
        const QString section = gen.name();
        const QString key = gen.name();
        const QString value = gen.name();
        switch (gen.below(3))
        {
        case 0:
            ref.set(section, key, value);
            ini.set(section.toStdString(), key.toStdString(), value.toStdString());
            break;
        case 1:
            UPDRAFT_COMPARE(ini.remove(section.toStdString(), key.toStdString()), ref.remove(section, key));
            break;
        default:
        {
            const auto want = ref.get(section, key);
            const auto got = ini.get(section.toStdString(), key.toStdString());

            UPDRAFT_COMPARE(bool(got), bool(want));

            if (want)
            {
                UPDRAFT_COMPARE(q(*got), *want);
            }
        }
        }
    }
};

UPDRAFT_CASE(TstUdsTextEdit, iniMatchesQt)
UPDRAFT_CASE(TstUdsTextEdit, jsonSetAndGetMatchQt)
UPDRAFT_CASE(TstUdsTextEdit, envSnippetMatchesQt)
UPDRAFT_CASE(TstUdsTextEdit, refusesWhatQtMisread)
