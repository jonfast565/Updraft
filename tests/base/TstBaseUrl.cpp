// base::Url against QUrl(StrictMode) on the properties a pinned download is judged by.
#include "support/Test.h"
#include "updraft/base/Url.h"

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
};

UPDRAFT_CASE(TstBaseUrl, refusesBadResolvedReferences)
UPDRAFT_CASE(TstBaseUrl, rebuildsAndComparesOrigins)
UPDRAFT_CASE(TstBaseUrl, anAddressForACommand)
