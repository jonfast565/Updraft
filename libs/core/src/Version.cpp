#include "updraft/core/Version.h"

#include <QRegularExpression>

#include <algorithm>

namespace updraft {

namespace {
const QRegularExpression &semverRe()
{
    // From semver.org's recommended regex, with optional leading 'v'.
    static const QRegularExpression re(QStringLiteral(
        R"(^v?(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*))"
        R"((?:-((?:0|[1-9]\d*|\d*[a-zA-Z-][0-9a-zA-Z-]*)(?:\.(?:0|[1-9]\d*|\d*[a-zA-Z-][0-9a-zA-Z-]*))*))?)"
        R"((?:\+([0-9a-zA-Z-]+(?:\.[0-9a-zA-Z-]+)*))?$)"));
    return re;
}

bool isNumeric(const QString &s, qulonglong *out)
{
    bool ok = false;
    *out = s.toULongLong(&ok);
    return ok && !s.isEmpty() && std::all_of(s.begin(), s.end(), [](QChar c) { return c.isDigit(); });
}

int cmpInt(qulonglong a, qulonglong b) { return a < b ? -1 : (a > b ? 1 : 0); }
} // namespace

Version::Version(int major, int minor, int patch, QStringList pre, QString build)
    : m_major(major), m_minor(minor), m_patch(patch), m_pre(std::move(pre)), m_build(std::move(build))
{
}

std::optional<Version> Version::parse(QStringView text)
{
    const auto m = semverRe().matchView(text.trimmed());
    if (!m.hasMatch())
        return std::nullopt;
    bool ok1 = false, ok2 = false, ok3 = false;
    Version v;
    v.m_major = m.captured(1).toInt(&ok1);
    v.m_minor = m.captured(2).toInt(&ok2);
    v.m_patch = m.captured(3).toInt(&ok3);
    if (!ok1 || !ok2 || !ok3)
        return std::nullopt; // overflow
    if (m.hasCaptured(4) && !m.captured(4).isEmpty())
        v.m_pre = m.captured(4).split(u'.');
    if (m.hasCaptured(5))
        v.m_build = m.captured(5);
    return v;
}

QString Version::toString() const
{
    QString s = QStringLiteral("%1.%2.%3").arg(m_major).arg(m_minor).arg(m_patch);
    if (!m_pre.isEmpty())
        s += u'-' + m_pre.join(u'.');
    if (!m_build.isEmpty())
        s += u'+' + m_build;
    return s;
}

int Version::compare(const Version &a, const Version &b)
{
    if (int c = cmpInt(a.m_major, b.m_major)) return c;
    if (int c = cmpInt(a.m_minor, b.m_minor)) return c;
    if (int c = cmpInt(a.m_patch, b.m_patch)) return c;

    // A version without pre-release has higher precedence.
    if (a.m_pre.isEmpty() || b.m_pre.isEmpty())
        return a.m_pre.isEmpty() == b.m_pre.isEmpty() ? 0 : (a.m_pre.isEmpty() ? 1 : -1);

    const qsizetype n = std::min(a.m_pre.size(), b.m_pre.size());
    for (qsizetype i = 0; i < n; ++i) {
        const QString &x = a.m_pre[i];
        const QString &y = b.m_pre[i];
        qulonglong nx = 0, ny = 0;
        const bool xn = isNumeric(x, &nx);
        const bool yn = isNumeric(y, &ny);
        if (xn && yn) {
            if (int c = cmpInt(nx, ny)) return c;
        } else if (xn != yn) {
            return xn ? -1 : 1; // numeric identifiers have lower precedence
        } else if (int c = x.compare(y, Qt::CaseSensitive)) {
            return c < 0 ? -1 : 1; // ASCII order
        }
    }
    return cmpInt(a.m_pre.size(), b.m_pre.size());
}

std::optional<VersionRange> VersionRange::parse(QStringView text)
{
    VersionRange r;
    r.m_text = text.trimmed().toString();
    const QStringList parts = r.m_text.split(QRegularExpression(QStringLiteral("[\\s,]+")), Qt::SkipEmptyParts);
    for (const QString &p : parts) {
        if (p == u"*")
            continue;
        Op op = Op::Eq;
        QStringView rest = p;
        if (rest.startsWith(u">=")) { op = Op::Ge; rest = rest.mid(2); }
        else if (rest.startsWith(u"<=")) { op = Op::Le; rest = rest.mid(2); }
        else if (rest.startsWith(u'>')) { op = Op::Gt; rest = rest.mid(1); }
        else if (rest.startsWith(u'<')) { op = Op::Lt; rest = rest.mid(1); }
        else if (rest.startsWith(u'=')) { op = Op::Eq; rest = rest.mid(1); }
        const auto v = Version::parse(rest);
        if (!v)
            return std::nullopt;
        r.m_comparators.push_back({op, *v});
    }
    return r;
}

bool VersionRange::contains(const Version &v) const
{
    for (const auto &c : m_comparators) {
        const int cmp = Version::compare(v, c.v);
        bool ok = false;
        switch (c.op) {
        case Op::Eq: ok = cmp == 0; break;
        case Op::Lt: ok = cmp < 0; break;
        case Op::Le: ok = cmp <= 0; break;
        case Op::Gt: ok = cmp > 0; break;
        case Op::Ge: ok = cmp >= 0; break;
        }
        if (!ok)
            return false;
    }
    return true;
}

} // namespace updraft
