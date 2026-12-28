#include "support/ElapsedTimer.h"
#include "support/FakeGitHub.h"
#include "support/File.h"
#include "support/FileInfo.h"
#include "support/MapOps.h"
#include "support/Random.h"
#include "support/Spy.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TestDownloads.h"
#include "support/TestLoop.h"
#include "support/Url.h"
#include "support/Wait.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Error.h"
#include "updraft/base/Text.h"
#include "updraft/github/GitHubClient.h"
#include "updraft/github/GitHubConfig.h"
#include "updraft/io_curl/CurlHttpClient.h"
#include "updraft/state/StateDb.h"
#include "updraft/transfer/DownloadManager.h"
#include "updraft/transfer/DownloadProgress.h"
#include "updraft/transfer/DownloadRequest.h"

#include <array>
#include <cstdint>
#include <iterator>
#include <regex>
#include <string>

using namespace updraft;
using namespace updraft::test;

class TstDownload
{
    FakeGitHub* gh = nullptr;
    ::updraft::test::TempDir* dir = nullptr;
    std::string data;
    std::int64_t assetId = 0;

    std::string randomBytes(int n)
    {
        std::string text(n, '\0');
        ::updraft::test::Random rng(42);

        rng.fillRange(reinterpret_cast<std::uint32_t*>(text.data()), n / 4);
        return text;
    }

    ::updraft::test::Url dlUrl() const
    {
        return ::updraft::test::Url(gh->altBaseUrl().toString() + "/dl/" + std::to_string(assetId));
    }

    DownloadRequest request(const std::string& name = "pkg.upkg")
    {
        DownloadRequest downloadRequest;
        downloadRequest.request.url = dlUrl().toString();
        downloadRequest.destPath = dir->filePath(name);
        downloadRequest.expectedSize = std::ssize(data);
        downloadRequest.expectedSha256 = ::updraft::base::Crypto::sha256Hex(data);

        return downloadRequest;
    }

    static DownloadManager::Options fast()
    {
        DownloadManager::Options options;
        options.baseRetryDelayMs = 10;
        options.maxRetryDelayMs = 50;
        options.progressIntervalMs = 0;

        return options;
    }

    std::string readFile(const std::string& p)
    {
        ::updraft::test::File f(p);

        return f.open(::updraft::test::File::ReadOnly) ? f.readAll() : std::string();
    }

public:
    void init()
    {
        gh = new FakeGitHub();
        REQUIRE(gh->start());
        dir = new ::updraft::test::TempDir;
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

        ::updraft::test::Spy done(&dm, &TestDownloads::finished);
        ::updraft::test::Spy prog(&dm, &TestDownloads::progress);
        const int id = dm.enqueue(request());

        REQUIRE(done.wait(10000));
        UPDRAFT_COMPARE(done.front().at(0).toInt(), id);
        UPDRAFT_COMPARE(readFile(dir->filePath("pkg.upkg")), data);
        REQUIRE(!::updraft::test::File::exists(dir->filePath("pkg.upkg.part")));
        REQUIRE(!prog.empty());

        const auto last = prog.back().at(0).value<DownloadProgress>();

        UPDRAFT_COMPARE(last.received, std::int64_t(data.size()));
        UPDRAFT_COMPARE(last.total, std::int64_t(data.size()));
        UPDRAFT_COMPARE(dm.state(id), DownloadManager::State::Done);
    }

    void resumesAfterDropWithRange()
    {
        gh->dropDlAfter = 300000;

        TestDownloads dm;

        dm.setOptions(fast());

        ::updraft::test::Spy done(&dm, &TestDownloads::finished);

        dm.enqueue(request());
        REQUIRE(done.wait(10000));
        UPDRAFT_COMPARE(readFile(dir->filePath("pkg.upkg")), data);

        const auto dls = gh->requestsMatching("/dl/");

        UPDRAFT_COMPARE(dls.size(), 2);
        REQUIRE(!dls[0].headers.contains("range"));
        UPDRAFT_COMPARE(::updraft::test::MapOps::value(dls[1].headers, "range"), std::string("bytes=300000-"));
    }

    void stalledConnectionTimesOutAndResumes()
    {
        gh->stallDlAfter = 250000;

        TestDownloads dm;
        auto result = fast();
        result.transferTimeoutMs = 500;

        dm.setOptions(result);

        ::updraft::test::Spy done(&dm, &TestDownloads::finished);

        dm.enqueue(request());
        REQUIRE(done.wait(10000));
        UPDRAFT_COMPARE(readFile(dir->filePath("pkg.upkg")), data);

        const auto dls = gh->requestsMatching("/dl/");

        UPDRAFT_COMPARE(dls.size(), 2);
        UPDRAFT_COMPARE(::updraft::test::MapOps::value(dls[1].headers, "range"), std::string("bytes=250000-"));
    }

