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

namespace reference {

struct Ini {
    QStringList lines;
    QString eol = QStringLiteral("\n");

    static Ini parse(const QByteArray &raw)
    {
        Ini ini;
        QString text = QString::fromUtf8(raw);
        if (text.contains(QStringLiteral("\r\n"))) ini.eol = QStringLiteral("\r\n");
        text.remove(u'\r');
        ini.lines = text.split(u'\n');
        if (!ini.lines.isEmpty() && ini.lines.last().isEmpty()) ini.lines.removeLast();
        return ini;
    }

    static bool header(const QString &line, QString *name)
    {
        const QString t = line.trimmed();
        if (t.size() < 2 || t.front() != u'[' || t.back() != u']') return false;
        *name = t.mid(1, t.size() - 2).trimmed();
        return true;
    }
    QPair<int, int> section(const QString &sec) const
    {
        for (int i = 0; i < lines.size(); ++i) {
            QString n;
            if (header(lines[i], &n) && n.compare(sec, Qt::CaseInsensitive) == 0) {
                int j = i + 1;
                while (j < lines.size() && !header(lines[j], &n)) ++j;
                return {i + 1, j};
            }
        }
        return {-1, -1};
    }
    int findKey(int b, int e, const QString &key) const
    {
        for (int i = b; i < e; ++i) {
            const QString t = lines[i].trimmed();
            if (t.isEmpty() || t.startsWith(u';') || t.startsWith(u'#')) continue;
            const int eq = t.indexOf(u'=');
            if (eq > 0 && t.left(eq).trimmed().compare(key, Qt::CaseInsensitive) == 0) return i;
        }
        return -1;
    }
    void set(const QString &sec, const QString &key, const QString &val)
    {
        const auto [b, e] = section(sec);
        const QString line = key + u'=' + val;
        if (b < 0) {
            if (!lines.isEmpty() && !lines.last().trimmed().isEmpty()) lines << QString();
            lines << u'[' + sec + u']' << line;
            return;
        }
        const int k = findKey(b, e, key);
        if (k >= 0) { lines[k] = line; return; }
        int at = e;
        while (at > b && lines[at - 1].trimmed().isEmpty()) --at;
        lines.insert(at, line);
    }
    bool remove(const QString &sec, const QString &key)
    {
        const auto [b, e] = section(sec);
        if (b < 0) return false;
        const int k = findKey(b, e, key);
        if (k < 0) return false;
        lines.removeAt(k);
        return true;
    }
    std::optional<QString> get(const QString &sec, const QString &key) const
    {
        const auto [b, e] = section(sec);
        if (b < 0) return std::nullopt;
        const int k = findKey(b, e, key);
        if (k < 0) return std::nullopt;
        const QString t = lines[k].trimmed();
        return t.mid(t.indexOf(u'=') + 1).trimmed();
    }
};

struct Seg {
    QString key;
    int index = -1;
    bool isIndex() const { return index >= 0; }
};

bool parsePath(const QString &path, QList<Seg> *out, QString *err)
{
    static const QRegularExpression part(QStringLiteral("^([^\\[\\]]*)((?:\\[[0-9]+\\])*)$"));
    static const QRegularExpression idx(QStringLiteral("\\[([0-9]+)\\]"));
    if (path.isEmpty()) { *err = QStringLiteral("empty JSON path"); return false; }
    for (const QString &p : path.split(u'.')) {
        const auto m = part.match(p);
        if (!m.hasMatch() || (m.captured(1).isEmpty() && m.captured(2).isEmpty())) {
            *err = QStringLiteral("invalid JSON path '%1'").arg(path);
            return false;
        }
        if (!m.captured(1).isEmpty()) out->append({m.captured(1), -1});
        auto it = idx.globalMatch(m.captured(2));
        while (it.hasNext()) {
            bool ok = false;
            const int n = it.next().captured(1).toInt(&ok);
            if (!ok || n > 100000) { *err = QStringLiteral("array index out of range in '%1'").arg(path); return false; }
            out->append({QString(), n});
        }
    }
    return true;
}

QJsonValue setPath(const QJsonValue &cur, const QList<Seg> &segs, int i, const QJsonValue &val, QString *err)
{
    if (i == segs.size()) return val;
    const Seg &s = segs[i];
    if (s.isIndex()) {
        if (!cur.isArray() && !cur.isUndefined() && !cur.isNull()) { *err = QStringLiteral("value is not an array at [%1]").arg(s.index); return {}; }
        QJsonArray arr = cur.toArray();
        if (s.index > arr.size()) { *err = QStringLiteral("array index %1 is past the end").arg(s.index); return {}; }
        const QJsonValue child = setPath(s.index < arr.size() ? arr[s.index] : QJsonValue(QJsonValue::Undefined), segs, i + 1, val, err);
        if (!err->isEmpty()) return {};
        if (s.index == arr.size()) arr.append(child); else arr[s.index] = child;
        return arr;
    }
    if (!cur.isObject() && !cur.isUndefined() && !cur.isNull()) { *err = QStringLiteral("value is not an object at '%1'").arg(s.key); return {}; }
    QJsonObject obj = cur.toObject();
    const QJsonValue child = setPath(obj.value(s.key), segs, i + 1, val, err);
    if (!err->isEmpty()) return {};
    obj[s.key] = child;
    return obj;
}









} // namespace reference

namespace {





} // namespace

class TstUdsTextEdit : public QObject {
public:


    // Mutation fuzz: paths and INI bytes with random edits; the path parser accepts exactly what Qt's did.
    void mutatedInputs()
    {
        QRandomGenerator r(7);
        const QByteArray alphabet = "ab.[]0123456789x]\xc3\xa9 [\x00";
        const QByteArray seeds[] = {"a.b[2].c", "[0][1]", "x[100000]", "a.b", "é[3].k"};
        for (int i = 0; i < 20000; ++i) {
            QByteArray s = seeds[r.bounded(int(std::size(seeds)))];
            for (int m = r.bounded(4); m >= 0; --m) {
                const int at = s.isEmpty() ? 0 : r.bounded(int(s.size()) + 1);
                switch (r.bounded(3)) {
                case 0: s.insert(at, alphabet[r.bounded(int(alphabet.size()))]); break;
                case 1: if (at < s.size()) s.remove(at, 1); break;
                default: if (at < s.size()) s[at] = alphabet[r.bounded(int(alphabet.size()))];
                }
            }
            const QString path = QString::fromUtf8(s);
            QList<reference::Seg> segs;
            QString qe;
            std::string e;
            const bool qtOk = reference::parsePath(path, &segs, &qe);
            const auto mine = JsonPath::parse(path.toStdString(), &e);
            REQUIRE_MESSAGE(qtOk == bool(mine), s.toHex().constData());
            if (!qtOk) UPDRAFT_COMPARE(QString::fromStdString(e), qe);
            IniText ini = IniText::parse(std::string(s.constData(), std::size_t(s.size())));
            ini.set("a", "b", "c");
            REQUIRE(ini.get("a", "b").value_or("") == "c");
        }
    }


};

UPDRAFT_CASE(TstUdsTextEdit, mutatedInputs)
