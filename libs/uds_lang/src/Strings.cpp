#include "updraft/uds/Strings.h"
#include "updraft/core/Version.h"

using updraft::Version;

namespace updraft::uds {

namespace {
bool isNameChar(QChar c) { return c.isLetterOrNumber() && c.unicode() < 128 ? true : c == u'_'; }

std::optional<QChar> escapeChar(QChar c)
{
    switch (c.unicode()) {
    case 'n': return QChar(u'\n');
    case 'r': return QChar(u'\r');
    case 't': return QChar(u'\t');
    case '"': return QChar(u'"');
    case '\'': return QChar(u'\'');
    case '`': return QChar(u'`');
    case '\\': return QChar(u'\\');
    }
    return std::nullopt;
}

// Walks the string; `onText` receives literal text, `var` receives variable names.
template <typename OnText, typename OnVar>
bool walk(const QString &s, OnText &&onText, OnVar &&var, QString *error)
{
    for (qsizetype i = 0; i < s.size(); ++i) {
        const QChar c = s[i];
        if (c != u'$') {
            onText(c);
            continue;
        }
        if (i + 1 >= s.size()) {
            if (error) *error = QStringLiteral("stray '$' at end of string (use $$ for a literal $)");
            return false;
        }
        const QChar n = s[i + 1];
        if (n == u'$') {
            onText(QChar(u'$'));
            ++i;
        } else if (n == u'\\') {
            if (i + 2 >= s.size() || !escapeChar(s[i + 2])) {
                if (error) *error = QStringLiteral("invalid escape '$\\%1'").arg(i + 2 < s.size() ? QString(s[i + 2]) : QString());
                return false;
            }
            onText(*escapeChar(s[i + 2]));
            i += 2;
        } else if (n == u'(') {
            const qsizetype end = s.indexOf(u')', i + 2);
            if (end < 0 || end == i + 2) {
                if (error) *error = QStringLiteral("unterminated or empty $(...) reference");
                return false;
            }
            const QString name = s.mid(i + 2, end - i - 2).toUpper();
            for (QChar ch : name)
                if (!isNameChar(ch)) {
                    if (error) *error = QStringLiteral("invalid variable name '%1'").arg(name);
                    return false;
                }
            if (!var(name, error)) return false;
            i = end;
        } else if (isNameChar(n)) {
            qsizetype j = i + 1;
            while (j < s.size() && isNameChar(s[j])) ++j;
            if (!var(s.mid(i + 1, j - i - 1).toUpper(), error)) return false;
            i = j - 1;
        } else {
            if (error) *error = QStringLiteral("stray '$' (use $$ for a literal $)");
            return false;
        }
    }
    return true;
}
} // namespace

bool validateInterpolation(const QString &s, const std::function<bool(const QString &)> &onVar, QString *error)
{
    return walk(
        s, [](QChar) {},
        [&](const QString &name, QString *err) {
            if (onVar(name)) return true;
            if (err) *err = QStringLiteral("undefined variable $%1").arg(name);
            return false;
        },
        error);
}

std::optional<QString> interpolate(const QString &s,
                                   const std::function<std::optional<QString>(const QString &)> &lookup, QString *error)
{
    QString out;
    out.reserve(s.size());
    const bool ok = walk(
        s, [&](QChar c) { out += c; },
        [&](const QString &name, QString *err) {
            const auto v = lookup(name);
            if (!v) {
                if (err) *err = QStringLiteral("undefined variable $%1").arg(name);
                return false;
            }
            out += *v;
            return true;
        },
        error);
    if (!ok) return std::nullopt;
    return out;
}

bool hasVariables(const QString &s)
{
    bool found = false;
    walk(
        s, [](QChar) {}, [&](const QString &, QString *) { found = true; return true; }, nullptr);
    return found;
}

std::optional<QString> unescapeLiteral(const QString &s)
{
    return interpolate(s, [](const QString &) { return std::nullopt; }, nullptr);
}

QString normalizePath(const QString &p)
{
    QString out = p;
    out.replace(u'\\', u'/');
    return out;
}

bool compareValues(const QString &op, const QString &a, const QString &b)
{
    bool oa = false, ob = false;
    const qlonglong ia = a.trimmed().toLongLong(&oa);
    const qlonglong ib = b.trimmed().toLongLong(&ob);
    int cmp;
    if (oa && ob)
        cmp = ia < ib ? -1 : (ia > ib ? 1 : 0);
    else {
        const int c = a.compare(b, Qt::CaseSensitive);
        cmp = c < 0 ? -1 : (c > 0 ? 1 : 0);
    }
    if (op == u"==") return cmp == 0;
    if (op == u"!=") return cmp != 0;
    if (op == u"<") return cmp < 0;
    if (op == u"<=") return cmp <= 0;
    if (op == u">") return cmp > 0;
    if (op == u">=") return cmp >= 0;
    return false;
}

std::optional<bool> compareVersions(const QString &op, const QString &a, const QString &b)
{
    const auto va = Version::parse(a);
    const auto vb = Version::parse(b);
    if (!va || !vb) return std::nullopt;
    const int c = Version::compare(*va, *vb);
    if (op == u"V==") return c == 0;
    if (op == u"V!=") return c != 0;
    if (op == u"V<") return c < 0;
    if (op == u"V<=") return c <= 0;
    if (op == u"V>") return c > 0;
    if (op == u"V>=") return c >= 0;
    return std::nullopt;
}

} // namespace updraft::uds
