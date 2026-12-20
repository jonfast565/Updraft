#include "updraft/base/Checked.h"
#include "updraft/base/Text.h"

#include <QRandomGenerator>
#include <QRegularExpression>
#include <QtNumeric>
#include <limits>

#include "Test.h"
#include <QtCore>

using updraft::base::Text;

class TstBaseText : public QObject {
public:
    void toInt64AndCheckedMatchQt()
    {
        QRandomGenerator r(21);
        static const char *bits[] = {"0", "1", "9", "-", "+", " ", "\t", "\xc2\xa0", "\xe3\x80\x80", "x", "9223372036854775807",
                                     "9223372036854775808", "-9223372036854775808", "00", ".", "e", "\n", "0x1"};
        for (int i = 0; i < 40000; ++i) {
            std::string s;
            for (int n = r.bounded(5); n >= 0; --n) s += bits[r.bounded(int(std::size(bits)))];
            bool ok = false;
            const qint64 qt = QString::fromStdString(s).toLongLong(&ok);
            std::int64_t mine = 0;
            REQUIRE_MESSAGE(updraft::base::Text::toInt64(s, &mine) == ok, s.c_str());
            if (ok) UPDRAFT_COMPARE(mine, qt);
        }
        const qint64 edge[] = {0, 1, -1, 2, -2, 3037000499LL, 3037000500LL, -3037000500LL, std::numeric_limits<qint64>::max(),
                               std::numeric_limits<qint64>::min(), std::numeric_limits<qint64>::max() - 1, std::numeric_limits<qint64>::min() + 1, 4611686018427387904LL};
        for (const qint64 a : edge)
            for (const qint64 b : edge) {
                qint64 q = 0;
                std::int64_t m = 0;
                UPDRAFT_COMPARE(updraft::base::Checked::add(a, b, &m), !qAddOverflow(a, b, &q));
                if (!qAddOverflow(a, b, &q)) UPDRAFT_COMPARE(m, q);
                UPDRAFT_COMPARE(updraft::base::Checked::sub(a, b, &m), !qSubOverflow(a, b, &q));
                if (!qSubOverflow(a, b, &q)) UPDRAFT_COMPARE(m, q);
                UPDRAFT_COMPARE(updraft::base::Checked::mul(a, b, &m), !qMulOverflow(a, b, &q));
                if (!qMulOverflow(a, b, &q)) UPDRAFT_COMPARE(m, q);
            }
    }








    void equalsIgnoreCaseMatchesQt()
    {
        using updraft::base::Text;
        auto qt = [](const std::string &a, const std::string &b) { return QString::fromStdString(a).compare(QString::fromStdString(b), Qt::CaseInsensitive) == 0; };
        // every code point Qt knows against every ASCII letter and digit, and against its own Qt cases
        int differ = 0;
        for (char32_t c = 0; c <= 0x10FFFF; ++c) {
            // U+FEFF: QString::fromStdString drops a leading byte order mark, so the reference cannot see it
            if ((c >= 0xD800 && c <= 0xDFFF) || c == 0xFEFF) continue;
            const QString qc = QString::fromUcs4(&c, 1);
            const std::string s = qc.toStdString();
            std::vector<std::string> others = {qc.toUpper().toStdString(), qc.toLower().toStdString(), QString(QChar::fromUcs4(QChar::toCaseFolded(c))).toStdString()};
            if (QChar::unicodeVersion(c) != QChar::Unicode_Unassigned)   // what Qt does not assign only meets its own cases
                for (char a = '0'; a <= 'z'; ++a) others.emplace_back(1, a);
            for (const std::string &o : others)
                if (Text::equalsIgnoreCase(s, o) != qt(s, o) && ++differ <= 20)
                    qWarning("U+%04X vs '%s': %d", unsigned(c), o.c_str(), int(qt(s, o)));
        }
        UPDRAFT_COMPARE(differ, 0);
        // random strings over letters with several case forms
        const QStringList bits = {"a", "A", "s", "S", "\u017f", "\u03c3", "\u03c2", "\u03a3", "k", "K", "\u212a", "i", "I", "\u0130",
                                  "\u0131", "\u00df", "\u1e9e", "\u13a0", "\uab70", "\U00010400", "\U00010428", "\u01c5", "\u01c4", "\u01c6", "."};
        QRandomGenerator rng(4242);
        for (int n = 0; n < 50000; ++n) {
            QString x, y;
            for (int k = rng.bounded(4); k > 0; --k) x += bits[rng.bounded(int(bits.size()))];
            for (int k = rng.bounded(4); k > 0; --k) y += bits[rng.bounded(int(bits.size()))];
            REQUIRE_MESSAGE(Text::equalsIgnoreCase(x.toStdString(), y.toStdString()) == (x.compare(y, Qt::CaseInsensitive) == 0), qPrintable(x + " / " + y));
        }
    }



};

UPDRAFT_CASE(TstBaseText, toInt64AndCheckedMatchQt)
UPDRAFT_CASE(TstBaseText, equalsIgnoreCaseMatchesQt)
