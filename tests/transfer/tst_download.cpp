#include "updraft/core/Crypto.h"
#include "updraft/github/GitHubClient.h"
#include "updraft/io/QtHttpClient.h"
#include <QNetworkAccessManager>
#include "updraft/state/StateDb.h"
#include "updraft/transfer/DownloadManager.h"
#include "../support/FakeGitHub.h"

#include <QElapsedTimer>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace updraft;
using namespace updraft::test;

class TstDownload : public QObject {
    Q_OBJECT

    FakeGitHub *gh = nullptr;
    QTemporaryDir *dir = nullptr;
    QByteArray data;
    qint64 assetId = 0;

    QByteArray randomBytes(int n)
    {
        QByteArray b(n, Qt::Uninitialized);
        QRandomGenerator rng(42);
        rng.fillRange(reinterpret_cast<quint32 *>(b.data()), n / 4);
        return b;
    }

    QUrl dlUrl() const { return QUrl(gh->altBaseUrl().toString() + "/dl/" + QString::number(assetId)); }

    DownloadRequest request(const QString &name = "pkg.upkg")
    {
        DownloadRequest r;
        r.request.url = dlUrl().toString().toStdString();
        r.destPath = dir->filePath(name);
        r.expectedSize = data.size();
        r.expectedSha256 = crypto::sha256Hex(data);
        return r;
    }

    static DownloadManager::Options fast()
    {
        DownloadManager::Options o;
        o.baseRetryDelayMs = 10;
        o.maxRetryDelayMs = 50;
        o.progressIntervalMs = 0;
        return o;
    }

    QByteArray readFile(const QString &p)
    {
        QFile f(p);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }

private slots:
    void init()
    {
        gh = new FakeGitHub(this);
        QVERIFY(gh->start());
        dir = new QTemporaryDir;
        data = randomBytes(1024 * 1024 + 123);
        assetId = gh->addAsset("acme", "app", "v1.0.0", "acme.upkg", data);
    }
    void cleanup()
    {
        delete gh;
        delete dir;
    }

    void simpleDownload()
    {
        DownloadManager dm;
        dm.setOptions(fast());
        QSignalSpy done(&dm, &DownloadManager::finished);
        QSignalSpy prog(&dm, &DownloadManager::progress);
        const int id = dm.enqueue(request());
        QVERIFY(done.wait(10000));
        QCOMPARE(done.first().at(0).toInt(), id);
        QCOMPARE(readFile(dir->filePath("pkg.upkg")), data);
        QVERIFY(!QFile::exists(dir->filePath("pkg.upkg.part")));
        QVERIFY(!prog.isEmpty());
        const auto last = prog.last().at(0).value<DownloadProgress>();
        QCOMPARE(last.received, qint64(data.size()));
        QCOMPARE(last.total, qint64(data.size()));
        QCOMPARE(dm.state(id), DownloadManager::State::Done);
    }

    void resumesAfterDropWithRange()
    {
        gh->dropDlAfter = 300000;
        DownloadManager dm;
        dm.setOptions(fast());
        QSignalSpy done(&dm, &DownloadManager::finished);
        dm.enqueue(request());
        QVERIFY(done.wait(10000));
        QCOMPARE(readFile(dir->filePath("pkg.upkg")), data);
        const auto dls = gh->requestsMatching("/dl/");
        QCOMPARE(dls.size(), 2);
        QVERIFY(!dls[0].headers.contains("range"));
        QCOMPARE(dls[1].headers.value("range"), QByteArray("bytes=300000-"));
    }

    void stalledConnectionTimesOutAndResumes()
    {
        gh->stallDlAfter = 250000;
        DownloadManager dm;
        auto o = fast();
        o.transferTimeoutMs = 500;
        dm.setOptions(o);
        QSignalSpy done(&dm, &DownloadManager::finished);
        dm.enqueue(request());
        QVERIFY(done.wait(10000));
        QCOMPARE(readFile(dir->filePath("pkg.upkg")), data);
        const auto dls = gh->requestsMatching("/dl/");
        QCOMPARE(dls.size(), 2);
        QCOMPARE(dls[1].headers.value("range"), QByteArray("bytes=250000-"));
    }

