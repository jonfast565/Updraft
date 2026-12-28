// uds::Strings against the Qt implementation it replaced (kept below verbatim as the reference). Every difference fails
// unless it is listed in acceptedDifference with the reason.
#include "support/Test.h"
#include "updraft/qt_convert/QtVersion.h"
#include "updraft/uds/Strings.h"

#include <QString>
#include <QtCore>
#include <functional>
#include <optional>
#include <QObject>

namespace old
{

using updraft::QtVersion;

namespace
{

bool isNameChar(QChar c)
{
    return c.isLetterOrNumber() && c.unicode() < 128 ? true : c == u'_';
}

std::optional<QChar> escapeChar(QChar c)
{
    switch (c.unicode())
    {
    case 'n':
        return QChar(u'\n');
    case 'r':
        return QChar(u'\r');
    case 't':
        return QChar(u'\t');
    case '"':
        return QChar(u'"');
    case '\'':
        return QChar(u'\'');
    case '`':
        return QChar(u'`');
    case '\\':
        return QChar(u'\\');
    }

    return std::nullopt;
}

// Walks the string; `onText` receives literal text, `var` receives variable names.
template <typename OnText, typename OnVar>
bool walk(const QString& s, OnText&& onText, OnVar&& var, QString* error)
{
    for (qsizetype i = 0; i < s.size(); ++i)
    {
        const QChar one = s[i];
        if (one != u'$')
        {
            onText(one);
            continue;
        }

        if (i + 1 >= s.size())
        {
            if (error)
            {
                *error = QStringLiteral("stray '$' at end of string (use $$ for a literal $)");
            }

            return false;
        }

        const QChar otherOne = s[i + 1];
        if (otherOne == u'$')
        {
            onText(QChar(u'$'));
            ++i;
        }
        else if (otherOne == u'\\')
        {
            if (i + 2 >= s.size() || !escapeChar(s[i + 2]))
            {
                if (error)
                {
                    *error =
                        QStringLiteral("invalid escape '$\\%1'").arg(i + 2 < s.size() ? QString(s[i + 2]) : QString());
                }

                return false;
            }

            onText(*escapeChar(s[i + 2]));
            i += 2;
        }
        else if (otherOne == u'(')
        {
            const qsizetype end = s.indexOf(u')', i + 2);

            if (end < 0 || end == i + 2)
            {
                if (error)
                {
                    *error = QStringLiteral("unterminated or empty $(...) reference");
                }

                return false;
            }

            const QString name = s.mid(i + 2, end - i - 2).toUpper();

            for (QChar ch : name)
            {
                if (isNameChar(ch))
                {
                    continue;
                }

                if (error)
                {
                    *error = QStringLiteral("invalid variable name '%1'").arg(name);
                }

                return false;
            }

            if (!var(name, error))
            {
                return false;
            }

            i = end;
        }
        else if (isNameChar(otherOne))
        {
            qsizetype j = i + 1;

            while (j < s.size() && isNameChar(s[j]))
            {
                ++j;
            }

            if (!var(s.mid(i + 1, j - i - 1).toUpper(), error))
            {
                return false;
            }

            i = j - 1;
        }
        else
        {
            if (error)
            {
                *error = QStringLiteral("stray '$' (use $$ for a literal $)");
            }

            return false;
        }
    }

    return true;
}

}

bool validateInterpolation(const QString& s, const std::function<bool(const QString&)>& onVar, QString* error)
{
    const auto onText = [](QChar) {};

    const auto var = [&](const QString& name, QString* err)
    {
        if (onVar(name))
        {
            return true;
        }

        if (err)
        {
            *err = QStringLiteral("undefined variable $%1").arg(name);
        }

        return false;
    };

    return walk(s, onText, var, error);
}

std::optional<QString> interpolate(const QString& s,
                                   const std::function<std::optional<QString>(const QString&)>& lookup, QString* error)
{
    QString out;

    out.reserve(s.size());

    const auto onText = [&](QChar c)
    {
        out += c;
    };

    const auto var = [&](const QString& name, QString* err)
    {
        const auto currentLookup = lookup(name);

        if (!currentLookup)
        {
            if (err)
            {
                *err = QStringLiteral("undefined variable $%1").arg(name);
            }

            return false;
        }

        out += *currentLookup;
        return true;
    };

    const bool ok = walk(s, onText, var, error);
    if (!ok)
    {
        return std::nullopt;
    }

    return out;
}

bool hasVariables(const QString& s)
{
    bool found = false;
    const auto onText = [](QChar) {};

    const auto var = [&](const QString&, QString*)
    {
        found = true;
        return true;
    };

    walk(s, onText, var, nullptr);
    return found;
}

std::optional<QString> unescapeLiteral(const QString& s)
{
    const auto lookup = [](const QString&)
    {
        return std::nullopt;
    };

    return interpolate(s, lookup, nullptr);
}

QString normalizePath(const QString& p)
{
    QString out = p;

    out.replace(u'\\', u'/');
    return out;
}

bool compareValues(const QString& op, const QString& a, const QString& b)
{
    bool oa = false;
    bool ob = false;
    const qlonglong ia = a.trimmed().toLongLong(&oa);
    const qlonglong ib = b.trimmed().toLongLong(&ob);
    int cmp;

    if (oa && ob)
    {
        cmp = ia < ib ? -1 : (ia > ib ? 1 : 0);
    }
    else
    {
        const int c = a.compare(b, Qt::CaseSensitive);

        cmp = c < 0 ? -1 : (c > 0 ? 1 : 0);
    }

    if (op == u"==")
    {
        return cmp == 0;
    }

    if (op == u"!=")
    {
        return cmp != 0;
    }

    if (op == u"<")
    {
        return cmp < 0;
    }

    if (op == u"<=")
    {
        return cmp <= 0;
    }

    if (op == u">")
    {
        return cmp > 0;
    }

    if (op == u">=")
    {
        return cmp >= 0;
    }

    return false;
}

std::optional<bool> compareVersions(const QString& op, const QString& a, const QString& b)
{
    const auto va = QtVersion::parse(a);
    const auto vb = QtVersion::parse(b);

    if (!va || !vb)
    {
        return std::nullopt;
    }

    const int c = QtVersion::compare(*va, *vb);

    if (op == u"V==")
    {
        return c == 0;
    }

    if (op == u"V!=")
    {
        return c != 0;
    }

    if (op == u"V<")
    {
        return c < 0;
    }

    if (op == u"V<=")
    {
        return c <= 0;
    }

    if (op == u"V>")
    {
        return c > 0;
    }

    if (op == u"V>=")
    {
        return c >= 0;
    }

    return std::nullopt;
}

} // namespace old

