#include "updraft/base/Text.h"

#include <QtTest>

using updraft::base::Text;

class TstBaseText : public QObject {
    Q_OBJECT
private slots:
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
