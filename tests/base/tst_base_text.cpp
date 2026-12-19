#include "updraft/base/Text.h"

#include <QtTest>

using updraft::base::Text;

class TstBaseText : public QObject {
    Q_OBJECT
private slots:
    void lowerUnicodeMatchesQString()
    {
        // every code point Qt knows, then mixed strings with invalid UTF-8
        int differ = 0;
        for (char32_t c = 0; c <= 0x10FFFF; ++c) {
            // utf8proc may know a newer Unicode than Qt's tables (Unicode 17 added cased letters): compare what both know
            if ((c >= 0xD800 && c <= 0xDFFF) || QChar::unicodeVersion(c) == QChar::Unicode_Unassigned) continue;
            const QString q = QString::fromUcs4(&c, 1);
            const std::string mine = updraft::base::Text::lowerUnicode(q.toStdString());
            if (QString::fromStdString(mine) != q.toLower()) {
                if (++differ <= 20) qWarning("U+%04X: %s vs %s", unsigned(c), mine.c_str(), q.toLower().toUtf8().constData());
            }
        }
        QCOMPARE(differ, 0);
        for (const char *s : {"HKLM\\Software\\ÄÖÜ", "\xff\xfe" "AB", "İSTANBUL", "ΣΑΣ", "\xc0\x80" "Z", "Straße", "\U0001041C"})
            QCOMPARE(QString::fromStdString(updraft::base::Text::lowerUnicode(s)), QString::fromUtf8(s).toLower());
    }

    void utf16MatchesQString()
    {
        const std::string samples[] = {"", "abc", "Über café", "😀x😀", "\xEF\xBC\xA1", "\xC3", "a\xC3(b", "\xED\xA0\x80", "\xF4\x90\x80\x80", "\xC0\xAF", "\xE2\x82", "\xF0\x9F\x98"};
        for (const std::string &u8 : samples) {
            const std::u16string u16 = updraft::base::Text::toUtf16(u8);
            const QString viaQt = QString::fromUtf8(u8.data(), qsizetype(u8.size()));
            QCOMPARE(QString::fromStdU16String(u16), viaQt);
            QCOMPARE(updraft::base::Text::fromUtf16(u16), viaQt.toStdString());
            if (!viaQt.contains(QChar(0xFFFD))) QCOMPARE(u16.size(), updraft::base::Text::utf16Length(u8));   // valid text only
        }
        QCOMPARE(updraft::base::Text::fromUtf16(u"a\xD800" u"b"), std::string("a\xEF\xBF\xBD" "b"));
    }

    void splitAndReplace()
    {
        using T = updraft::base::Text;
        QCOMPARE(T::split("a..b", '.'), (std::vector<std::string>{"a", "", "b"}));
        QCOMPARE(T::split("", '.'), (std::vector<std::string>{""}));
        QCOMPARE(T::replaceAll("x%1y%1", "%1", "<n>"), std::string("x<n>y<n>"));
    }

    void shellQuote()
    {
        QCOMPARE(Text::shellQuote("plain"), std::string("'plain'"));
        QCOMPARE(Text::shellQuote("it's"), std::string("'it'\\''s'"));
        QCOMPARE(Text::shellQuote(""), std::string("''"));
    }
    void bytesIec()
    {
        QCOMPARE(Text::bytesIec(0), std::string("0 B"));
        QCOMPARE(Text::bytesIec(1536), std::string("1.50 KiB"));
        QCOMPARE(Text::bytesIec(5.0 * 1024 * 1024), std::string("5.00 MiB"));
        QCOMPARE(Text::bytesIec(250.0 * 1024 * 1024 * 1024), std::string("250.0 GiB"));
    }
    void bytesSi()
    {
        QCOMPARE(Text::bytesSi(4000), std::string("4 KB"));
        QCOMPARE(Text::bytesSi(48'000'000), std::string("48 MB"));
        QCOMPARE(Text::bytesSi(2'500'000'000), std::string("2.5 GB"));
    }
};

QTEST_APPLESS_MAIN(TstBaseText)
#include "tst_base_text.moc"