using updraft::uds::Strings;

namespace
{

const char* const kValues[] =
{
    "12",
    " 12",
    "12 ",
    "+12",
    "012",
    "-0",
    "0",
    "-12",
    "0x10",
    "",
    " ",
    "1e3",
    "1.5",
    "9223372036854775807",
    "9223372036854775808",
    "-9223372036854775808",
    "-9223372036854775809",
    "٣",
    "abc",
    "ABC",
    "a",
    "Über",
    "über",
    "\xEF\xBD\xA1",
    "\xF0\x9F\x98\x80",
    "\xEF\xBC\xA1",
    "1.2.0",
    "1.10.0",
    "2.0.0-beta.1",
    "v1.2.0",
    "1.2",
    "\t7\n",
    "++1",
    "+-1",
    "- 1",
    "\u00A012",
    "12\u3000",
    "\u200712",
    "\u2028"
    "12",
};

const char* const kOps[] = { "==", "!=", "<", "<=", ">", ">=", "=", "<>" };
const char* const kVersionOps[] = { "V==", "V!=", "V<", "V<=", "V>", "V>=", "V=", "==" };
const char* const kTexts[] =
{
    "",
    "plain",
    "$$",
    "$",
    "a$",
    "$A",
    "$abc_1 tail",
    "$(abc)",
    "$()",
    "$(abc",
    "$(a b)",
    "$(stra\xC3\x9F"
    ")",
    "$\\n$\\t$\\\"$\\\\",
    "$\\",
    "$\\x",
    "$\\\xC3\xA9",
    "x\\y",
    "$-",
    "$\xC3\xA9",
    "$UNKNOWN",
    "$known$KNOWN",
    "\xF0\x9F\x98\x80$A\xF0\x9F\x98\x80",
    "$(A)$(B)",
    "$$A",
};

std::optional<QString> oldLookup(const QString& n)
{
    return n == "A" || n == "KNOWN" || n == "ABC_1" || n == "ABC" ? std::optional<QString>("<" + n + ">")
                                                                  : std::nullopt;
}

std::optional<std::string> newLookup(const std::string& n)
{
    const auto currentOldLookup = oldLookup(QString::fromStdString(n));

    return currentOldLookup ? std::optional<std::string>(currentOldLookup->toStdString()) : std::nullopt;
}

bool nonAscii(const char* s)
{
    for (; *s; ++s)
    {
        if (static_cast<unsigned char>(*s) >= 0x80)
        {
            return true;
        }
    }

    return false;
}

// 1. Text order is by UTF-8 bytes (code points); Qt compared UTF-16 units, which differs only between U+E000..U+FFFF
//    and characters beyond U+FFFF.
bool acceptedCompare(const char* a, const char* b)
{
    return nonAscii(a) && nonAscii(b);
}

}

