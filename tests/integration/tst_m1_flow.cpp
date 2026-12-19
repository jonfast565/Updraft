// M1 exit criterion: fetch a signed manifest from (fake) GitHub, verify it, then download
// and verify the platform artifact while surviving a dropped connection and a restart.
#include "updraft/core/Crypto.h"
#include "updraft/core/QtText.h"
#include "updraft/core/Platform.h"
#include "updraft/github/GitHubClient.h"
#include "updraft/io/QtHttpClient.h"
#include <QNetworkAccessManager>
#include "updraft/model/Manifest.h"
#include "updraft/model/SignedDocument.h"
#include "updraft/state/StateDb.h"
#include "updraft/transfer/DownloadManager.h"
#include "../support/TestDownloads.h"
#include "../support/FakeGitHub.h"
#include "../support/TestUtil.h"

#include <QRandomGenerator>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace updraft;
using namespace updraft::test;

class TstM1Flow : public QObject {
    Q_OBJECT
private slots:
    void signedManifestToVerifiedPackage()
    {
        FakeGitHub gh;
        QVERIFY(gh.start());
        QTemporaryDir dir;

        // --- publisher side ---
        const auto keys = crypto::generateKeyPair();
        QByteArray pkg(2 * 1024 * 1024, Qt::Uninitialized);
        QRandomGenerator(7).fillRange(reinterpret_cast<quint32 *>(pkg.data()), pkg.size() / 4);
        const QString platform = currentPlatformId();
        const QString assetName = "acme-1.4.2-" + platform + ".upkg";
        const QByteArray manifest = QStringLiteral(R"({
  "product": "acme-app", "version": "1.4.2", "released": "2026-12-01T10:00:00Z",
  "artifacts": [ {"platform": "%1", "asset": "%2", "size": %3, "sha256": "%4"} ]
})").arg(platform, assetName).arg(pkg.size()).arg(crypto::sha256Hex(pkg)).toUtf8();
        gh.addAsset("acme", "app", "v1.4.2", assetName, pkg);
        gh.addAsset("acme", "app", "v1.4.2", "manifest.json", manifest);
        gh.addAsset("acme", "app", "v1.4.2", "manifest.json.sig", QtBytes::fromStd(SignedDocument::sign(QtBytes::view(manifest), QtBytes::view(keys.secretKey))));

        // --- agent side ---
        GitHubConfig cfg;
        cfg.apiBase = gh.baseUrl().toString().toStdString();
        cfg.token = "tok";
        QNetworkAccessManager nam;
        io::QtHttpClient http(&nam);
        GitHubClient client(cfg, http);
        const RepoRef repo{"acme", "app"};

        auto rel = await<base::Result<Release>>([&](auto cb) { client.releaseByTag(repo, "v1.4.2", cb); });
        QVERIFY(rel && rel->ok());
        const ReleaseAsset *mAsset = (*rel)->asset("manifest.json");
        const ReleaseAsset *sAsset = (*rel)->asset("manifest.json.sig");
        QVERIFY(mAsset && sAsset);
        auto mBytes = await<base::Result<std::string>>([&](auto cb) { client.fetchAsset(*mAsset, cb); });
        auto sBytes = await<base::Result<std::string>>([&](auto cb) { client.fetchAsset(*sAsset, cb); });
        QVERIFY(mBytes && mBytes->ok() && sBytes && sBytes->ok());

        // Wrong key must be rejected before parsing.
        const auto otherKey = crypto::generateKeyPair().publicKey.toBase64();
        QVERIFY(!QtBytes::text(SignedDocument::verify(std::string_view(**mBytes), std::string_view(**sBytes), QtBytes::view(otherKey))).isEmpty());
        QCOMPARE(QtBytes::text(SignedDocument::verify(std::string_view(**mBytes), std::string_view(**sBytes), QtBytes::view(keys.publicKey.toBase64()))), QString());

        std::string err;
        const auto m = Manifest::fromJson(std::string_view(**mBytes), &err);
        QVERIFY2(m, err.c_str());
        const Artifact *art = m->artifactFor(platform.toStdString());
        QVERIFY(art);
        const ReleaseAsset *pkgAsset = (*rel)->asset(art->asset);
        QVERIFY(pkgAsset);
        QCOMPARE(pkgAsset->size, art->size);

        // Download: dropped once, then the "daemon" restarts mid-download.
        StateDb db;
        QVERIFY(db.open(dir.filePath("state.db").toStdString()));
        gh.dropDlAfter = 512 * 1024;
        gh.dropDlTimes = 2;
        DownloadRequest dr;
        dr.request = client.assetDownloadRequest(pkgAsset->apiUrl);
        dr.destPath = dir.filePath("cache/" + QString::fromStdString(art->asset)).toStdString();
        dr.expectedSize = art->size;
        dr.expectedSha256 = art->sha256;

        int id = 0;
        {
            TestDownloads first(&db, &nam);
            DownloadManager::Options o;
            o.baseRetryDelayMs = 10;
            o.maxAttempts = 2; // first drop -> retry with Range, second drop -> give up
            first.setOptions(o);
            QSignalSpy failed(&first, &TestDownloads::failed);
            id = first.enqueue(dr);
            QVERIFY(failed.wait(15000));
        }
        QCOMPARE(db.download(id)->received, 1024 * 1024);

        TestDownloads second(&db, &nam);
        DownloadManager::Options o;
        o.baseRetryDelayMs = 10;
        second.setOptions(o);
        second.setRequestFactory([&client](const std::string &u) { return client.assetDownloadRequest(u); });
        QSignalSpy done(&second, &TestDownloads::finished);
        QVERIFY(second.resume(id));
        QVERIFY(done.wait(15000));

        QFile f(QString::fromStdString(dr.destPath));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(crypto::sha256Hex(f.readAll()), art->sha256);

        const auto dls = gh.requestsMatching("/dl/" + QByteArray::number(pkgAsset->id));
        QCOMPARE(dls.size(), 3);
        QCOMPARE(dls[1].headers.value("range"), QByteArray("bytes=524288-"));
        QCOMPARE(dls[2].headers.value("range"), QByteArray("bytes=1048576-"));
        for (const auto &r : dls)
            QVERIFY(!r.headers.contains("authorization"));
        // Resumed request went back through the API (fresh redirect), with auth.
        QCOMPARE(gh.requestsMatching("/repos/acme/app/releases/assets/").last().headers.value("authorization"),
                 QByteArray("Bearer tok"));
    }
};

QTEST_GUILESS_MAIN(TstM1Flow)
#include "tst_m1_flow.moc"