    void restartsWhenRangeIgnored()
    {
        gh->dropDlAfter = 300000;
        gh->honorRange = false;
        DownloadManager dm;
        dm.setOptions(fast());
        QSignalSpy done(&dm, &DownloadManager::finished);
        dm.enqueue(request());
        QVERIFY(done.wait(10000));
        QCOMPARE(readFile(dir->filePath("pkg.upkg")), data);
    }

    void corruptedOnceThenRetried()
    {
        gh->corruptDlAt = "5000";
        DownloadManager dm;
        dm.setOptions(fast());
        QSignalSpy done(&dm, &DownloadManager::finished);
        dm.enqueue(request());
        QVERIFY(done.wait(10000));
        QCOMPARE(readFile(dir->filePath("pkg.upkg")), data);
        QCOMPARE(gh->requestsMatching("/dl/").size(), 2);
    }

    void wrongHashFailsAndLeavesNothing()
    {
        DownloadManager dm;
        auto o = fast();
        o.maxAttempts = 2;
        dm.setOptions(o);
        QSignalSpy failed(&dm, &DownloadManager::failed);
        auto req = request();
        req.expectedSha256 = QString(64, u'0');
        dm.enqueue(req);
        QVERIFY(failed.wait(10000));
        QCOMPARE(failed.first().at(1).value<Error>().kind, Error::Kind::HashMismatch);
        QVERIFY(!QFile::exists(req.destPath));
        QVERIFY(!QFile::exists(req.destPath + ".part"));
        QCOMPARE(gh->requestsMatching("/dl/").size(), 2);
    }

    void sizeMismatch()
    {
        DownloadManager dm;
        dm.setOptions(fast());
        QSignalSpy failed(&dm, &DownloadManager::failed);
        auto req = request();
        req.expectedSize = 10;
        dm.enqueue(req);
        QVERIFY(failed.wait(10000));
        QCOMPARE(failed.first().at(1).value<Error>().kind, Error::Kind::SizeMismatch);
    }

    void notFoundIsNotRetried()
    {
        DownloadManager dm;
        dm.setOptions(fast());
        QSignalSpy failed(&dm, &DownloadManager::failed);
        auto req = request();
        req.request.url = (gh->baseUrl().toString() + "/dl/999999").toStdString();
        dm.enqueue(req);
        QVERIFY(failed.wait(10000));
        QCOMPARE(failed.first().at(1).value<Error>().kind, Error::Kind::NotFound);
        QCOMPARE(gh->requests.size(), 1);
    }

    void serverErrorsAreRetried()
    {
        gh->failNext = 2;
        DownloadManager dm;
        dm.setOptions(fast());
        QSignalSpy done(&dm, &DownloadManager::finished);
        dm.enqueue(request());
        QVERIFY(done.wait(10000));
        QCOMPARE(gh->requests.size(), 3);
    }

    void givesUpAfterMaxAttempts()
    {
        gh->failNext = 100;
        DownloadManager dm;
        auto o = fast();
        o.maxAttempts = 3;
        dm.setOptions(o);
        QSignalSpy failed(&dm, &DownloadManager::failed);
        dm.enqueue(request());
        QVERIFY(failed.wait(10000));
        QCOMPARE(gh->requests.size(), 3);
    }

    void resumesAcrossRestartFromStateDb()
    {
        StateDb db;
        QVERIFY(db.open(dir->filePath("state.db").toStdString()));
        gh->dropDlAfter = 400000;
        int id = 0;
        {
            DownloadManager first(nullptr, &db);
            auto o = fast();
            o.maxAttempts = 1;
            first.setOptions(o);
            QSignalSpy failed(&first, &DownloadManager::failed);
            id = first.enqueue(request());
            QVERIFY(failed.wait(10000));
        }
        const auto rec = db.download(id);
        QVERIFY(rec);
        QCOMPARE(rec->state, std::string("failed"));
        QCOMPARE(rec->received, std::int64_t(400000));
        QCOMPARE(db.unfinishedDownloads().size(), std::size_t(1));

        // "Daemon restarted": new manager, same db, factory re-attaches headers.
        DownloadManager second(nullptr, &db);
        second.setOptions(fast());
        second.setRequestFactory([](const std::string &u) {
            io::HttpRequest r;
            r.url = u;
            r.setHeader("X-Test", "rebuilt");
            return r;
        });
        QSignalSpy done(&second, &DownloadManager::finished);
        QVERIFY(second.resume(id));
        QVERIFY(done.wait(10000));
        QCOMPARE(readFile(dir->filePath("pkg.upkg")), data);
        const auto last = gh->requestsMatching("/dl/").last();
        QCOMPARE(last.headers.value("range"), QByteArray("bytes=400000-"));
        QCOMPARE(last.headers.value("x-test"), QByteArray("rebuilt"));
        QCOMPARE(db.download(id)->state, std::string("done"));
        QVERIFY(db.unfinishedDownloads().empty());
    }

