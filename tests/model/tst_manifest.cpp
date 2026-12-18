#include "updraft/model/Manifest.h"

#include <QtTest>

using namespace updraft;

static const char *kSha = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

static QByteArray manifestJson(const QString &artifacts, const QString &extra = {})
{
    return QStringLiteral(R"({"product":"acme-app","version":"1.4.2","released":"2026-12-01T10:00:00Z",
        "min_agent":"1.0.0","notes_md":"Fixes","upgrade_from":">=1.0.0","downgrade_allowed":false%2,
        "artifacts":[%1]})").arg(artifacts, extra).toUtf8();
}

static QString artifact(const QString &platform, const QString &asset = {}, const QString &sha = kSha, int size = 123)
{
    return QStringLiteral(R"({"platform":"%1","asset":"%2","size":%3,"sha256":"%4"})")
        .arg(platform, asset.isEmpty() ? "acme-" + platform + ".upkg" : asset).arg(size).arg(sha);
}

static QByteArray minimalManifest()
{
    return QByteArray("{\"product\":\"a\",\"version\":\"1.0.0\",\"artifacts\":[{\"platform\":\"macos-arm64\",\"asset\":\"a.upkg\",\"size\":1,\"sha256\":\"")
           + kSha + "\"}]}";
}

class TstManifest : public QObject {
    Q_OBJECT
private slots:
    void parsesValid()
    {
        QString err;
        const auto m = Manifest::fromJson(manifestJson(artifact("windows-x64") + "," + artifact("macos-arm64")), &err);
        QVERIFY2(m, qPrintable(err));
        QCOMPARE(m->product, QStringLiteral("acme-app"));
        QCOMPARE(m->version.toString(), QStringLiteral("1.4.2"));
        QVERIFY(m->released.isValid());
        QCOMPARE(m->minAgent->toString(), QStringLiteral("1.0.0"));
        QVERIFY(!m->downgradeAllowed);
        QVERIFY(m->upgradeFrom.contains(*Version::parse("1.2.0")));
        QVERIFY(!m->upgradeFrom.contains(*Version::parse("0.9.0")));
        QCOMPARE(m->artifacts.size(), 2);
        QVERIFY(m->artifactFor("macos-arm64"));
        QVERIFY(!m->artifactFor("linux-x64"));
    }

    void downgradesAreOptIn()
    {
        const QByteArray minimal = minimalManifest();
        const auto m = Manifest::fromJson(minimal);
        QVERIFY(m);
        QVERIFY2(!m->downgradeAllowed, "a manifest that says nothing does not allow manual downgrades");
        QVERIFY2(m->undoAllowed, "a manifest that says nothing may be undone within the agent's window");
        QByteArray noUndo = minimal;
        noUndo.replace("{", "{\"undo_allowed\":false,");
        const auto n = Manifest::fromJson(noUndo);
        QVERIFY(n);
        QVERIFY(!n->undoAllowed);
    }

    void rejects_data()
    {
        QTest::addColumn<QByteArray>("json");
        QTest::newRow("not json") << QByteArray("{nope");
        QTest::newRow("no artifacts") << manifestJson("");
        QTest::newRow("bad sha") << manifestJson(artifact("linux-x64", {}, "xyz"));
        QTest::newRow("zero size") << manifestJson(artifact("linux-x64", {}, kSha, 0));
        QTest::newRow("path traversal") << manifestJson(artifact("linux-x64", "../evil.upkg"));
        QTest::newRow("duplicate platform") << manifestJson(artifact("linux-x64") + "," + artifact("linux-x64"));
        QTest::newRow("bad version") << QByteArray(R"({"product":"a","version":"1.0","artifacts":[]})");
        QTest::newRow("bad range") << manifestJson(artifact("linux-x64"), R"(,"upgrade_from":">=x")");
    }
    void rejects()
    {
        QFETCH(QByteArray, json);
        QString err;
        QVERIFY(!Manifest::fromJson(json, &err));
        QVERIFY(!err.isEmpty());
    }
};

QTEST_GUILESS_MAIN(TstManifest)
#include "tst_manifest.moc"
