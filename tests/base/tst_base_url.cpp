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

    // RFC 3986 section 5.4: normal and abnormal examples against http://a/b/c/d;p?q
    void resolvesReferences_data()
    {
        QTest::addColumn<QString>("ref");
        QTest::addColumn<QString>("expected");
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
        for (const auto &c : cases) QTest::newRow(c[0]) << QString(c[0]) << QString(c[1]);
    }
    void resolvesReferences()
    {
        QFETCH(QString, ref);
        QFETCH(QString, expected);
        const auto base = Url::parse("http://a/b/c/d;p?q");
        const auto r = Url::resolve(*base, ref.toStdString());
        QVERIFY(r);
        QCOMPARE(QString::fromStdString(r->toString()), expected);
        QCOMPARE(QString::fromStdString(r->toString()), QUrl("http://a/b/c/d;p?q").resolved(QUrl(ref)).toString(QUrl::FullyEncoded));
    }

    void refusesBadResolvedReferences()
    {
        const auto base = Url::parse("https://h/x");
        QVERIFY(!Url::resolve(*base, "/a b"));        // a space is not a URL character
        QVERIFY(!Url::resolve(*base, "//[zz]/"));
        QVERIFY(!Url::resolve(*base, "/%zz"));
        QVERIFY(Url::resolve(*base, "HTTPS://Other:8443/p")->toString() == "https://other:8443/p");
    }

    void rebuildsAndComparesOrigins()
    {
        for (const char *t : {"https://u:p@h:1/a?b=c#d", "http://h", "http://h/", "file:///tmp/x", "mailto:a@b", "https://@h/"})
            QCOMPARE(Url::parse(t)->toString(), std::string(t));
        QVERIFY(Url::sameOrigin(*Url::parse("https://H/a"), *Url::parse("https://h:443/b")));
        QVERIFY(!Url::sameOrigin(*Url::parse("https://h"), *Url::parse("http://h")));
        QVERIFY(!Url::sameOrigin(*Url::parse("https://h"), *Url::parse("https://h:8443")));
    }
};

QTEST_APPLESS_MAIN(TstBaseUrl)
#include "tst_base_url.moc"