class TstUdsStringsParity : public QObject
{
public:
    void compareValuesAgrees()
    {
        QStringList diff;

        for (const char* a : kValues)
        {
            for (const char* b : kValues)
            {
                diff << valueDifferences(a, b);
            }
        }

        for (const QString& difference : diff.mid(0, 40))
        {
            qWarning().noquote() << difference;
        }

        REQUIRE_MESSAGE(diff.isEmpty(), qPrintable(QString::number(diff.size())));
    }

    void compareVersionsAgrees()
    {
        QStringList diff;

        for (const char* a : kValues)
        {
            for (const char* b : kValues)
            {
                diff << versionDifferences(a, b);
            }
        }

        for (const QString& difference : diff.mid(0, 40))
        {
            qWarning().noquote() << difference;
        }

        REQUIRE_MESSAGE(diff.isEmpty(), qPrintable(QString::number(diff.size())));
    }

    void interpolationAgrees()
    {
        for (const char* t : kTexts)
        {
            const QString otherText = QString::fromUtf8(t);

            // Accepted: Qt upper-cased a $(...) name with full Unicode rules, so $(straße) named STRASSE; names are
            // ASCII, and such a name is now rejected as invalid.
            if (std::string_view(t) == "$(stra\xC3\x9F)")
            {
                std::string text;

                REQUIRE(!Strings::interpolate(t, newLookup, &text));
                UPDRAFT_COMPARE(text, std::string("invalid variable name 'STRA\xC3\x9F'"));
                continue;
            }

            QString oe;
            std::string ne;
            const auto interpolate = old::interpolate(otherText, oldLookup, &oe);
            const auto otherInterpolate = Strings::interpolate(t, newLookup, &ne);

            UPDRAFT_COMPARE(otherInterpolate.has_value(), interpolate.has_value());

            if (interpolate)
            {
                UPDRAFT_COMPARE(QString::fromStdString(*otherInterpolate), *interpolate);
            }
            else
            {
                UPDRAFT_COMPARE(QString::fromStdString(ne), oe);
            }

            UPDRAFT_COMPARE(Strings::hasVariables(t), old::hasVariables(otherText));

            const auto ou = old::unescapeLiteral(otherText);
            const auto nu = Strings::unescapeLiteral(t);

            UPDRAFT_COMPARE(nu.has_value(), ou.has_value());

            if (ou)
            {
                UPDRAFT_COMPARE(QString::fromStdString(*nu), *ou);
            }

            QStringList ov;
            QStringList nv;
            QString ove;
            std::string nve;

            const auto onVar = [&](const QString& x)
            {
                ov << x;
                return x != "UNKNOWN";
            };

            const bool ook = old::validateInterpolation(otherText, onVar, &ove);

            const auto keepUnknownName = [&](const std::string& x)
            {
                nv << QString::fromStdString(x);
                return x != "UNKNOWN";
            };

            const bool nok = Strings::validateInterpolation(t, keepUnknownName, &nve);

            UPDRAFT_COMPARE(nok, ook);
            UPDRAFT_COMPARE(nv, ov);
            UPDRAFT_COMPARE(QString::fromStdString(nve), ove);
        }
    }

    void normalizePathAgrees()
    {
        for (const char* p : { "a\\b/c", "\\\\server\\share", "", "\xC3\xA9\\x" })
        {
            UPDRAFT_COMPARE(QString::fromStdString(Strings::normalizePath(p)),
                            old::normalizePath(QString::fromUtf8(p)));
        }
    }

private:
    static QStringList valueDifferences(const char* a, const char* b)
    {
        QStringList out;

        for (const char* op : kOps)
        {
            const bool qtResult = old::compareValues(op, QString::fromUtf8(a), QString::fromUtf8(b));
            const bool stdResult = Strings::compareValues(op, a, b);
            if (qtResult != stdResult && !acceptedCompare(a, b))
            {
                out << QStringLiteral("'%1' %2 '%3': qt %4 std %5")
                           .arg(QString::fromUtf8(a), op, QString::fromUtf8(b))
                           .arg(qtResult)
                           .arg(stdResult);
            }
        }

        return out;
    }

    static QStringList versionDifferences(const char* a, const char* b)
    {
        QStringList out;

        for (const char* op : kVersionOps)
        {
            const auto qtResult = old::compareVersions(op, QString::fromUtf8(a), QString::fromUtf8(b));
            const auto stdResult = Strings::compareVersions(op, a, b);
            if (qtResult != stdResult)
            {
                out << QStringLiteral("'%1' %2 '%3'").arg(QString::fromUtf8(a), op, QString::fromUtf8(b));
            }
        }

        return out;
    }
};

UPDRAFT_CASE(TstUdsStringsParity, compareValuesAgrees)
UPDRAFT_CASE(TstUdsStringsParity, compareVersionsAgrees)
UPDRAFT_CASE(TstUdsStringsParity, interpolationAgrees)
UPDRAFT_CASE(TstUdsStringsParity, normalizePathAgrees)
