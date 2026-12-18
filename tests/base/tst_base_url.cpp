// base::Url against QUrl(StrictMode) on the properties a pinned download is judged by.
#include "updraft/base/Url.h"

#include <QUrl>
#include <QtTest>

using updraft::base::Url;

class TstBaseUrl : public QObject {
    Q_OBJECT
private slots:
    void agreesWithQUrl_data()
    {
        QTest::addColumn<QString>("text");
        for (const char *t : {"https://example.com/a/b.msi", "HTTPS://Example.COM/x", "https://example.com:8443/x?y=1", "https://u:p@example.com/x",
                              "https://@example.com/x", "https://example.com/x#frag", "http://127.0.0.1:8080/f", "http://[::1]/f", "https://[::1]:99/f",
                              "https://exa mple.com/", "https://example.com/a b", "https://example.com/%zz", "https://example.com/%41", "https:///x",
                              "https://example.com:99999/x", "https://example.com:/x", "ftp://example.com/x", "https://ex\xc3\xa9.com/",
                              "https://example.com/\x01", "1https://x/", "https://example.com/a|b", "https://example.com/{x}"})
            QTest::newRow(t) << QString::fromUtf8(t);
    }
    void agreesWithQUrl()
    {
        QFETCH(QString, text);
        const QUrl q(text, QUrl::StrictMode);
        const auto u = Url::parse(text.toStdString());
        // We may be stricter than Qt (non-ASCII), never looser.
        if (u) QVERIFY2(q.isValid(), "accepted what Qt rejects");
        if (!u || !q.isValid()) return;
        QCOMPARE(QString::fromStdString(u->scheme()), q.scheme());
        QCOMPARE(u->userInfo().empty(), q.userInfo().isEmpty() && !text.contains("@"));
        QCOMPARE(u->hasFragment(), q.hasFragment());
        QCOMPARE(u->port(), q.port());
        const QString host = q.host().contains(':') ? '[' + q.host() + ']' : q.host();
        QCOMPARE(QString::fromStdString(u->host()), host);
    }
};

QTEST_APPLESS_MAIN(TstBaseUrl)
#include "tst_base_url.moc"
