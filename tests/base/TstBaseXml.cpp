#include "support/Test.h"
#include "updraft/base/Plist.h"
#include "updraft/base/Xml.h"
#include "updraft/base/XmlElement.h"

using updraft::base::Xml;
using updraft::base::XmlElement;

class TstBaseXml
{
public:
    void refusesWhatXmlCannotCarry()
    {
        const std::string bad[] =
        {
            "\x01", "a\x0b", "\x1f", "\xff", "\xc0\x80", "\xed\xa0\x80", "\xe2\x82", "\xf4\x90\x80\x80", "\xef\xbf\xbe",
            std::string("a\0z", 3)
        };

        for (const std::string& t : bad)
        {
            const char* b = t.c_str();
            std::string error;

            REQUIRE_MESSAGE((Xml::write({ "a", {}, t, {} }, &error).empty() && !error.empty()), b);
            error.clear();
            REQUIRE_MESSAGE((Xml::write({ "a", { { "v", t } }, {}, {} }, &error).empty() && !error.empty()), b);
        }

        std::string error;

        REQUIRE(Xml::write({ "a", {}, "line\r\nbreak", {} }, &error).empty());
        REQUIRE(Xml::write({ "1a", {}, {}, {} }, &error).empty());
        REQUIRE(Xml::write({ "a b", {}, {}, {} }, &error).empty());
        REQUIRE(Xml::write({ "a", { { "x y", "1" } }, {}, {} }, &error).empty());
        REQUIRE(Xml::write({ "a", {}, "t", { { "b", {}, {}, {} } } }, &error).empty());
        REQUIRE(Xml::write({ "a", { { "x", "1" }, { "x", "2" } }, {}, {} }, &error).empty());
        REQUIRE(Xml::write({ "a", {}, {}, {} }, &error, "x>y").empty());

        // allowed: tabs and line feeds, everything printable, non-BMP text
        REQUIRE(!Xml::write({ "a", { { "v", "\t\n\r" } }, "\t\n\u00e9\U0010FFFF", {} }, &error).empty());
    }

    void readRefusesBrokenDocuments()
    {
        XmlElement element;
        std::string error;

        for (const char* doc :
        {
            "", "<a>", "<a></b>", "<a x='1' x='2'/>", "text only", "<a>&bogus;</a>",
            "<a x='&nope;'/>", "<a>& b</a>", "<a>&#xZZ;</a>"
        })
        {
            REQUIRE_MESSAGE((!Xml::read(doc, &element, &error) && !error.empty()), doc);
        }

        REQUIRE(Xml::read("<a>&amp;&lt;&#65;&#x42;<!-- & --><![CDATA[&]]></a>", &element, &error));
        UPDRAFT_COMPARE(element.text, std::string("&<AB&"));
        REQUIRE(Xml::read("<r><Association Identifier=\".acm\" ProgId=\"A\"/></r>", &element, &error));
        UPDRAFT_COMPARE(element.children.size(), std::size_t(1));
        UPDRAFT_COMPARE(*element.children[0].attribute("ProgId"), std::string("A"));
        REQUIRE(element.children[0].attribute("Nope") == nullptr);
    }
};

UPDRAFT_CASE(TstBaseXml, refusesWhatXmlCannotCarry)
UPDRAFT_CASE(TstBaseXml, readRefusesBrokenDocuments)
