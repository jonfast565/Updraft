#include "support/Test.h"
#include "updraft/base/Idn.h"

using updraft::base::Idn;

class TstBaseIdn
{
public:
    void asciiStaysAsItIs()
    {
        UPDRAFT_COMPARE(*Idn::toAscii("Downloads.Example.com"), std::string("downloads.example.com"));
        UPDRAFT_COMPARE(*Idn::toAscii("xn--bcher-kva.example"), std::string("xn--bcher-kva.example"));
    }

    void unicodeBecomesPunycode()
    {
        UPDRAFT_COMPARE(*Idn::toAscii("b\xc3\xbc"
                                      "cher.de"),
                        std::string("xn--bcher-kva.de"));
        UPDRAFT_COMPARE(*Idn::toAscii("B\xc3\x9c"
                                      "CHER.de"),
                        std::string("xn--bcher-kva.de"));                              // upper case folds
        UPDRAFT_COMPARE(*Idn::toAscii("fa\xc3\x9f.de"), std::string("xn--fa-hia.de")); // IDNA 2008: no ss mapping
    }

    void oneNameHasOneForm()
    {
        UPDRAFT_COMPARE(*Idn::toAscii("bu\xcc\x88"
                                      "cher.de"),
                        std::string("xn--bcher-kva.de")); // u and two dots
        UPDRAFT_COMPARE(*Idn::toAscii("_x.\xc3\xbc.de"), std::string("_x.xn--tda.de"));
        UPDRAFT_COMPARE(*Idn::toAscii("\xc3\xbc.de."), std::string("xn--tda.de."));
        UPDRAFT_COMPARE(*Idn::toAscii("\xe6\x97\xa5\xe6\x9c\xac.jp"), std::string("xn--wgv71a.jp"));
    }

    void invalidIsRefused()
    {
        REQUIRE(!Idn::toAscii("\xe2\x98\x83.net")); // a snowman
        REQUIRE(!Idn::toAscii("a_\xc3\xbc.de"));    // only an ASCII label may have that
        REQUIRE(!Idn::toAscii("\xc3\xbc\xe3\x80\x82"
                              "de"));           // a full stop that isn't one
        REQUIRE(!Idn::toAscii("a\xcd\xbe.de")); // a Greek question mark, which looks like ;
        REQUIRE(!Idn::toAscii("ab--\xc3\xbc.de"));
        REQUIRE(!Idn::toAscii(""));
        REQUIRE(!Idn::toAscii("\xff\xfe.example")); // not UTF-8
        REQUIRE(!Idn::toAscii("a\xe2\x80\x8b"
                              "b.example")); // zero-width space
        REQUIRE(!Idn::toAscii(std::string_view("a\0b", 3)));
    }
};

UPDRAFT_CASE(TstBaseIdn, asciiStaysAsItIs)
UPDRAFT_CASE(TstBaseIdn, unicodeBecomesPunycode)
UPDRAFT_CASE(TstBaseIdn, oneNameHasOneForm)
UPDRAFT_CASE(TstBaseIdn, invalidIsRefused)
