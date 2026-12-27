#include "Ini.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStringList>
#include <doctest/doctest.h>
#include <cmath>
#include <cstring>
#include <QtCore>
#include <optional>
#include <QByteArray>
#include <QString>

namespace reference
{

Ini Ini::parse(const QByteArray& raw)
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

bool Ini::header(const QString& line, QString* name)
{
    const QString t = line.trimmed();

    if (t.size() < 2 || t.front() != u'[' || t.back() != u']')
    {
        return false;
    }

    *name = t.mid(1, t.size() - 2).trimmed();
    return true;
}

QPair<int, int> Ini::section(const QString& sec) const
{
    for (int i = 0; i < lines.size(); ++i)
    {
        QString n;

        if (!header(lines[i], &n) || n.compare(sec, Qt::CaseInsensitive) != 0)
        {
            continue;
        }

        int j = i + 1;

        while (j < lines.size() && !header(lines[j], &n))
        {
            ++j;
        }

        return { i + 1, j };
    }

    return { -1, -1 };
}

int Ini::findKey(int b, int e, const QString& key) const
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

void Ini::set(const QString& sec, const QString& key, const QString& val)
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

bool Ini::remove(const QString& sec, const QString& key)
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

std::optional<QString> Ini::get(const QString& sec, const QString& key) const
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

} // namespace reference
