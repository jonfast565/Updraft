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



};

UPDRAFT_DATA_CASE(TstBaseUrl, agreesWithQUrl)
