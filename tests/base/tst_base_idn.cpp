#include "updraft/base/Idn.h"

#include <QtTest>

using updraft::base::Idn;

class TstBaseIdn : public QObject {
    Q_OBJECT
private slots:
    void asciiStaysAsItIs()
    {
        QCOMPARE(*Idn::toAscii("Downloads.Example.com"), std::string("downloads.example.com"));
        QCOMPARE(*Idn::toAscii("xn--bcher-kva.example"), std::string("xn--bcher-kva.example"));
    }
    void unicodeBecomesPunycode()
    {
        QCOMPARE(*Idn::toAscii("b\xc3\xbc" "cher.de"), std::string("xn--bcher-kva.de"));
        QCOMPARE(*Idn::toAscii("B\xc3\x9c" "CHER.de"), std::string("xn--bcher-kva.de"));    // upper case folds
        QCOMPARE(*Idn::toAscii("fa\xc3\x9f.de"), std::string("xn--fa-hia.de"));             // IDNA 2008: no ss mapping
    }
    void invalidIsRefused()
    {
        QVERIFY(!Idn::toAscii(""));
        QVERIFY(!Idn::toAscii("\xff\xfe.example"));                                          // not UTF-8
        QVERIFY(!Idn::toAscii("a\xe2\x80\x8b" "b.example"));                                 // zero-width space
        QVERIFY(!Idn::toAscii(std::string_view("a\0b", 3)));
    }
};

QTEST_GUILESS_MAIN(TstBaseIdn)
#include "tst_base_idn.moc"
