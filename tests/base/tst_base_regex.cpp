// base::Regex (PCRE2, 8-bit, UTF) against QRegularExpression (PCRE2, 16-bit, UTF) the way script fields used it:
// anchoredPattern(), whole-value match. Random patterns and values, with non-BMP characters, \x{...}, classes,
// case-insensitive letters and invalid patterns.
#include "updraft/base/Regex.h"

#include <QRandomGenerator>
#include <QRegularExpression>
#include <QtTest>

using updraft::base::Regex;

namespace {
const char *const kPatternBits[] = {"a", "b", "é", "😀", "\xe2\x82\xac", ".", "*", "+", "?", "|", "(", ")", "[", "]", "^", "$",
                                    "[a-z]", "[^0-9]", "\\d", "\\w", "\\s", "\\b", "\\x{1F600}", "\\x{e9}", "\\x{20AC}", "(?i)",
                                    "{2}", "{1,3}", "\\.", "[😀-😂]", "\\p{L}", "\\p{Lu}", "[[:alpha:]]", "\\Q.*\\E", "(?:", "\\",
                                    "\\z", "\\A", "\\R", "\\X", "\\N", "(?=a)", "(?!b)", "\\1", "É", "ß", "[é-ü]", "\\h", "Σ", "ς", "\\C"};
const char *const kValueBits[] = {"a", "b", "A", "B", "é", "É", "😀", "😁", "€", "1", "9", " ", "_", ".", "*", "ß", "SS",
                                  "Σ", "σ", "ς", "\xc2\xa0", "x"};

std::string build(QRandomGenerator &r, const char *const *bits, int n, int maxParts)
{
    std::string s;
    for (int i = r.bounded(maxParts); i >= 0; --i) s += bits[r.bounded(n)];
    return s;
}
} // namespace

class TstBaseRegex : public QObject {
    Q_OBJECT
private slots:
    void matchesAsQtDid()
    {
        QRandomGenerator r(31);
        int valid = 0, matched = 0;
        for (int i = 0; i < 30000; ++i) {
            const std::string pattern = build(r, kPatternBits, int(std::size(kPatternBits)), 4);
            const QRegularExpression qt(QRegularExpression::anchoredPattern(QString::fromStdString(pattern)));
            const auto mine = Regex::compile(pattern);
            // valid as the compiler checked it (the bare pattern) and as the runtime used it (anchored); \C refused
            const bool qtValid = QRegularExpression(QString::fromStdString(pattern)).isValid() && qt.isValid();
            // \C (one code unit) is refused on purpose; a pattern with that text may compile here only if Qt took it too
            if (pattern.find("\\C") != std::string::npos) QVERIFY2(!mine || qtValid, pattern.c_str());
            else QVERIFY2(mine.has_value() == qtValid, pattern.c_str());
            if (!mine) continue;
            ++valid;
            for (int k = 0; k < 8; ++k) {
                const std::string value = build(r, kValueBits, int(std::size(kValueBits)), 3);
                const bool q = qt.match(QString::fromStdString(value)).hasMatch();
                QVERIFY2(mine->matchesWhole(value) == q, (pattern + "  ~  " + value).c_str());
                matched += q;
            }
        }
        QVERIFY2(valid > 8000 && matched > 2000, qPrintable(QString("%1 valid, %2 matches").arg(valid).arg(matched)));
    }

    void anchoredWhole()
    {
        const auto re = Regex::compile("[0-9]+");
        QVERIFY(re);
        QVERIFY(re->matchesWhole("8080"));
        QVERIFY(!re->matchesWhole("80\n"));       // \z, not $
        QVERIFY(!re->matchesWhole("x80"));
        const auto alt = Regex::compile("a|b");   // alternatives stay inside the anchors
        QVERIFY(alt->matchesWhole("b"));
        QVERIFY(!alt->matchesWhole("ab"));
        QVERIFY(!re->matchesWhole("8\xff"));      // invalid UTF-8 never matches
        std::string err;
        QVERIFY(!Regex::compile("(a", &err));
        QVERIFY(!Regex::compile("a)(b"));        // cannot escape the anchoring group
        QVERIFY(!Regex::compile("a\\Cb"));      // a single code unit
        QVERIFY2(err.find("offset") != std::string::npos, err.c_str());
    }
};

QTEST_GUILESS_MAIN(TstBaseRegex)
#include "tst_base_regex.moc"
