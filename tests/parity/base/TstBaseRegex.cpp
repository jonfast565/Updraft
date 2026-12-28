// base::Regex (PCRE2, 8-bit, UTF) against QRegularExpression (PCRE2, 16-bit, UTF) the way script fields used it:
// anchoredPattern(), whole-value match. Random patterns and values, with non-BMP characters, \x{...}, classes,
// case-insensitive letters and invalid patterns.
#include "support/Test.h"
#include "updraft/base/Regex.h"

#include <QRandomGenerator>
#include <QRegularExpression>
#include <QtCore>

using updraft::base::Regex;

namespace
{

const char* const kPatternBits[] =
{
    "a", "b", "é", "😀", "\xe2\x82\xac", ".", "*", "+", "?", "|", "(", ")", "[", "]", "^", "$", "[a-z]", "[^0-9]",
    "\\d", "\\w", "\\s", "\\b", "\\x{1F600}", "\\x{e9}", "\\x{20AC}", "(?i)", "{2}", "{1,3}", "\\.", "[😀-😂]",
    "\\p{L}", "\\p{Lu}", "[[:alpha:]]", "\\Q.*\\E", "(?:", "\\", "\\z", "\\A", "\\R", "\\X", "\\N", "(?=a)", "(?!b)",
    "\\1", "É", "ß", "[é-ü]", "\\h", "Σ", "ς", "\\C"
};

const char* const kValueBits[] =
{
    "a", "b", "A", "B", "é", "É", "😀", "😁", "€", "1", "9", " ", "_", ".", "*", "ß", "SS", "Σ", "σ", "ς",
    "\xc2\xa0", "x"
};

std::string build(QRandomGenerator& r, const char* const* bits, int n, int maxParts)
{
    std::string text;

    for (int i = r.bounded(maxParts); i >= 0; --i)
    {
        text += bits[r.bounded(n)];
    }

    return text;
}

}

class TstBaseRegex : public QObject
{
public:
    void matchesAsQtDid()
    {
        QRandomGenerator generator(31);
        int valid = 0;
        int matched = 0;

        for (int i = 0; i < 30000; ++i)
        {
            const std::string pattern = build(generator, kPatternBits, int(std::size(kPatternBits)), 4);
            const QRegularExpression qt(QRegularExpression::anchoredPattern(QString::fromStdString(pattern)));
            const auto mine = Regex::compile(pattern);

            // valid as the compiler checked it (the bare pattern) and as the runtime used it (anchored); \C refused
            const bool qtValid = QRegularExpression(QString::fromStdString(pattern)).isValid() && qt.isValid();

            // \C (one code unit) is refused on purpose; a pattern with that text may compile here only if Qt took it
            // too
            if (pattern.find("\\C") != std::string::npos)
            {
                REQUIRE_MESSAGE((!mine || qtValid), pattern.c_str());
            }
            else
            {
                REQUIRE_MESSAGE(mine.has_value() == qtValid, pattern.c_str());
            }

            if (!mine)
            {
                continue;
            }

            ++valid;

            for (int k = 0; k < 8; ++k)
            {
                const std::string value = build(generator, kValueBits, int(std::size(kValueBits)), 3);
                const bool hasMatch = qt.match(QString::fromStdString(value)).hasMatch();

                REQUIRE_MESSAGE(mine->matchesWhole(value) == hasMatch, (pattern + "  ~  " + value).c_str());
                matched += hasMatch;
            }
        }

        REQUIRE_MESSAGE((valid > 8000 && matched > 2000),
                        qPrintable(QString("%1 valid, %2 matches").arg(valid).arg(matched)));
    }

    // Wildcards as QRegularExpression::fromWildcard reads them, both cases, on random patterns and names.
    void wildcardMatchesQt()
    {
        static const char* const pat[] =
        {
            "a",
            "A",
            "b",
            "*",
            "**",
            "?",
            "[",
            "]",
            "!",
            "-",
            "\\",
            "/",
            ".",
            "$",
            "(",
            ")",
            "{",
            "}",
            "|",
            "^",
            "+",
            "\xc3\xa9",
            "\xc3\x89",
            "\xf0\x9f\x98\x80",
            "\xe2\x84\xaa",
            "k",
            "s",
            "\xc5\xbf",
            " ",
            "[a-c]",
            "[!a]",
            "[]]",
            "[[:alpha:]]",
            "#",
            "%1",
            "\xc3\x9f",
            "SS",
            ","
        };

        static const char* const name[] =
        {
            "a", "A", "b", "B", "c", ".", "/", "\\", "-", "]", "[", "!", "\xc3\xa9", "\xc3\x89", "\xf0\x9f\x98\x80",
            "k", "K", "\xe2\x84\xaa", "s", "S", "\xc5\xbf", " ", "$", "\n", "\xc3\x9f", "SS", "x"
        };

        QRandomGenerator generator(31);
        int matched = 0;

        for (int n = 0; n < 60000; ++n)
        {
            const std::string built = build(generator, pat, int(std::size(pat)), 5);
            const std::string text = build(generator, name, int(std::size(name)), 5);
            const bool ci = n % 2;

#ifdef Q_OS_WIN
            // Qt on Windows reads a backslash in a wildcard or a name as a path separator; ours escapes the next
            // character everywhere and matches names as text
            if (built.find('\\') != std::string::npos || text.find('\\') != std::string::npos)
            {
                continue;
            }
#endif

            const QRegularExpression q = QRegularExpression::fromWildcard(QString::fromStdString(built),
                                                                          ci ? Qt::CaseInsensitive : Qt::CaseSensitive);
            const bool want = q.isValid() && q.match(QString::fromStdString(text)).hasMatch();
            const auto mine = Regex::fromWildcard(built, ci);
            const bool have = mine && mine->matchesWhole(text);

            REQUIRE_MESSAGE(want == have,
                            qPrintable(QString::fromStdString(built + "  ~  " + text) + (ci ? " (ci)" : "")));
            UPDRAFT_COMPARE(bool(mine), q.isValid());
            matched += want;
        }

        REQUIRE_MESSAGE(matched > 500, qPrintable(QString::number(matched)));
    }
};

UPDRAFT_CASE(TstBaseRegex, matchesAsQtDid)
UPDRAFT_CASE(TstBaseRegex, wildcardMatchesQt)
