#include "support/TempDir.h"
#include "support/Test.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Plist.h"
#include "updraft/base/Process.h"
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

    void whatIsWrittenReadsBackTheSame()
    {
        XmlElement leaf
        {
            "leaf",
            {
                { "at", "1 < 2 & \"3\"" }
            },
            "a & b <c> \"d\" 'e' \u00e9\U0001F600",
            {}
        };

        XmlElement spaces
        {
            "sp",
            {},
            "  kept  ",
            {}
        };

        const XmlElement root
        {
            "root",
            {
                { "n", "v" }
            },
            {},
            {
                leaf,
                spaces,
                { "empty", {}, {}, {} }
            }
        };

        std::string error;
        const std::string doc = Xml::write(root, &error);

        REQUIRE_MESSAGE(doc.rfind("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n", 0) == 0, error);

        XmlElement back;

        REQUIRE_MESSAGE(Xml::read(doc, &back, &error), error);
        UPDRAFT_COMPARE(back.name, std::string("root"));
        UPDRAFT_COMPARE(back.attributes, root.attributes);
        UPDRAFT_COMPARE(back.children.size(), std::size_t(3));
        UPDRAFT_COMPARE(back.children[0].text, leaf.text);
        UPDRAFT_COMPARE(back.children[0].attributes, leaf.attributes);
        UPDRAFT_COMPARE(back.children[1].text, spaces.text);
        UPDRAFT_COMPARE(back.children[2].name, std::string("empty"));

        // a name that can't be written is found however deep it is
        XmlElement deep
        {
            "a",
            {},
            {},
            {
                { "b", {}, {}, { { "not a name", {}, {}, {} } } }
            }
        };

        REQUIRE((Xml::write(deep, &error).empty() && !error.empty()));
    }

    void plistsAreWhatLaunchdReads()
    {
        using updraft::base::Plist;
        const Plist plist(
            Plist::Dict
            {
                { "Label", "com.acme.a & b <x>" },
                { "ProgramArguments", Plist::strings({ "/opt/a b/x", "--flag=\"q\"", "\u00e9\U0001F600" }) },
                { "RunAtLoad", Plist::boolean(true) },
                { "KeepAlive", Plist::boolean(false) },
                { "Nested", Plist::Dict{ { "Hour", Plist::integer(-3) }, { "Empty", Plist::Array{} } } }
            });
        std::string error;
        const std::string xml = plist.toXml(&error);

        REQUIRE_MESSAGE(!xml.empty(), error);
        REQUIRE(xml.find("<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
                         "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">") != std::string::npos);
        REQUIRE(xml.find("<string>com.acme.a &amp; b &lt;x&gt;</string>") != std::string::npos);
        REQUIRE(xml.find("<integer>-3</integer>") != std::string::npos);
        REQUIRE((Plist(Plist::Dict{ { "Label", "bad\x01" } }).toXml(&error).empty() && !error.empty()));

#ifdef __APPLE__
        // the program that reads them agrees, and sees the values we put in
        updraft::test::TempDir dir;
        const std::string file = dir.filePath("t.plist");

        REQUIRE(updraft::base::Fs::writeFileAtomic(file, xml, &error));

        const auto extract = [&](const std::string& key)
        {
            const auto run =
                updraft::base::Process::run("/usr/bin/plutil", { "-extract", key, "raw", "-n", "-o", "-", file });

            return run.output;
        };

        UPDRAFT_COMPARE(extract("Label"), std::string("com.acme.a & b <x>"));
        UPDRAFT_COMPARE(extract("ProgramArguments.2"), std::string("\u00e9\U0001F600"));
        UPDRAFT_COMPARE(extract("Nested.Hour"), std::string("-3"));
#endif
    }
};

UPDRAFT_CASE(TstBaseXml, refusesWhatXmlCannotCarry)
UPDRAFT_CASE(TstBaseXml, readRefusesBrokenDocuments)
UPDRAFT_CASE(TstBaseXml, whatIsWrittenReadsBackTheSame)
UPDRAFT_CASE(TstBaseXml, plistsAreWhatLaunchdReads)
