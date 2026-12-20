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

    void lowerUnicodeMatchesQString()
    {
        // every code point Qt knows, then mixed strings with invalid UTF-8
        int differ = 0;
        for (char32_t c = 0; c <= 0x10FFFF; ++c) {
            // U+FEFF: QString::fromStdString drops a leading byte order mark, so the reference cannot see it
            if ((c >= 0xD800 && c <= 0xDFFF) || c == 0xFEFF) continue;
            const QString q = QString::fromUcs4(&c, 1);
            const std::string mine = updraft::base::Text::lowerUnicode(q.toStdString());
            if (QString::fromStdString(mine) != q.toLower()) {
                if (++differ <= 20) qWarning("U+%04X: %s vs %s", unsigned(c), mine.c_str(), q.toLower().toUtf8().constData());
            }
        }
        UPDRAFT_COMPARE(differ, 0);
        for (const char *s : {"HKLM\\Software\\ÄÖÜ", "\xff\xfe" "AB", "İSTANBUL", "ΣΑΣ", "\xc0\x80" "Z", "Straße", "\U0001041C"})
            UPDRAFT_COMPARE(QString::fromStdString(updraft::base::Text::lowerUnicode(s)), QString::fromUtf8(s).toLower());
    }

    // Every code point, including the ones Qt's Unicode does not assign yet (they keep their case), then strings.
    void upperUnicodeMatchesQString()
    {
        int differ = 0;
        for (char32_t c = 0; c <= 0x10FFFF; ++c) {
            if ((c >= 0xD800 && c <= 0xDFFF) || c == 0xFEFF) continue;
            const QString q = QString::fromUcs4(&c, 1);
            const std::string mine = updraft::base::Text::upperUnicode(q.toStdString());
            if (QString::fromStdString(mine) != q.toUpper() && ++differ <= 20)
                qWarning("U+%04X: %s vs %s", unsigned(c), mine.c_str(), q.toUpper().toUtf8().constData());
        }
        UPDRAFT_COMPARE(differ, 0);
        for (const char *s : {"stra\u00dfe", "\xff\xfe" "ab", "istanbul \u0131 \u0130", "\u03c3\u03c2", "\ufb01le", "\u0149", "\U00010428x", "MB_ok"})
            UPDRAFT_COMPARE(QString::fromStdString(updraft::base::Text::upperUnicode(s)), QString::fromUtf8(s).toUpper());
    }

    // Octal modes as QString::toInt(&ok, 8) read them.
    void octalMatchesQString()
    {
        const std::vector<std::string> bits = {"0", "7", "8", "1", " ", "+", "-", "x", "o", "b", "\t", "777", "99999999999999999999"};
        QRandomGenerator rng(23);
        for (int n = 0; n < 50000; ++n) {
            std::string s;
            for (int k = rng.bounded(6); k > 0; --k) s += bits[rng.bounded(int(bits.size()))];
            bool ok = false;
            const qlonglong q = QString::fromStdString(s).toLongLong(&ok, 8);
            std::int64_t mine = 0;
            const bool myOk = updraft::base::Text::toInt64(s, &mine, 8);
            UPDRAFT_COMPARE(myOk, ok);
            if (ok) UPDRAFT_COMPARE(mine, std::int64_t(q));
        }
    }

    // Unsigned values as QString::toULongLong and toUInt read them.
    void unsignedMatchesQString()
    {
        const std::vector<std::string> bits = {"0", "9", "1", " ", "+", "-", "x", "\t", "4294967295", "4294967296", "18446744073709551615", "18446744073709551616"};
        QRandomGenerator rng(29);
        for (int n = 0; n < 50000; ++n) {
            std::string s;
            for (int k = rng.bounded(4); k > 0; --k) s += bits[rng.bounded(int(bits.size()))];
            bool ok = false, okU = false;
            const qulonglong q = QString::fromStdString(s).toULongLong(&ok);
            const uint u = QString::fromStdString(s).toUInt(&okU);
            std::uint64_t mine = 0;
            const bool myOk = updraft::base::Text::toUInt64(s, &mine);
            UPDRAFT_COMPARE(myOk, ok);
            if (ok) UPDRAFT_COMPARE(mine, std::uint64_t(q));
            UPDRAFT_COMPARE(myOk && mine <= 0xFFFFFFFFu, okU);
            if (okU) UPDRAFT_COMPARE(mine, std::uint64_t(u));
        }
    }

    // Templates full of escapes, filled one argument at a time as Qt's chained arg() fills them.
    void qtArgMatchesQString()
    {
        const std::vector<std::string> bits = {"%1", "%2", "%L1", "%10", "%0", "%", "x", "%%3", "%L", "%99", "%100", "7", " "};
        QRandomGenerator rng(17);
        for (int n = 0; n < 50000; ++n) {
            std::string s, a;
            for (int k = rng.bounded(7); k > 0; --k) s += bits[rng.bounded(int(bits.size()))];
            for (int k = rng.bounded(3); k > 0; --k) a += bits[rng.bounded(int(bits.size()))];
            QString q = QString::fromStdString(s);
            const bool hasEscape = q.contains(QRegularExpression(QStringLiteral("%L?\\d")));
            if (!hasEscape) continue;   // Qt warns and leaves the text alone; so does qtArg
            UPDRAFT_COMPARE(updraft::base::Text::qtArg(s, a), q.arg(QString::fromStdString(a)).toStdString());
        }
        UPDRAFT_COMPARE(updraft::base::Text::qtArg("no escape", "a"), std::string("no escape"));
    }

    // Random bytes, mostly pieces of valid and broken sequences, read as Qt reads them.
    void sanitizeUtf8MatchesQString()
    {
        const std::vector<std::string> bits = {"a", "\xC3\xA9", "\xC3", "\xA9", "\xE2\x82\xAC", "\xE2\x82", "\xF0\x9F\x98\x80", "\xF0\x9F", "\xED\xA0\x80",
                                               "\xF4\x90\x80\x80", "\xC0\xAF", "\xFF", "\xFE", "\x80", "\xEF\xBB\xBF", "\0", "\xF8\x88\x80\x80\x80"};
        QRandomGenerator rng(99);
        for (int n = 0; n < 100000; ++n) {
            std::string s = "x";   // not a leading byte order mark, which QString drops
            for (int k = rng.bounded(6); k > 0; --k) s += bits[rng.bounded(int(bits.size()))];
            UPDRAFT_COMPARE(updraft::base::Text::sanitizeUtf8(s), QString::fromStdString(s).toStdString());
        }
        for (int n = 0; n < 20000; ++n) {
            std::string s;
            for (int k = rng.bounded(5); k > 0; --k) s += bits[rng.bounded(int(bits.size()))];
            UPDRAFT_COMPARE(updraft::base::Text::readUtf8(s), QString::fromStdString(s).toStdString());
        }
        UPDRAFT_COMPARE(QString::fromStdString("\xEF\xBB\xBF" "x").toStdString(), std::string("x"));          // what the compiler copies
        UPDRAFT_COMPARE(QString::fromStdString("\xEF\xBB\xBF\xEF\xBB\xBF" "x").toStdString(), std::string("\xEF\xBB\xBF" "x"));
    }

    // Composed, decomposed and singleton forms in random order, against QString::normalized.
    void normalizationMatchesQString()
    {
        const QStringList bits = {"e", "\u0301", "\u00e9", "\u0308", "a", "\u00c5", "\u212b", "\uf900", "\u8c48", "\u1e9b", "\u0323", "\uac00",
                                  "\u1100", "\u1161", "\u11a8", "\U0001d15e", "\U0001d157", "\U0001d165", "\u0344", "\u2126", "\u0390", "x"};
        QRandomGenerator rng(5);
        for (int n = 0; n < 40000; ++n) {
            QString s;
            for (int k = rng.bounded(6); k > 0; --k) s += bits[rng.bounded(int(bits.size()))];
            const std::string u = s.toStdString();
            UPDRAFT_COMPARE(QString::fromStdString(updraft::base::Text::nfc(u)), s.normalized(QString::NormalizationForm_C));
            UPDRAFT_COMPARE(QString::fromStdString(updraft::base::Text::nfd(u)), s.normalized(QString::NormalizationForm_D));
        }
    }


    void utf16MatchesQString()
    {
        const std::string samples[] = {"", "abc", "Über café", "😀x😀", "\xEF\xBC\xA1", "\xC3", "a\xC3(b", "\xED\xA0\x80", "\xF4\x90\x80\x80", "\xC0\xAF", "\xE2\x82", "\xF0\x9F\x98"};
        for (const std::string &u8 : samples) {
            const std::u16string u16 = updraft::base::Text::toUtf16(u8);
            const QString viaQt = QString::fromUtf8(u8.data(), qsizetype(u8.size()));
            UPDRAFT_COMPARE(QString::fromStdU16String(u16), viaQt);
            UPDRAFT_COMPARE(updraft::base::Text::fromUtf16(u16), viaQt.toStdString());
            if (!viaQt.contains(QChar(0xFFFD))) UPDRAFT_COMPARE(u16.size(), updraft::base::Text::utf16Length(u8));   // valid text only
        }
        UPDRAFT_COMPARE(updraft::base::Text::fromUtf16(u"a\xD800" u"b"), std::string("a\xEF\xBF\xBD" "b"));
    }

    void splitAndReplace()
    {
        using T = updraft::base::Text;
        UPDRAFT_COMPARE(T::split("a..b", '.'), (std::vector<std::string>{"a", "", "b"}));
        UPDRAFT_COMPARE(T::split("", '.'), (std::vector<std::string>{""}));
        UPDRAFT_COMPARE(T::replaceAll("x%1y%1", "%1", "<n>"), std::string("x<n>y<n>"));
    }

    void shellQuote()
    {
        UPDRAFT_COMPARE(Text::shellQuote("plain"), std::string("'plain'"));
        UPDRAFT_COMPARE(Text::shellQuote("it's"), std::string("'it'\\''s'"));
        UPDRAFT_COMPARE(Text::shellQuote(""), std::string("''"));
    }
    void bytesIec()
    {
        UPDRAFT_COMPARE(Text::bytesIec(0), std::string("0 B"));
        UPDRAFT_COMPARE(Text::bytesIec(1536), std::string("1.50 KiB"));
        UPDRAFT_COMPARE(Text::bytesIec(5.0 * 1024 * 1024), std::string("5.00 MiB"));
        UPDRAFT_COMPARE(Text::bytesIec(250.0 * 1024 * 1024 * 1024), std::string("250.0 GiB"));
    }
    void bytesSi()
    {
        UPDRAFT_COMPARE(Text::bytesSi(4000), std::string("4 KB"));
        UPDRAFT_COMPARE(Text::bytesSi(48'000'000), std::string("48 MB"));
        UPDRAFT_COMPARE(Text::bytesSi(2'500'000'000), std::string("2.5 GB"));
    }
};

UPDRAFT_CASE(TstBaseText, lowerUnicodeMatchesQString)
UPDRAFT_CASE(TstBaseText, upperUnicodeMatchesQString)
UPDRAFT_CASE(TstBaseText, octalMatchesQString)
UPDRAFT_CASE(TstBaseText, unsignedMatchesQString)
UPDRAFT_CASE(TstBaseText, qtArgMatchesQString)
UPDRAFT_CASE(TstBaseText, sanitizeUtf8MatchesQString)
UPDRAFT_CASE(TstBaseText, normalizationMatchesQString)
UPDRAFT_CASE(TstBaseText, utf16MatchesQString)
UPDRAFT_CASE(TstBaseText, splitAndReplace)
UPDRAFT_CASE(TstBaseText, shellQuote)
UPDRAFT_CASE(TstBaseText, bytesIec)
UPDRAFT_CASE(TstBaseText, bytesSi)
