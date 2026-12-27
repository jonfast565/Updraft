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

    void invalidIsRefused()
    {
        REQUIRE(!Idn::toAscii(""));
        REQUIRE(!Idn::toAscii("\xff\xfe.example")); // not UTF-8
        REQUIRE(!Idn::toAscii("a\xe2\x80\x8b"
                              "b.example")); // zero-width space
        REQUIRE(!Idn::toAscii(std::string_view("a\0b", 3)));
    }
};

UPDRAFT_CASE(TstBaseIdn, asciiStaysAsItIs)
UPDRAFT_CASE(TstBaseIdn, unicodeBecomesPunycode)
UPDRAFT_CASE(TstBaseIdn, invalidIsRefused)