    void cancelKeepsPartForResume()
    {
        gh->throttleBytesPerSec = 400000;
        DownloadManager dm;
        dm.setOptions(fast());
        QSignalSpy prog(&dm, &DownloadManager::progress);
        QSignalSpy failed(&dm, &DownloadManager::failed);
        const int id = dm.enqueue(request());
        QTRY_VERIFY_WITH_TIMEOUT(!prog.isEmpty() && prog.last().at(0).value<DownloadProgress>().received > 100000, 10000);
        dm.cancel(id);
        QCOMPARE(failed.size(), 1);
        QCOMPARE(failed.first().at(1).value<Error>().kind, Error::Kind::Cancelled);
        QCOMPARE(dm.state(id), DownloadManager::State::Cancelled);
        const qint64 partSize = QFileInfo(dir->filePath("pkg.upkg.part")).size();
        QVERIFY(partSize > 100000);

        gh->throttleBytesPerSec = 0;
        QSignalSpy done(&dm, &DownloadManager::finished);
        QVERIFY(dm.resume(id));
        QVERIFY(done.wait(10000));
        QCOMPARE(readFile(dir->filePath("pkg.upkg")), data);
        QVERIFY(gh->requestsMatching("/dl/").last().headers.value("range").startsWith("bytes="));
    }

    void clientSideThrottle()
    {
        data = randomBytes(300 * 1024);
        assetId = gh->addAsset("acme", "app", "v1.0.0", "small.upkg", data);
        DownloadManager dm;
        auto o = fast();
        o.maxBytesPerSec = 200 * 1024;
        dm.setOptions(o);
        QSignalSpy done(&dm, &DownloadManager::finished);
        QElapsedTimer t;
        t.start();
        dm.enqueue(request("small.upkg"));
        QVERIFY(done.wait(10000));
        QVERIFY2(t.elapsed() >= 900, qPrintable(QString("took only %1 ms").arg(t.elapsed())));
        QCOMPARE(readFile(dir->filePath("small.upkg")), data);
    }

    void concurrencyLimit()
    {
        gh->throttleBytesPerSec = 2000000;
        DownloadManager dm;
        auto o = fast();
        o.maxConcurrent = 2;
        dm.setOptions(o);
        QSignalSpy done(&dm, &DownloadManager::finished);
        const int a = dm.enqueue(request("a"));
        const int b = dm.enqueue(request("b"));
        const int c = dm.enqueue(request("c"));
        QTRY_COMPARE_WITH_TIMEOUT(dm.state(a), DownloadManager::State::Active, 5000);
        QCOMPARE(dm.state(b), DownloadManager::State::Active);
        QCOMPARE(dm.state(c), DownloadManager::State::Queued);
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 3, 15000);
    }

    void authDroppedOnRedirectToStorage()
    {
        GitHubConfig cfg;
        cfg.apiBase = gh->baseUrl().toString().toStdString();
        cfg.token = "tok";
        QNetworkAccessManager nam;
        io::QtHttpClient http(&nam);
        GitHubClient client(cfg, http);
        DownloadManager dm;
        dm.setOptions(fast());
        QSignalSpy done(&dm, &DownloadManager::finished);
        auto req = request();
        req.request = client.assetDownloadRequest(
            (gh->baseUrl().toString() + "/repos/acme/app/releases/assets/" + QString::number(assetId)).toStdString());
        dm.enqueue(req);
        QVERIFY(done.wait(10000));
        QCOMPARE(gh->requestsMatching("/repos/").first().headers.value("authorization"), QByteArray("Bearer tok"));
        QVERIFY(!gh->requestsMatching("/dl/").first().headers.contains("authorization"));
        QCOMPARE(readFile(req.destPath), data);
    }
};

QTEST_GUILESS_MAIN(TstDownload)
#include "tst_download.moc"
