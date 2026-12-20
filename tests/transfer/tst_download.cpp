#include "updraft/core/Crypto.h"
#include "updraft/github/GitHubClient.h"
#include "updraft/io/QtHttpClient.h"
#include <QNetworkAccessManager>
#include "updraft/state/StateDb.h"
#include "updraft/transfer/DownloadManager.h"
#include "../support/FakeGitHub.h"
#include "../support/TestDownloads.h"

#include <QElapsedTimer>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <QTemporaryDir>
#include "Test.h"
#include <QtCore>

using namespace updraft;
using namespace updraft::test;

class TstDownload : public QObject {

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
        r.destPath = dir->filePath(name).toStdString();
        r.expectedSize = data.size();
        r.expectedSha256 = crypto::sha256Hex(data).toStdString();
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

public:
    void init()
    {
        gh = new FakeGitHub();
        REQUIRE(gh->start());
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
        TestDownloads dm;
        dm.setOptions(fast());
        QSignalSpy done(&dm, &TestDownloads::finished);
        QSignalSpy prog(&dm, &TestDownloads::progress);
        const int id = dm.enqueue(request());
        REQUIRE(done.wait(10000));
        UPDRAFT_COMPARE(done.first().at(0).toInt(), id);
        UPDRAFT_COMPARE(readFile(dir->filePath("pkg.upkg")), data);
        REQUIRE(!QFile::exists(dir->filePath("pkg.upkg.part")));
        REQUIRE(!prog.isEmpty());
        const auto last = prog.last().at(0).value<DownloadProgress>();
        UPDRAFT_COMPARE(last.received, qint64(data.size()));
        UPDRAFT_COMPARE(last.total, qint64(data.size()));
        UPDRAFT_COMPARE(dm.state(id), DownloadManager::State::Done);
    }

    void resumesAfterDropWithRange()
    {
        gh->dropDlAfter = 300000;
        TestDownloads dm;
        dm.setOptions(fast());
        QSignalSpy done(&dm, &TestDownloads::finished);
        dm.enqueue(request());
        REQUIRE(done.wait(10000));
        UPDRAFT_COMPARE(readFile(dir->filePath("pkg.upkg")), data);
        const auto dls = gh->requestsMatching("/dl/");
        UPDRAFT_COMPARE(dls.size(), 2);
        REQUIRE(!dls[0].headers.contains("range"));
        UPDRAFT_COMPARE(dls[1].headers.value("range"), QByteArray("bytes=300000-"));
    }

    void stalledConnectionTimesOutAndResumes()
    {
        gh->stallDlAfter = 250000;
        TestDownloads dm;
        auto o = fast();
        o.transferTimeoutMs = 500;
        dm.setOptions(o);
        QSignalSpy done(&dm, &TestDownloads::finished);
        dm.enqueue(request());
        REQUIRE(done.wait(10000));
        UPDRAFT_COMPARE(readFile(dir->filePath("pkg.upkg")), data);
        const auto dls = gh->requestsMatching("/dl/");
        UPDRAFT_COMPARE(dls.size(), 2);
        UPDRAFT_COMPARE(dls[1].headers.value("range"), QByteArray("bytes=250000-"));
    }

    void restartsWhenRangeIgnored()
    {
        gh->dropDlAfter = 300000;
        gh->honorRange = false;
        TestDownloads dm;
        dm.setOptions(fast());
        QSignalSpy done(&dm, &TestDownloads::finished);
        dm.enqueue(request());
        REQUIRE(done.wait(10000));
        UPDRAFT_COMPARE(readFile(dir->filePath("pkg.upkg")), data);
    }

    void corruptedOnceThenRetried()
    {
        gh->corruptDlAt = "5000";
        TestDownloads dm;
        dm.setOptions(fast());
        QSignalSpy done(&dm, &TestDownloads::finished);
        dm.enqueue(request());
        REQUIRE(done.wait(10000));
        UPDRAFT_COMPARE(readFile(dir->filePath("pkg.upkg")), data);
        UPDRAFT_COMPARE(gh->requestsMatching("/dl/").size(), 2);
    }

    void wrongHashFailsAndLeavesNothing()
    {
        TestDownloads dm;
        auto o = fast();
        o.maxAttempts = 2;
        dm.setOptions(o);
        QSignalSpy failed(&dm, &TestDownloads::failed);
        auto req = request();
        req.expectedSha256 = std::string(64, '0');
        dm.enqueue(req);
        REQUIRE(failed.wait(10000));
        UPDRAFT_COMPARE(failed.first().at(1).value<Error>().kind, Error::Kind::HashMismatch);
        REQUIRE(!QFile::exists(QString::fromStdString(req.destPath)));
        REQUIRE(!QFile::exists(QString::fromStdString(req.destPath + ".part")));
        UPDRAFT_COMPARE(gh->requestsMatching("/dl/").size(), 2);
    }

