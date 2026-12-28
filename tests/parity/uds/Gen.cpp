#include "Gen.h"

#include "updraft/base/Json.h"

#include <QStringList>
#include <cmath>
#include <cstring>
#include <QtCore>
#include <QByteArray>
#include <QString>

QByteArray Gen::ini()
{
    static const char* lines[] =
    {
        "[Main]",    " [ main ] ", "[Other]",    "[Ä]",       "[ä]",    "key=val",
        " Key = v ", "KEY=",       "a=b=c",      "; comment", "# hash", "",
        "   ",       "noequals",   "=x",         "ä=1",       "Ä = 2",  "[]",
        "[x",        "x]",         "\t[Main]\t", "dup=1",     "dup=2",  "\xc2\xa0spaced\xc2\xa0=\xc2\xa0nbsp\xc2\xa0"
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

updraft::base::Json Gen::json(int depth)
{
    const int kind = below(depth > 3 ? 5 : 7);
    switch (kind)
    {
    case 0:
        return updraft::base::Json(nullptr);
    case 1:
        return updraft::base::Json(below(2) == 0);
    case 2:
    {
        static const double nums[] = { 0, 1, -1, 0.5, 0.1, 1e20, 123456789012, -3.25, 1e-7, 2.5e300 };

        return updraft::base::Json(pick(nums));
    }
    case 3:
    case 4:
    {
        static const char* s[] = { "", "x", "é", "a\"b", "line\nbreak", "\\", "\xf0\x9f\x98\x80" };

        return updraft::base::Json(pick(s));
    }
    case 5:
    {
        updraft::base::Json::Array object;

        for (int i = below(4); i > 0; --i)
        {
            object.push_back(json(depth + 1));
        }

        return updraft::base::Json(std::move(object));
    }
    default:
    {
        updraft::base::Json object = updraft::base::Json::Object{};

        for (int i = below(4); i > 0; --i)
        {
            object.set(key().toStdString(), json(depth + 1));
        }

        return object;
    }
    }
}

QString Gen::path()
{
    static const char* good[] =
    {
        "a", "b", "c", "é", "Z", "a b", "[0]", "a[0]", "b[1]", "c[2][0]", "[3]", "[0][1]", "a[1]", "[1]"
    };

    static const char* bad[] = { "", "x]", "a[", "a[x]", "a[100000]", "a[100001]", "a[99999999999]", "a[]", "[-1]" };

    QStringList ps;

    for (int i = below(3) + 1; i > 0; --i)
    {
        ps << QString::fromUtf8(below(8) == 0 ? pick(bad) : pick(good));
    }

    return ps.join(u'.');
}

QString Gen::value()
{
    static const char* v[] =
    {
        "plain", "", "json:1", "json:\"s\"", "json:[1,2]", "json:{\"z\":null}", "json:", "json:1,2", "json:{bad",
        "json:true", "json:0.1", "json:{\"d\":1,\"d\":2}", "é"
    };

    return QString::fromUtf8(pick(v));
}