    void restartsWhenRangeIgnored()
    {
        gh->dropDlAfter = 300000;
        gh->honorRange = false;

        TestDownloads dm;

        dm.setOptions(fast());

        ::updraft::test::Spy done(&dm, &TestDownloads::finished);

        dm.enqueue(request());
        REQUIRE(done.wait(10000));
        UPDRAFT_COMPARE(readFile(dir->filePath("pkg.upkg")), data);
    }

    void corruptedOnceThenRetried()
    {
        gh->corruptDlAt = "5000";

        TestDownloads dm;

        dm.setOptions(fast());

        ::updraft::test::Spy done(&dm, &TestDownloads::finished);

        dm.enqueue(request());
        REQUIRE(done.wait(10000));
        UPDRAFT_COMPARE(readFile(dir->filePath("pkg.upkg")), data);
        UPDRAFT_COMPARE(gh->requestsMatching("/dl/").size(), 2);
    }

    void wrongHashFailsAndLeavesNothing()
    {
        TestDownloads dm;
        auto result = fast();
        result.maxAttempts = 2;

        dm.setOptions(result);

        ::updraft::test::Spy failed(&dm, &TestDownloads::failed);
        auto req = request();
        req.expectedSha256 = std::string(64, '0');

        dm.enqueue(req);
        REQUIRE(failed.wait(10000));
        UPDRAFT_COMPARE(failed.front().at(1).value<::updraft::base::Error>().kind,
                        ::updraft::base::Error::Kind::HashMismatch);
        REQUIRE(!::updraft::test::File::exists(req.destPath));
        REQUIRE(!::updraft::test::File::exists(req.destPath + ".part"));
        UPDRAFT_COMPARE(gh->requestsMatching("/dl/").size(), 2);
    }

    void sizeMismatch()
    {
        TestDownloads dm;

        dm.setOptions(fast());

        ::updraft::test::Spy failed(&dm, &TestDownloads::failed);
        auto req = request();
        req.expectedSize = 10;

        dm.enqueue(req);
        REQUIRE(failed.wait(10000));
        UPDRAFT_COMPARE(failed.front().at(1).value<::updraft::base::Error>().kind,
                        ::updraft::base::Error::Kind::SizeMismatch);
    }

    void notFoundIsNotRetried()
    {
        TestDownloads dm;

        dm.setOptions(fast());

        ::updraft::test::Spy failed(&dm, &TestDownloads::failed);
        auto req = request();
        req.request.url = (gh->baseUrl().toString() + "/dl/999999");

        dm.enqueue(req);
        REQUIRE(failed.wait(10000));
        UPDRAFT_COMPARE(failed.front().at(1).value<::updraft::base::Error>().kind,
                        ::updraft::base::Error::Kind::NotFound);
        UPDRAFT_COMPARE(gh->requests().size(), 1);
    }

    void serverErrorsAreRetried()
    {
        gh->failNext = 2;

        TestDownloads dm;

        dm.setOptions(fast());

        ::updraft::test::Spy done(&dm, &TestDownloads::finished);

        dm.enqueue(request());
        REQUIRE(done.wait(10000));
        UPDRAFT_COMPARE(gh->requests().size(), 3);
    }

    void givesUpAfterMaxAttempts()
    {
        gh->failNext = 100;

        TestDownloads dm;
        auto result = fast();
        result.maxAttempts = 3;

        dm.setOptions(result);

        ::updraft::test::Spy failed(&dm, &TestDownloads::failed);

        dm.enqueue(request());
        REQUIRE(failed.wait(10000));
        UPDRAFT_COMPARE(gh->requests().size(), 3);
    }

