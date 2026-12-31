// base::Url against QUrl(StrictMode) on the properties a pinned download is judged by.
#include "support/Test.h"
#include "updraft/base/Url.h"

#include <string>

using updraft::base::Url;

class TstBaseUrl
{
public:
    void refusesBadResolvedReferences()
    {
        const auto base = Url::parse("https://h/x");

        REQUIRE(!Url::resolve(*base, "/a b")); // a space is not a URL character
        REQUIRE(!Url::resolve(*base, "//[zz]/"));
        REQUIRE(!Url::resolve(*base, "/%zz"));
        REQUIRE(Url::resolve(*base, "HTTPS://Other:8443/p")->toString() == "https://other:8443/p");
    }

    void rebuildsAndComparesOrigins()
    {
        for (const char* t :
             { "https://u:p@h:1/a?b=c#d", "http://h", "http://h/", "file:///tmp/x", "mailto:a@b", "https://@h/" })
        {
            UPDRAFT_COMPARE(Url::parse(t)->toString(), std::string(t));
        }

        REQUIRE(Url::sameOrigin(*Url::parse("https://H/a"), *Url::parse("https://h:443/b")));
        REQUIRE(!Url::sameOrigin(*Url::parse("https://h"), *Url::parse("http://h")));
        REQUIRE(!Url::sameOrigin(*Url::parse("https://h"), *Url::parse("https://h:8443")));
    }

    void aPlainServerIsNothingElse()
    {
        for (const char* good : { "http://10.0.0.5:8071", "https://a.example", "https://a.example/" })
        {
            REQUIRE_MESSAGE(Url::parse(good)->isPlainServer(), good);
        }

        for (const char* bad :
        {
            "ftp://a.example", "http://me@a.example", "http://a.example/x", "http://a.example?q",
            "http://a.example#f", "http://a.example:0"
        })
        {
            const auto url = Url::parse(bad);

            REQUIRE_MESSAGE(!(url && url->isPlainServer()), bad);
        }
    }

    void anAddressForACommand()
    {
        for (const char* good :
             { "https://fleet.example.com:8444/mcp", "http://127.0.0.1:9/mcp", "https://[2001:db8::1]/mcp" })
        {
            UPDRAFT_COMPARE(Url::forCommand(good), std::string(good));
        }

        for (const char* bad :
             {
                 "", "fleet.example.com/mcp", "file:///mcp", "https://u:p@h/mcp", "https://h/mcp\"; echo x; \"",
                 "https://h/$(id)", "https://h/`id`", "https://h/mcp\nid", "https://h/%PATH%", "https://h/a;b",
                 "https://h/a&b", "https://h/!x", "https://$(id)/mcp", "https://h/mcp?a=b"
             })
        {
            REQUIRE_MESSAGE(Url::forCommand(bad).empty(), bad);
        }
    }

    // RFC 3986 section 5.4: normal and abnormal examples against http://a/b/c/d;p?q
    void resolvesReferences()
    {
        static const char* const cases[][2] =
        {
            { "g:h", "g:h" },
            { "g", "http://a/b/c/g" },
            { "./g", "http://a/b/c/g" },
            { "g/", "http://a/b/c/g/" },
            { "/g", "http://a/g" },
            { "//g", "http://g" },
            { "?y", "http://a/b/c/d;p?y" },
            { "g?y", "http://a/b/c/g?y" },
            { "#s", "http://a/b/c/d;p?q#s" },
            { "g#s", "http://a/b/c/g#s" },
            { "g?y#s", "http://a/b/c/g?y#s" },
            { ";x", "http://a/b/c/;x" },
            { "g;x", "http://a/b/c/g;x" },
            { "", "http://a/b/c/d;p?q" },
            { ".", "http://a/b/c/" },
            { "./", "http://a/b/c/" },
            { "..", "http://a/b/" },
            { "../", "http://a/b/" },
            { "../g", "http://a/b/g" },
            { "../..", "http://a/" },
            { "../../", "http://a/" },
            { "../../g", "http://a/g" },
            { "../../../g", "http://a/g" },
            { "../../../../g", "http://a/g" },
            { "/./g", "http://a/g" },
            { "/../g", "http://a/g" },
            { "g.", "http://a/b/c/g." },
            { ".g", "http://a/b/c/.g" },
            { "g..", "http://a/b/c/g.." },
            { "..g", "http://a/b/c/..g" },
            { "./../g", "http://a/b/g" },
            { "./g/.", "http://a/b/c/g/" },
            { "g/./h", "http://a/b/c/g/h" },
            { "g/../h", "http://a/b/c/h" },
            { "g;x=1/./y", "http://a/b/c/g;x=1/y" },
            { "g;x=1/../y", "http://a/b/c/y" },
            { "g?y/./x", "http://a/b/c/g?y/./x" },
            { "g#s/../x", "http://a/b/c/g#s/../x" },
        };

        const auto base = Url::parse("http://a/b/c/d;p?q");
        for (const auto& [ref, want] : cases)
        {
            const auto resolved = Url::resolve(*base, ref);

            REQUIRE_MESSAGE(resolved, ref);
            UPDRAFT_COMPARE(resolved->toString(), std::string(want));
        }
    }

    void readsAddressesStrictly()
    {
        const auto url = Url::parse("HTTPS://Example.COM:8443/x?y=1#f");

        REQUIRE(url);
        UPDRAFT_COMPARE(url->scheme(), std::string("https"));
        UPDRAFT_COMPARE(url->host(), std::string("example.com"));
        UPDRAFT_COMPARE(url->port(), 8443);
        REQUIRE((url->hasFragment() && url->userInfo().empty()));
        UPDRAFT_COMPARE(Url::parse("http://[::1]:99/f")->host(), std::string("[::1]"));
        UPDRAFT_COMPARE(Url::parse("https://u:p@example.com/x")->userInfo(), std::string("u:p"));
        UPDRAFT_COMPARE(Url::parse("https://example.com/x")->port(), -1);

        for (const char* bad :
        {
            "https://exa mple.com/", "https://example.com/a b", "https://example.com/%zz",
            "https://example.com:99999/x", "https://ex\xc3\xa9.com/", "https://example.com/\x01",
            "1https://x/", "https://example.com/{x}"
        })
        {
            REQUIRE_MESSAGE(!Url::parse(bad), bad);
        }
    }

    // A broken escape stays as it is written.
    void escapesAreDecoded()
    {
        UPDRAFT_COMPARE(Url::percentDecode("/a%20b%2Fx/caf%C3%A9"), std::string("/a b/x/caf\u00e9"));

        for (const char* raw : { "/%zz", "/x%", "/x%4", "/%g1", "/a+b" })
        {
            UPDRAFT_COMPARE(Url::percentDecode(raw), std::string(raw));
        }
    }
};

UPDRAFT_CASE(TstBaseUrl, refusesBadResolvedReferences)
UPDRAFT_CASE(TstBaseUrl, rebuildsAndComparesOrigins)
UPDRAFT_CASE(TstBaseUrl, aPlainServerIsNothingElse)
UPDRAFT_CASE(TstBaseUrl, anAddressForACommand)
UPDRAFT_CASE(TstBaseUrl, resolvesReferences)
UPDRAFT_CASE(TstBaseUrl, readsAddressesStrictly)
UPDRAFT_CASE(TstBaseUrl, escapesAreDecoded)
