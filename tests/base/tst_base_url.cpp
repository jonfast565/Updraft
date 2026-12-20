// base::Url against QUrl(StrictMode) on the properties a pinned download is judged by.
#include "updraft/base/Url.h"

#include <QUrl>
#include "Test.h"
#include <QtCore>

using updraft::base::Url;

class TstBaseUrl : public QObject {
public:


    void refusesBadResolvedReferences()
    {
        const auto base = Url::parse("https://h/x");
        REQUIRE(!Url::resolve(*base, "/a b"));        // a space is not a URL character
        REQUIRE(!Url::resolve(*base, "//[zz]/"));
        REQUIRE(!Url::resolve(*base, "/%zz"));
        REQUIRE(Url::resolve(*base, "HTTPS://Other:8443/p")->toString() == "https://other:8443/p");
    }

    void rebuildsAndComparesOrigins()
    {
        for (const char *t : {"https://u:p@h:1/a?b=c#d", "http://h", "http://h/", "file:///tmp/x", "mailto:a@b", "https://@h/"})
            UPDRAFT_COMPARE(Url::parse(t)->toString(), std::string(t));
        REQUIRE(Url::sameOrigin(*Url::parse("https://H/a"), *Url::parse("https://h:443/b")));
        REQUIRE(!Url::sameOrigin(*Url::parse("https://h"), *Url::parse("http://h")));
        REQUIRE(!Url::sameOrigin(*Url::parse("https://h"), *Url::parse("https://h:8443")));
    }
};

UPDRAFT_CASE(TstBaseUrl, refusesBadResolvedReferences)
UPDRAFT_CASE(TstBaseUrl, rebuildsAndComparesOrigins)
