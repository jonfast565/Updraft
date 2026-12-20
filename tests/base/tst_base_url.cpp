// base::Url against QUrl(StrictMode) on the properties a pinned download is judged by.
#include "updraft/base/Url.h"

#include <QUrl>
#include "Test.h"
#include <QtCore>

using updraft::base::Url;

class TstBaseUrl : public QObject {
public:
    void agreesWithQUrl_data()
    {
        ::updraft::test::Rows::column("text");
        for (const char *t : {"https://example.com/a/b.msi", "HTTPS://Example.COM/x", "https://example.com:8443/x?y=1", "https://u:p@example.com/x",
                              "https://@example.com/x", "https://example.com/x#frag", "http://127.0.0.1:8080/f", "http://[::1]/f", "https://[::1]:99/f",
                              "https://exa mple.com/", "https://example.com/a b", "https://example.com/%zz", "https://example.com/%41", "https:///x",
                              "https://example.com:99999/x", "https://example.com:/x", "ftp://example.com/x", "https://ex\xc3\xa9.com/",
                              "https://example.com/\x01", "1https://x/", "https://example.com/a|b", "https://example.com/{x}"})
            ::updraft::test::Rows::newRow(t) << static_cast<QString>(QString::fromUtf8(t));
    }
    void agreesWithQUrl()
    {
        UPDRAFT_FETCH(QString, text);
        const QUrl q(text, QUrl::StrictMode);
        const auto u = Url::parse(text.toStdString());
        // We may be stricter than Qt (non-ASCII), never looser.
        if (u) REQUIRE_MESSAGE(q.isValid(), "accepted what Qt rejects");
        if (!u || !q.isValid()) return;
        UPDRAFT_COMPARE(QString::fromStdString(u->scheme()), q.scheme());
        UPDRAFT_COMPARE(u->userInfo().empty(), q.userInfo().isEmpty() && !text.contains("@"));
        UPDRAFT_COMPARE(u->hasFragment(), q.hasFragment());
        UPDRAFT_COMPARE(u->port(), q.port());
        const QString host = q.host().contains(':') ? '[' + q.host() + ']' : q.host();
        UPDRAFT_COMPARE(QString::fromStdString(u->host()), host);
    }

    // RFC 3986 section 5.4: normal and abnormal examples against http://a/b/c/d;p?q
    void resolvesReferences_data()
    {
        ::updraft::test::Rows::column("ref");
        ::updraft::test::Rows::column("expected");
        const char *cases[][2] = {
            {"g:h", "g:h"}, {"g", "http://a/b/c/g"}, {"./g", "http://a/b/c/g"}, {"g/", "http://a/b/c/g/"},
            {"/g", "http://a/g"}, {"//g", "http://g"}, {"?y", "http://a/b/c/d;p?y"}, {"g?y", "http://a/b/c/g?y"},
            {"#s", "http://a/b/c/d;p?q#s"}, {"g#s", "http://a/b/c/g#s"}, {"g?y#s", "http://a/b/c/g?y#s"},
            {";x", "http://a/b/c/;x"}, {"g;x", "http://a/b/c/g;x"}, {"", "http://a/b/c/d;p?q"}, {".", "http://a/b/c/"},
            {"./", "http://a/b/c/"}, {"..", "http://a/b/"}, {"../", "http://a/b/"}, {"../g", "http://a/b/g"},
            {"../..", "http://a/"}, {"../../", "http://a/"}, {"../../g", "http://a/g"}, {"../../../g", "http://a/g"},
            {"../../../../g", "http://a/g"}, {"/./g", "http://a/g"}, {"/../g", "http://a/g"}, {"g.", "http://a/b/c/g."},
            {".g", "http://a/b/c/.g"}, {"g..", "http://a/b/c/g.."}, {"..g", "http://a/b/c/..g"},
            {"./../g", "http://a/b/g"}, {"./g/.", "http://a/b/c/g/"}, {"g/./h", "http://a/b/c/g/h"},
            {"g/../h", "http://a/b/c/h"}, {"g;x=1/./y", "http://a/b/c/g;x=1/y"}, {"g;x=1/../y", "http://a/b/c/y"},
            {"g?y/./x", "http://a/b/c/g?y/./x"}, {"g#s/../x", "http://a/b/c/g#s/../x"},
        };
        for (const auto &c : cases) ::updraft::test::Rows::newRow(c[0]) << static_cast<QString>(QString(c[0])) << static_cast<QString>(QString(c[1]));
    }
    void resolvesReferences()
    {
        UPDRAFT_FETCH(QString, ref);
        UPDRAFT_FETCH(QString, expected);
        const auto base = Url::parse("http://a/b/c/d;p?q");
        const auto r = Url::resolve(*base, ref.toStdString());
        REQUIRE(r);
        UPDRAFT_COMPARE(QString::fromStdString(r->toString()), expected);
        UPDRAFT_COMPARE(QString::fromStdString(r->toString()), QUrl("http://a/b/c/d;p?q").resolved(QUrl(ref)).toString(QUrl::FullyEncoded));
    }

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

UPDRAFT_DATA_CASE(TstBaseUrl, agreesWithQUrl)
UPDRAFT_DATA_CASE(TstBaseUrl, resolvesReferences)
UPDRAFT_CASE(TstBaseUrl, refusesBadResolvedReferences)
UPDRAFT_CASE(TstBaseUrl, rebuildsAndComparesOrigins)
