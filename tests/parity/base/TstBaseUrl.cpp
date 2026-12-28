// base::Url against QUrl(StrictMode) on the properties a pinned download is judged by.
#include "support/Rows.h"
#include "support/Test.h"
#include "updraft/base/Url.h"

#include <QUrl>
#include <QtCore>
#include <QObject>
#include <QString>

using updraft::base::Url;

class TstBaseUrl : public QObject
{
public:
    void agreesWithQUrl_data()
    {
        ::updraft::test::Rows::column("text");

        for (const char* t :
        {
            "https://example.com/a/b.msi",
            "HTTPS://Example.COM/x",
            "https://example.com:8443/x?y=1",
            "https://u:p@example.com/x",
            "https://@example.com/x",
            "https://example.com/x#frag",
            "http://127.0.0.1:8080/f",
            "http://[::1]/f",
            "https://[::1]:99/f",
            "https://exa mple.com/",
            "https://example.com/a b",
            "https://example.com/%zz",
            "https://example.com/%41",
            "https:///x",
            "https://example.com:99999/x",
            "https://example.com:/x",
            "ftp://example.com/x",
            "https://ex\xc3\xa9.com/",
            "https://example.com/\x01",
            "1https://x/",
            "https://example.com/a|b",
            "https://example.com/{x}"
        })
        {
            ::updraft::test::Rows::newRow(t) << static_cast<QString>(QString::fromUtf8(t));
        }
    }

    void agreesWithQUrl()
    {
        UPDRAFT_FETCH(QString, text);

        const QUrl url(text, QUrl::StrictMode);
        const auto parsedUrl = Url::parse(text.toStdString());

        // We may be stricter than Qt (non-ASCII), never looser.
        if (parsedUrl)
        {
            REQUIRE_MESSAGE(url.isValid(), "accepted what Qt rejects");
        }

        if (!parsedUrl || !url.isValid())
        {
            return;
        }

        UPDRAFT_COMPARE(QString::fromStdString(parsedUrl->scheme()), url.scheme());
        UPDRAFT_COMPARE(parsedUrl->userInfo().empty(), url.userInfo().isEmpty() && !text.contains("@"));
        UPDRAFT_COMPARE(parsedUrl->hasFragment(), url.hasFragment());
        UPDRAFT_COMPARE(parsedUrl->port(), url.port());

        const QString host = url.host().contains(':') ? '[' + url.host() + ']' : url.host();

        UPDRAFT_COMPARE(QString::fromStdString(parsedUrl->host()), host);
    }

    // RFC 3986 section 5.4: normal and abnormal examples against http://a/b/c/d;p?q
    void resolvesReferences_data()
    {
        ::updraft::test::Rows::column("ref");
        ::updraft::test::Rows::column("expected");

        const char* cases[][2] =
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

        for (const auto& c : cases)
        {
            ::updraft::test::Rows::newRow(c[0])
                << static_cast<QString>(QString(c[0])) << static_cast<QString>(QString(c[1]));
        }
    }

    void resolvesReferences()
    {
        UPDRAFT_FETCH(QString, ref);
        UPDRAFT_FETCH(QString, expected);

        const auto base = Url::parse("http://a/b/c/d;p?q");
        const auto resolved = Url::resolve(*base, ref.toStdString());

        REQUIRE(resolved);
        UPDRAFT_COMPARE(QString::fromStdString(resolved->toString()), expected);
        UPDRAFT_COMPARE(QString::fromStdString(resolved->toString()),
                        QUrl("http://a/b/c/d;p?q").resolved(QUrl(ref)).toString(QUrl::FullyEncoded));
    }
};

UPDRAFT_DATA_CASE(TstBaseUrl, agreesWithQUrl)
UPDRAFT_DATA_CASE(TstBaseUrl, resolvesReferences)