    void sizeMismatch()
    {
        TestDownloads dm;
        dm.setOptions(fast());
        QSignalSpy failed(&dm, &TestDownloads::failed);
        auto req = request();
        req.expectedSize = 10;
        dm.enqueue(req);
        REQUIRE(failed.wait(10000));
        UPDRAFT_COMPARE(failed.first().at(1).value<Error>().kind, Error::Kind::SizeMismatch);
    }

    void notFoundIsNotRetried()
    {
        TestDownloads dm;
        dm.setOptions(fast());
        QSignalSpy failed(&dm, &TestDownloads::failed);
        auto req = request();
        req.request.url = (gh->baseUrl().toString() + "/dl/999999").toStdString();
        dm.enqueue(req);
        REQUIRE(failed.wait(10000));
        UPDRAFT_COMPARE(failed.first().at(1).value<Error>().kind, Error::Kind::NotFound);
        UPDRAFT_COMPARE(gh->requests().size(), 1);
    }

    void serverErrorsAreRetried()
    {
        gh->failNext = 2;
        TestDownloads dm;
        dm.setOptions(fast());
        QSignalSpy done(&dm, &TestDownloads::finished);
        dm.enqueue(request());
        REQUIRE(done.wait(10000));
        UPDRAFT_COMPARE(gh->requests().size(), 3);
    }

    void givesUpAfterMaxAttempts()
    {
        gh->failNext = 100;
        TestDownloads dm;
        auto o = fast();
        o.maxAttempts = 3;
        dm.setOptions(o);
        QSignalSpy failed(&dm, &TestDownloads::failed);
        dm.enqueue(request());
        REQUIRE(failed.wait(10000));
        UPDRAFT_COMPARE(gh->requests().size(), 3);
    }

    void resumesAcrossRestartFromStateDb()
    {
        StateDb db;
        REQUIRE(db.open(dir->filePath("state.db").toStdString()));
        gh->dropDlAfter = 400000;
        int id = 0;
        {
            TestDownloads first(&db);
            auto o = fast();
            o.maxAttempts = 1;
            first.setOptions(o);
            QSignalSpy failed(&first, &TestDownloads::failed);
            id = first.enqueue(request());
            REQUIRE(failed.wait(10000));
        }
        const auto rec = db.download(id);
        REQUIRE(rec);
        UPDRAFT_COMPARE(rec->state, std::string("failed"));
        UPDRAFT_COMPARE(rec->received, std::int64_t(400000));
        UPDRAFT_COMPARE(db.unfinishedDownloads().size(), std::size_t(1));

        // "Daemon restarted": new manager, same db, factory re-attaches headers.
        TestDownloads second(&db);
        second.setOptions(fast());
        second.setRequestFactory([](const std::string &u) {
            io::HttpRequest r;
            r.url = u;
            r.setHeader("X-Test", "rebuilt");
            return r;
        });
        QSignalSpy done(&second, &TestDownloads::finished);
        REQUIRE(second.resume(id));
        REQUIRE(done.wait(10000));
        UPDRAFT_COMPARE(readFile(dir->filePath("pkg.upkg")), data);
        const auto last = gh->requestsMatching("/dl/").last();
        UPDRAFT_COMPARE(last.headers.value("range"), QByteArray("bytes=400000-"));
        UPDRAFT_COMPARE(last.headers.value("x-test"), QByteArray("rebuilt"));
        UPDRAFT_COMPARE(db.download(id)->state, std::string("done"));
        REQUIRE(db.unfinishedDownloads().empty());
    }

    void cancelKeepsPartForResume()
    {
        gh->throttleBytesPerSec = 400000;
        TestDownloads dm;
        dm.setOptions(fast());
        QSignalSpy prog(&dm, &TestDownloads::progress);
        QSignalSpy failed(&dm, &TestDownloads::failed);
        const int id = dm.enqueue(request());
        UPDRAFT_TRY(!prog.isEmpty() && prog.last().at(0).value<DownloadProgress>().received > 100000, 10000);
        dm.cancel(id);
        UPDRAFT_COMPARE(failed.size(), 1);
        UPDRAFT_COMPARE(failed.first().at(1).value<Error>().kind, Error::Kind::Cancelled);
        UPDRAFT_COMPARE(dm.state(id), DownloadManager::State::Cancelled);
        const qint64 partSize = QFileInfo(dir->filePath("pkg.upkg.part")).size();
        REQUIRE(partSize > 100000);

        gh->throttleBytesPerSec = 0;
        QSignalSpy done(&dm, &TestDownloads::finished);
        REQUIRE(dm.resume(id));
        REQUIRE(done.wait(10000));
        UPDRAFT_COMPARE(readFile(dir->filePath("pkg.upkg")), data);
        REQUIRE(gh->requestsMatching("/dl/").last().headers.value("range").startsWith("bytes="));
    }

