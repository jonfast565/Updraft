#include "updraft/core/Redirect.h"

#include <QtTest>

using namespace updraft::net;

class TstRedirect : public QObject {
    Q_OBJECT
private slots:
    void origins()
    {
        QVERIFY(sameOrigin(QUrl("https://API.github.com/a"), QUrl("https://api.github.com:443/b")));
        QVERIFY(!sameOrigin(QUrl("https://api.github.com"), QUrl("https://api.github.com:8443")));
        QVERIFY(!sameOrigin(QUrl("https://api.github.com"), QUrl("http://api.github.com")));
        QVERIFY(!sameOrigin(QUrl("https://api.github.com"), QUrl("https://objects.githubusercontent.com")));
    }

    void decisions_data()
    {
        QTest::addColumn<QString>("from");
        QTest::addColumn<QByteArray>("location");
        QTest::addColumn<bool>("allowed");
        QTest::addColumn<bool>("strip");
        const QString api = "https://api.github.com/repos/o/r/releases/assets/1";
        QTest::newRow("same origin relative") << api << QByteArray("/other") << true << false;
        QTest::newRow("cross origin strips") << api << QByteArray("https://objects.githubusercontent.com/x?sig=1") << true << true;
        QTest::newRow("other port strips") << api << QByteArray("https://api.github.com:8443/x") << true << true;
        QTest::newRow("https->http refused") << api << QByteArray("http://api.github.com/x") << false << false;
        QTest::newRow("file refused") << "http://127.0.0.1:1/x" << QByteArray("file:///etc/passwd") << false << false;
        QTest::newRow("ftp refused") << api << QByteArray("ftp://example.com/x") << false << false;
        QTest::newRow("empty refused") << api << QByteArray() << false << false;
        QTest::newRow("http->https ok") << "http://127.0.0.1:1/x" << QByteArray("https://127.0.0.1:1/x") << true << true;
    }
    void decisions()
    {
        QFETCH(QString, from);
        QFETCH(QByteArray, location);
        QFETCH(bool, allowed);
        QFETCH(bool, strip);
        const auto d = checkRedirect(QUrl(from), QUrl(from), location);
        QCOMPARE(d.allowed, allowed);
        if (allowed)
            QCOMPARE(d.stripAuth, strip);
        else
            QVERIFY(!d.reason.isEmpty());
    }

    void chainComparesAgainstOriginNotPreviousHop()
    {
        // api -> storage -> back to api: auth stays stripped decision is per hop vs the *origin*.
        const QUrl origin("https://api.github.com/a");
        const auto d = checkRedirect(origin, QUrl("https://storage.example/b"), "https://storage.example/c");
        QVERIFY(d.allowed);
        QVERIFY(d.stripAuth);
    }
};

QTEST_GUILESS_MAIN(TstRedirect)
#include "tst_redirect.moc"
