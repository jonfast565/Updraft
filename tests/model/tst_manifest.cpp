#include "updraft/model/Manifest.h"

#include <QJsonDocument>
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

// Test JSON is written with single quotes so it reads cleanly inside C++ strings.
static QString q(const char *text) { return QString::fromLatin1(text).replace(u'\'', u'"'); }

static QByteArray minimalManifest()
{
    return QByteArray("{\"product\":\"a\",\"version\":\"1.0.0\",\"artifacts\":[{\"platform\":\"macos-arm64\",\"asset\":\"a.upkg\",\"size\":1,\"sha256\":\"")
           + kSha + "\"}]}";
}

static QByteArray external(const QString &artifactFields, const QString &installer)
{
    return manifestJson(q("{'platform':'windows-x64',%1,'size':900,'sha256':'%2','installer':%3}").arg(artifactFields, kSha, installer));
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

    // ---- vendor installers ----
    void vendorInstallersAreHostedOrPinned()
    {
        QString err;
        const auto hosted = Manifest::fromJson(external(q("'asset':'qt-setup.exe'"), q("{'type':'inno'}")), &err);
        QVERIFY2(hosted, qPrintable(err));
        QVERIFY(hosted->artifacts[0].external());
        QCOMPARE(hosted->artifacts[0].installer->type, InstallerSpec::Type::Inno);
        QCOMPARE(hosted->artifacts[0].installer->successCodes, QList<int>{0});
        QCOMPARE(hosted->artifacts[0].installer->timeoutMinutes, 60);

        const auto pinned = Manifest::fromJson(external(q("'url':'https://download.qt.io/official_releases/online_installers/qt-online-installer.exe'"), q("{'type':'qtifw','args':['--accept-licenses','--root','{root}'],'root':'C:/Qt'}")), &err);
        QVERIFY2(pinned, qPrintable(err));
        QVERIFY(pinned->artifacts[0].asset.isEmpty());
        QCOMPARE(pinned->artifacts[0].installer->args, (QStringList{"--accept-licenses", "--root", "{root}"}));

        const auto msi = Manifest::fromJson(external(q("'asset':'a.msi'"), q("{'type':'msi'}")), &err);
        QCOMPARE(msi->artifacts[0].installer->rebootCodes, (QList<int>{3010, 1641}));   // msiexec's own restart codes
    }

    void vendorInstallerDescriptionsAreStrict()
    {
        const QList<QPair<QString, QString>> bad = {
            {q("'asset':'a.exe'"), q("{'type':'wizard'}")},                                                       // unknown type
            {q("'asset':'a.exe'"), q("{'type':'nsis','args':'/S'}")},                                          // a shell string, not a list
            {q("'asset':'a.exe'"), q("{'type':'nsis','args':['/S',3]}")},                                      // non-string argument
            {q("'asset':'a.exe'"), q("{'type':'nsis','args':['{evil}']}")},                                    // unknown placeholder
            {q("'asset':'a.msi'"), q("{'type':'msi','args':['/qn']}")},                                        // msi needs {file}
            {q("'asset':'a.exe'"), q("{'type':'nsis','success_codes':[]}")},
            {q("'asset':'a.exe'"), q("{'type':'nsis','success_codes':[0],'reboot_codes':[0]}")},               // both success and reboot
            {q("'asset':'a.exe'"), q("{'type':'nsis','success_codes':[-1]}")},
            {q("'asset':'a.exe'"), q("{'type':'nsis','attended':'yes'}")},
            {q("'asset':'a.exe'"), q("{'type':'nsis','uninstall':{}}")},                                  // needs the vendor's uninstaller
            {q("'asset':'a.exe'"), q("{'type':'nsis','uninstall':{'program':'../x'}}")},
            {q("'asset':'a.exe'"), q("{'type':'nsis','uninstall':{'program':'/x','args':['{bogus}']}}")},
            {q("'asset':'a.exe'"), q("{'type':'msi','uninstall':{'program':'/x'}}")},
            {q("'asset':'a.exe'"), q("{'type':'msi','uninstall':{'args':['/x']}}")},
            {q("'asset':'a.exe'"), q("{'type':'nsis','timeout_min':0}")},
            {q("'asset':'a.exe'"), q("{'type':'nsis','timeout_min':100000}")},
            {q("'asset':'a.exe'"), q("{'type':'nsis','root':'../etc'}")},
            {q("'asset':'a.exe'"), q("{'type':'nsis','signer':{}}")},
            {q("'asset':'a.exe'"), q("{'type':'nsis','license':{'name':''}}")},
            {q("'asset':'a.exe'"), q("{'type':'nsis','license':{'name':'GPL','text_url':'http://x.org/l'}}")},  // plain http
            {q("'url':'http://vendor.example/a.exe'"), q("{'type':'nsis'}")},                                  // plain http
            {q("'url':'https://user:pw@vendor.example/a.exe'"), q("{'type':'nsis'}")},                         // credentials in the address
            {q("'url':'https://vendor.example/a.exe#frag'"), q("{'type':'nsis'}")},
            {q("'url':'file:///etc/passwd'"), q("{'type':'nsis'}")},
            {q("'asset':'a.exe','url':'https://vendor.example/a.exe'"), q("{'type':'nsis'}")},                // both
            {q("'asset':''"), q("{'type':'nsis'}")},                                                             // neither
        };
        for (const auto &[fields, installer] : bad) {
            QString err;
            QVERIFY2(!Manifest::fromJson(external(fields, installer), &err), qPrintable(fields + " " + installer));
            QVERIFY(!err.isEmpty());
        }
        // a package may not name a url, and a vendor installer has no deltas
        QVERIFY(!Manifest::fromJson(manifestJson(q("{'platform':'x','asset':'a.upkg','url':'https://v.example/a','size':1,'sha256':'") + QString(kSha) + q("'}"))));
        QVERIFY(!Manifest::fromJson(external(q("'asset':'a.exe','delta_from':[{'version':'1.0.0','asset':'d','size':1,'sha256':'") + QString(kSha) + q("'}]"), q("{'type':'nsis'}"))));
    }

    void installerSpecRoundTrips()
    {
        QString err;
        const auto spec = InstallerSpec::fromJson(QJsonDocument::fromJson(q("{'type':'qtifw','args':['--root','{root}'],'success_codes':[0,1],'reboot_codes':[3010],'timeout_min':240,"
            "            'root':'/opt/Qt','uninstall':{'program':'{root}/MaintenanceTool','args':['purge','-c']},'signer':{'subject':'The Qt Company Ltd.','team_id':'X1'},'license':{'name':'LGPL-3.0','text_url':'https://www.gnu.org/licenses/lgpl-3.0.txt'}}").toUtf8()).object(), &err);
        QVERIFY2(spec, qPrintable(err));
        const auto again = InstallerSpec::fromJson(spec->toJson(), &err);
        QVERIFY2(again, qPrintable(err));
        QCOMPARE(again->toJson(), spec->toJson());
        QCOMPARE(again->signer->teamId, QString("X1"));
        QCOMPARE(again->uninstall->program, QString("{root}/MaintenanceTool"));
        QCOMPARE(again->uninstall->args, QStringList({"purge", "-c"}));
        QCOMPARE(again->license->name, QString("LGPL-3.0"));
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