    void resumesAcrossRestartFromStateDb()
    {
        StateDb db;

        REQUIRE(db.open(dir->filePath("state.db")));
        gh->dropDlAfter = 400000;

        int id = 0;

        {
            TestDownloads first(&db);
            auto result = fast();
            result.maxAttempts = 1;

            first.setOptions(result);

            ::updraft::test::Spy failed(&first, &TestDownloads::failed);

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

        const auto requestFactory = [](const std::string& u)
        {
            io::HttpRequest request;
            request.url = u;

            request.setHeader("X-Test", "rebuilt");
            return request;
        };

        second.setRequestFactory(requestFactory);

        ::updraft::test::Spy done(&second, &TestDownloads::finished);

        REQUIRE(second.resume(id));
        REQUIRE(done.wait(10000));
        UPDRAFT_COMPARE(readFile(dir->filePath("pkg.upkg")), data);

        const auto last = gh->requestsMatching("/dl/").back();

        UPDRAFT_COMPARE(::updraft::test::MapOps::value(last.headers, "range"), std::string("bytes=400000-"));
        UPDRAFT_COMPARE(::updraft::test::MapOps::value(last.headers, "x-test"), std::string("rebuilt"));
        UPDRAFT_COMPARE(db.download(id)->state, std::string("done"));
        REQUIRE(db.unfinishedDownloads().empty());
    }

    void cancelKeepsPartForResume()
    {
        gh->throttleBytesPerSec = 400000;

        TestDownloads dm;

        dm.setOptions(fast());

        ::updraft::test::Spy prog(&dm, &TestDownloads::progress);
        ::updraft::test::Spy failed(&dm, &TestDownloads::failed);
        const int id = dm.enqueue(request());

        UPDRAFT_TRY(!prog.empty() && prog.back().at(0).value<DownloadProgress>().received > 100000, 10000);
        dm.cancel(id);
        UPDRAFT_COMPARE(failed.size(), 1);
        UPDRAFT_COMPARE(failed.front().at(1).value<::updraft::base::Error>().kind,
                        ::updraft::base::Error::Kind::Cancelled);
        UPDRAFT_COMPARE(dm.state(id), DownloadManager::State::Cancelled);

        const std::int64_t partSize = ::updraft::test::FileInfo(dir->filePath("pkg.upkg.part")).size();

        REQUIRE(partSize > 100000);

        gh->throttleBytesPerSec = 0;

        ::updraft::test::Spy done(&dm, &TestDownloads::finished);

        REQUIRE(dm.resume(id));
        REQUIRE(done.wait(10000));
        UPDRAFT_COMPARE(readFile(dir->filePath("pkg.upkg")), data);
        REQUIRE(
            ::updraft::test::MapOps::value(gh->requestsMatching("/dl/").back().headers, "range").starts_with("bytes="));
    }

    void clientSideThrottle()
    {
        data = randomBytes(300 * 1024);
        assetId = gh->addAsset("acme", "app", "v1.0.0", "small.upkg", data);

        TestDownloads dm;
        auto result = fast();
        result.maxBytesPerSec = 200 * 1024;

        dm.setOptions(result);

        ::updraft::test::Spy done(&dm, &TestDownloads::finished);
        ::updraft::test::ElapsedTimer t;

        t.start();
        dm.enqueue(request("small.upkg"));
        REQUIRE(done.wait(10000));
        REQUIRE_MESSAGE(
            t.elapsed() >= 900,
            (::updraft::base::Text::qtArg(std::string("took only %1 ms"), std::to_string(t.elapsed()))).c_str());
        UPDRAFT_COMPARE(readFile(dir->filePath("small.upkg")), data);
    }

    void concurrencyLimit()
    {
        gh->throttleBytesPerSec = 2000000;

        TestDownloads dm;
        auto result = fast();
        result.maxConcurrent = 2;

        dm.setOptions(result);

        ::updraft::test::Spy done(&dm, &TestDownloads::finished);
        const int enqueue = dm.enqueue(request("a"));
        const int otherEnqueue = dm.enqueue(request("b"));
        const int c = dm.enqueue(request("c"));

        UPDRAFT_TRY_COMPARE(dm.state(enqueue), DownloadManager::State::Active, 5000);
        UPDRAFT_COMPARE(dm.state(otherEnqueue), DownloadManager::State::Active);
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
            auto result = fast();
            result.baseRetryDelayMs = 200;
            result.maxRetryDelayMs = 200;

            dm->setOptions(result);

            const int id = dm->enqueue(request("gone-waiting"));

            UPDRAFT_TRY_COMPARE(dm->state(id), DownloadManager::State::Waiting, 5000);
        }

        const auto before = gh->requests().size();

        ::updraft::test::Wait::wait(400);
        UPDRAFT_COMPARE(gh->requests().size(), before);
        REQUIRE(!::updraft::test::File::exists(dir->filePath("gone-early")));
    }

    void authDroppedOnRedirectToStorage()
    {
        GitHubConfig cfg;
        cfg.apiBase = gh->baseUrl().toString();
        cfg.token = "tok";
        io::CurlHttpClient http(::updraft::test::TestLoop::loop());
        GitHubClient client(cfg, http);
        TestDownloads dm;

        dm.setOptions(fast());

        ::updraft::test::Spy done(&dm, &TestDownloads::finished);
        auto req = request();
        req.request = client.assetDownloadRequest(
            (gh->baseUrl().toString() + "/repos/acme/app/releases/assets/" + std::to_string(assetId)));

        dm.enqueue(req);
        REQUIRE(done.wait(10000));
        UPDRAFT_COMPARE(
            ::updraft::test::MapOps::value(gh->requestsMatching("/repos/").front().headers, "authorization"),
            std::string("Bearer tok"));
        REQUIRE(!gh->requestsMatching("/dl/").front().headers.contains("authorization"));
        UPDRAFT_COMPARE(readFile(req.destPath), data);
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
