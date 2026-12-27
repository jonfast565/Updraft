#include "updraft/base/Plist.h"
#include "updraft/base/Xml.h"

#include "Test.h"

using updraft::base::Plist;
using updraft::base::Xml;
using updraft::base::XmlElement;

namespace
{

bool same(const XmlElement& a, const XmlElement& b)
{
    if (a.name != b.name || a.text != b.text || a.attributes != b.attributes || a.children.size() != b.children.size())
    {
        return false;
    }

    for (std::size_t i = 0; i < a.children.size(); ++i)
    {
        if (!same(a.children[i], b.children[i]))
        {
            return false;
        }
    }

    return true;
}

} // namespace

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
        XmlElement e;
        std::string error;

        for (const char* doc :
        {
            "", "<a>", "<a></b>", "<a x='1' x='2'/>", "text only", "<a>&bogus;</a>",
            "<a x='&nope;'/>", "<a>& b</a>", "<a>&#xZZ;</a>"
        })
        {
            REQUIRE_MESSAGE((!Xml::read(doc, &e, &error) && !error.empty()), doc);
        }

        REQUIRE(Xml::read("<a>&amp;&lt;&#65;&#x42;<!-- & --><![CDATA[&]]></a>", &e, &error));
        UPDRAFT_COMPARE(e.text, std::string("&<AB&"));
        REQUIRE(Xml::read("<r><Association Identifier=\".acm\" ProgId=\"A\"/></r>", &e, &error));
        UPDRAFT_COMPARE(e.children.size(), std::size_t(1));
        UPDRAFT_COMPARE(*e.children[0].attribute("ProgId"), std::string("A"));
        REQUIRE(e.children[0].attribute("Nope") == nullptr);
    }
};

UPDRAFT_CASE(TstBaseXml, refusesWhatXmlCannotCarry)
UPDRAFT_CASE(TstBaseXml, readRefusesBrokenDocuments)
