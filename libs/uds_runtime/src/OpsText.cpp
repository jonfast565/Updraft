#include "updraft/uds/FsUtil.h"
#include "BuiltinOps.h"

#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>

namespace updraft::uds {

namespace {
constexpr qint64 kMaxTextFile = 16 * 1024 * 1024;

// Stores the file (creating it when `existed` is false) and records created files for the uninstaller.
OpOutcome store(OpEnv &env, const QString &path, const QByteArray &data, bool existed)
{
    QString err;
    const int mode = existed ? fsu::modeOf(path) : -1;
    if (!fsu::writeFile(path, data, mode, &err)) return OpOutcome::fail(err);
    env.done();
    if (!existed) env.logInstall(QStringLiteral("file"), path);
    return {};
}

bool loadText(const QString &path, QByteArray *out, QString *err)
{
    return fsu::readFileLimited(path, kMaxTextFile, out, err);
}

// ---------- INI ----------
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
    QByteArray serialize() const { return (lines.isEmpty() ? QString() : lines.join(eol) + eol).toUtf8(); }

    static bool header(const QString &line, QString *name)
    {
        const QString t = line.trimmed();
        if (t.size() < 2 || t.front() != u'[' || t.back() != u']') return false;
        *name = t.mid(1, t.size() - 2).trimmed();
        return true;
    }
    // [begin, end) of the lines belonging to the section body; begin == -1 if the section does not exist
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

OpOutcome opFileWrite(OpEnv &env, const OpArgs &a)
{
    const QString p = env.path(a.a[0]);
    bool existed = false;
    OpOutcome out;
    if (!env.beginWrite(QStringLiteral("FileWrite"), {p}, p, &existed, &out)) return out;
    QByteArray data;
    QString err;
    if (a.flag(QStringLiteral("append")) && existed && !loadText(p, &data, &err)) return OpOutcome::fail(err);
    data += a.a[1].toUtf8();
    return store(env, p, data, existed);
}

OpOutcome opFileReplace(OpEnv &env, const OpArgs &a)
{
    const QString p = env.path(a.a[0]);
    if (a.a[1].isEmpty()) return OpOutcome::fail(QStringLiteral("FileReplace: the text to find is empty"));
    QByteArray data;
    QString err;
    if (!QFileInfo(p).isFile()) return OpOutcome::fail(QStringLiteral("%1 does not exist").arg(p));
    if (!loadText(p, &data, &err)) return OpOutcome::fail(err);
    if (!data.contains(a.a[1].toUtf8())) return {};
    bool existed = false;
    OpOutcome out;
    if (!env.beginWrite(QStringLiteral("FileReplace"), {p}, p, &existed, &out)) return out;
    data.replace(a.a[1].toUtf8(), a.a[2].toUtf8());
    return store(env, p, data, existed);
}

OpOutcome opWriteIni(OpEnv &env, const OpArgs &a)
{
    const QString p = env.path(a.a[0]);
    if (a.a[1].isEmpty() || a.a[2].isEmpty()) return OpOutcome::fail(QStringLiteral("WriteINIStr needs a section and a key"));
    QByteArray raw;
    QString err;
    if (QFileInfo(p).isFile() && !loadText(p, &raw, &err)) return OpOutcome::fail(err);
    bool existed = false;
    OpOutcome out;
    if (!env.beginWrite(QStringLiteral("WriteINIStr"), {p, a.a[1], a.a[2]}, p, &existed, &out)) return out;
    Ini ini = Ini::parse(raw);
    ini.set(a.a[1], a.a[2], a.a[3]);
    return store(env, p, ini.serialize(), existed);
}

OpOutcome opDeleteIni(OpEnv &env, const OpArgs &a)
{
    const QString p = env.path(a.a[0]);
    QByteArray raw;
    QString err;
    if (!QFileInfo(p).isFile()) return {};
    if (!loadText(p, &raw, &err)) return OpOutcome::fail(err);
    Ini ini = Ini::parse(raw);
    if (!ini.get(a.a[1], a.a[2])) return {};
    bool existed = false;
    OpOutcome out;
    if (!env.beginWrite(QStringLiteral("DeleteINIStr"), {p, a.a[1], a.a[2]}, p, &existed, &out)) return out;
    ini.remove(a.a[1], a.a[2]);
    return store(env, p, ini.serialize(), existed);
}

OpOutcome opReadIni(OpEnv &env, const OpArgs &a)
{
    const QString p = env.path(a.a[1]);
    QByteArray raw;
    QString err;
    std::optional<QString> v;
    if (QFileInfo(p).isFile() && loadText(p, &raw, &err)) v = Ini::parse(raw).get(a.a[2], a.a[3]);
    env.setVar(a.a[0], v.value_or(QString()));
    env.setVar(QStringLiteral("LASTERROR"), v ? QStringLiteral("0") : QStringLiteral("1"));
    return {};
}

// ---------- JSON ----------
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

QJsonValue getPath(QJsonValue cur, const QList<Seg> &segs)
{
    for (const Seg &s : segs) {
        if (s.isIndex()) cur = cur.isArray() ? cur.toArray().at(s.index) : QJsonValue(QJsonValue::Undefined);
        else cur = cur.isObject() ? cur.toObject().value(s.key) : QJsonValue(QJsonValue::Undefined);
        if (cur.isUndefined()) break;
    }
    return cur;
}

OpOutcome opJsonSet(OpEnv &env, const OpArgs &a)
{
    const QString p = env.path(a.a[0]);
    QList<Seg> segs;
    QString err;
    if (!parsePath(a.a[1], &segs, &err)) return OpOutcome::fail(err);
    QJsonValue val(a.a[2]);
    if (a.a[2].startsWith(QStringLiteral("json:"))) {
        QJsonParseError pe;
        const auto doc = QJsonDocument::fromJson("[" + a.a[2].mid(5).toUtf8() + "]", &pe);
        if (pe.error != QJsonParseError::NoError || doc.array().size() != 1)
            return OpOutcome::fail(QStringLiteral("invalid JSON value after 'json:'"));
        val = doc.array().at(0);
    }
    QJsonValue root{QJsonObject()};
    if (QFileInfo(p).isFile()) {
        QByteArray raw;
        if (!loadText(p, &raw, &err)) return OpOutcome::fail(err);
        QJsonParseError pe;
        const auto doc = QJsonDocument::fromJson(raw, &pe);
        if (pe.error != QJsonParseError::NoError) return OpOutcome::fail(QStringLiteral("%1 is not valid JSON: %2").arg(p, pe.errorString()));
        root = doc.isArray() ? QJsonValue(doc.array()) : QJsonValue(doc.object());
    }
    err.clear();
    const QJsonValue updated = setPath(root, segs, 0, val, &err);
    if (!err.isEmpty()) return OpOutcome::fail(err);
    bool existed = false;
    OpOutcome out;
    if (!env.beginWrite(QStringLiteral("JsonSet"), {p, a.a[1]}, p, &existed, &out)) return out;
    const QJsonDocument doc = updated.isArray() ? QJsonDocument(updated.toArray()) : QJsonDocument(updated.toObject());
    return store(env, p, doc.toJson(QJsonDocument::Indented), existed);
}

OpOutcome opJsonGet(OpEnv &env, const OpArgs &a)
{
    const QString p = env.path(a.a[1]);
    QList<Seg> segs;
    QString err;
    if (!parsePath(a.a[2], &segs, &err)) return OpOutcome::fail(err);
    QString result;
    bool found = false;
    QByteArray raw;
    if (QFileInfo(p).isFile() && loadText(p, &raw, &err)) {
        const auto doc = QJsonDocument::fromJson(raw);
        if (!doc.isNull()) {
            const QJsonValue v = getPath(doc.isArray() ? QJsonValue(doc.array()) : QJsonValue(doc.object()), segs);
            if (!v.isUndefined()) {
                found = true;
                if (v.isString()) result = v.toString();
                else if (v.isBool()) result = v.toBool() ? QStringLiteral("true") : QStringLiteral("false");
                else if (v.isDouble()) result = QString::number(v.toDouble(), 'g', 17);
                else if (v.isNull()) result.clear();
                else result = QString::fromUtf8(QJsonDocument(v.isArray() ? QJsonDocument(v.toArray()) : QJsonDocument(v.toObject())).toJson(QJsonDocument::Compact));
            }
        }
    }
    env.setVar(a.a[0], result);
    env.setVar(QStringLiteral("LASTERROR"), found ? QStringLiteral("0") : QStringLiteral("1"));
    return {};
}

} // namespace

void registerTextOps(OpRegistry &m)
{
    m.add(QStringLiteral("filewrite"), opFileWrite);
    m.add(QStringLiteral("filereplace"), opFileReplace);
    m.add(QStringLiteral("writeinistr"), opWriteIni);
    m.add(QStringLiteral("readinistr"), opReadIni);
    m.add(QStringLiteral("deleteinistr"), opDeleteIni);
    m.add(QStringLiteral("jsonset"), opJsonSet);
    m.add(QStringLiteral("jsonget"), opJsonGet);
}

} // namespace updraft::uds