    void clientSideThrottle()
    {
        data = randomBytes(300 * 1024);
        assetId = gh->addAsset("acme", "app", "v1.0.0", "small.upkg", data);
        TestDownloads dm;
        auto o = fast();
        o.maxBytesPerSec = 200 * 1024;
        dm.setOptions(o);
        QSignalSpy done(&dm, &TestDownloads::finished);
        QElapsedTimer t;
        t.start();
        dm.enqueue(request("small.upkg"));
        REQUIRE(done.wait(10000));
        REQUIRE_MESSAGE(t.elapsed() >= 900, qPrintable(QString("took only %1 ms").arg(t.elapsed())));
        UPDRAFT_COMPARE(readFile(dir->filePath("small.upkg")), data);
    }

    void concurrencyLimit()
    {
        gh->throttleBytesPerSec = 2000000;
        TestDownloads dm;
        auto o = fast();
        o.maxConcurrent = 2;
        dm.setOptions(o);
        QSignalSpy done(&dm, &TestDownloads::finished);
        const int a = dm.enqueue(request("a"));
        const int b = dm.enqueue(request("b"));
        const int c = dm.enqueue(request("c"));
        UPDRAFT_TRY_COMPARE(dm.state(a), DownloadManager::State::Active, 5000);
        UPDRAFT_COMPARE(dm.state(b), DownloadManager::State::Active);
        UPDRAFT_COMPARE(dm.state(c), DownloadManager::State::Queued);
        UPDRAFT_TRY_COMPARE(done.size(), 3, 15000);
    }

    // The manager goes away with a pump posted and, later, with a retry timer armed: nothing runs afterwards.
    void destroyedWithWorkPendingRunsNothingLater()
    {
        {
            auto dm = std::make_unique<TestDownloads>();
            dm->enqueue(request("gone-early"));
        }
        gh->failNext = 100;
        {
            auto dm = std::make_unique<TestDownloads>();
            auto o = fast();
            o.baseRetryDelayMs = 200;
            o.maxRetryDelayMs = 200;
            dm->setOptions(o);
            const int id = dm->enqueue(request("gone-waiting"));
            UPDRAFT_TRY_COMPARE(dm->state(id), DownloadManager::State::Waiting, 5000);
        }
        const auto before = gh->requests().size();
        ::updraft::test::Wait::wait(400);
        UPDRAFT_COMPARE(gh->requests().size(), before);
        REQUIRE(!QFile::exists(dir->filePath("gone-early")));
    }

    void authDroppedOnRedirectToStorage()
    {
        GitHubConfig cfg;
        cfg.apiBase = gh->baseUrl().toString().toStdString();
        cfg.token = "tok";
        QNetworkAccessManager nam;
        io::QtHttpClient http(&nam);
        GitHubClient client(cfg, http);
        TestDownloads dm;
        dm.setOptions(fast());
        QSignalSpy done(&dm, &TestDownloads::finished);
        auto req = request();
        req.request = client.assetDownloadRequest(
            (gh->baseUrl().toString() + "/repos/acme/app/releases/assets/" + QString::number(assetId)).toStdString());
        dm.enqueue(req);
        REQUIRE(done.wait(10000));
        UPDRAFT_COMPARE(gh->requestsMatching("/repos/").first().headers.value("authorization"), QByteArray("Bearer tok"));
        REQUIRE(!gh->requestsMatching("/dl/").first().headers.contains("authorization"));
        UPDRAFT_COMPARE(readFile(QString::fromStdString(req.destPath)), data);
    }
};

UPDRAFT_CASE(TstDownload, simpleDownload)
UPDRAFT_CASE(TstDownload, resumesAfterDropWithRange)
UPDRAFT_CASE(TstDownload, stalledConnectionTimesOutAndResumes)
UPDRAFT_CASE(TstDownload, restartsWhenRangeIgnored)
UPDRAFT_CASE(TstDownload, corruptedOnceThenRetried)
UPDRAFT_CASE(TstDownload, wrongHashFailsAndLeavesNothing)
UPDRAFT_CASE(TstDownload, sizeMismatch)
UPDRAFT_CASE(TstDownload, notFoundIsNotRetried)
UPDRAFT_CASE(TstDownload, serverErrorsAreRetried)
UPDRAFT_CASE(TstDownload, givesUpAfterMaxAttempts)
UPDRAFT_CASE(TstDownload, resumesAcrossRestartFromStateDb)
UPDRAFT_CASE(TstDownload, cancelKeepsPartForResume)
UPDRAFT_CASE(TstDownload, clientSideThrottle)
UPDRAFT_CASE(TstDownload, concurrencyLimit)
UPDRAFT_CASE(TstDownload, destroyedWithWorkPendingRunsNothingLater)
UPDRAFT_CASE(TstDownload, authDroppedOnRedirectToStorage)
