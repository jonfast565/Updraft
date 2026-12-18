#include "updraft/github/GitHubClient.h"
#include "../support/FakeGitHub.h"
#include "../support/TestUtil.h"

#include "updraft/core/Redirect.h"

#include <QtTest>

using namespace updraft;
using namespace updraft::test;
using RelList = Result<QList<Release>>;

class TstGitHub : public QObject {
    Q_OBJECT

    FakeGitHub *gh = nullptr;
    GitHubClient *client = nullptr;
    const RepoRef repo{"acme", "app"};

    GitHubConfig cfg(const QString &token = "secret-token")
    {
        GitHubConfig c;
        c.apiBase = gh->baseUrl();
        c.token = token;
        c.timeoutMs = 5000;
        return c;
    }

    std::optional<RelList> list(int maxPages = 3)
    {
        return await<RelList>([&](auto cb) { client->listReleases(repo, cb, maxPages); });
    }

private slots:
    void init()
    {
        gh = new FakeGitHub(this);
        QVERIFY(gh->start());
        client = new GitHubClient(cfg(), nullptr, this);
    }
    void cleanup()
    {
        delete client;
        delete gh;
    }

    void listsReleasesNewestFirst()
    {
        gh->addAsset("acme", "app", "v1.0.0", "manifest.json", "{}");
        gh->addAsset("acme", "app", "v1.1.0", "manifest.json", "{}");
        gh->addRelease("acme", "app", "v1.2.0-beta.1", true);
        gh->addRelease("other", "repo", "v9.0.0");
        auto r = list();
        QVERIFY(r && r->ok());
        QCOMPARE((*r)->size(), 3);
        QCOMPARE((*r)->at(0).tag, QStringLiteral("v1.2.0-beta.1"));
        QVERIFY((*r)->at(0).prerelease);
        QCOMPARE((*r)->at(1).assets.size(), 1);
        QCOMPARE((*r)->at(1).assets[0].name, QStringLiteral("manifest.json"));
        QVERIFY((*r)->at(1).asset("manifest.json"));
        QCOMPARE(gh->requests.first().headers.value("authorization"), QByteArray("Bearer secret-token"));
        QCOMPARE(gh->requests.first().headers.value("x-github-api-version"), QByteArray("2022-11-28"));
    }

    void followsPagination()
    {
        gh->pageSize = 2;
        for (int i = 0; i < 5; ++i)
            gh->addRelease("acme", "app", QStringLiteral("v1.%1.0").arg(i));
        auto r = list();
        QVERIFY(r && r->ok());
        QCOMPARE((*r)->size(), 5);
        QCOMPARE(gh->requests.size(), 3);

        auto limited = list(2);
        QVERIFY(limited && limited->ok());
        QCOMPARE((*limited)->size(), 4);
    }

    void etagRevalidation()
    {
        gh->addRelease("acme", "app", "v1.0.0");
        QVERIFY(list()->ok());
        const int remaining = gh->rateLimitRemaining;
        auto again = list();
        QVERIFY(again && again->ok());
        QCOMPARE((*again)->size(), 1);
        QVERIFY(!gh->requests.last().headers.value("if-none-match").isEmpty());
        QCOMPARE(gh->rateLimitRemaining, remaining); // 304 is free
    }

    void releaseByTagAndLatest()
    {
        gh->addRelease("acme", "app", "v1.0.0");
        gh->addRelease("acme", "app", "v2.0.0-rc.1", true);
        auto t = await<Result<Release>>([&](auto cb) { client->releaseByTag(repo, "v2.0.0-rc.1", cb); });
        QVERIFY(t && t->ok());
        QCOMPARE((*t)->tag, QStringLiteral("v2.0.0-rc.1"));
        auto latest = await<Result<Release>>([&](auto cb) { client->latestRelease(repo, cb); });
        QVERIFY(latest && latest->ok());
        QCOMPARE((*latest)->tag, QStringLiteral("v1.0.0"));
        auto missing = await<Result<Release>>([&](auto cb) { client->releaseByTag(repo, "v404", cb); });
        QVERIFY(missing && !missing->ok());
        QCOMPARE(missing->error().kind, Error::Kind::NotFound);
    }

    void fetchAssetStripsAuthOnCrossOriginRedirect()
    {
        gh->addAsset("acme", "app", "v1.0.0", "manifest.json", "{\"hello\":1}");
        auto rels = list();
        const ReleaseAsset asset = (*rels)->at(0).assets[0];
        auto body = await<Result<QByteArray>>([&](auto cb) { client->fetchAsset(asset, cb); });
        QVERIFY(body && body->ok());
        QCOMPARE(**body, QByteArray("{\"hello\":1}"));

        const auto api = gh->requestsMatching("/repos/acme/app/releases/assets/");
        const auto dl = gh->requestsMatching("/dl/");
        QCOMPARE(api.size(), 1);
        QCOMPARE(dl.size(), 1);
        QCOMPARE(api[0].headers.value("authorization"), QByteArray("Bearer secret-token"));
        QVERIFY2(!dl[0].headers.contains("authorization"), "token leaked to storage host");
    }

    // httpGet's redirect policy: https -> http is refused, a loop stops after 5 hops, and the size cap also holds
    // when the server sends no Content-Length.
    void redirectPolicyAndUnframedSizeCap()
    {
        auto fetch = [&](const QString &path, qint64 cap = 4096) {
            ReleaseAsset a;
            a.apiUrl = QUrl(gh->baseUrl().toString() + path);
            return await<Result<QByteArray>>([&](auto cb) { client->fetchAsset(a, cb, cap); });
        };
        gh->rawResponses["/loop"] = "HTTP/1.1 302 Found\r\nLocation: /loop\r\nContent-Length: 0\r\n\r\n";
        gh->rawResponses["/ftp"] = "HTTP/1.1 302 Found\r\nLocation: ftp://127.0.0.1/x\r\nContent-Length: 0\r\n\r\n";
        gh->rawResponses["/unframed"] = "HTTP/1.1 200 OK\r\nConnection: close\r\n\r\n" + QByteArray(100000, 'x');

        auto loop = fetch("/loop");
        QVERIFY(loop && !loop->ok());
        QVERIFY2(loop->error().message.contains("too many redirects"), qPrintable(loop->error().message));
        QCOMPARE(gh->requestsMatching("/loop").size(), 6);   // the first request and 5 hops

        auto ftp = fetch("/ftp");
        QVERIFY(ftp && !ftp->ok());
        QVERIFY2(ftp->error().message.contains("refusing redirect"), qPrintable(ftp->error().message));

        auto big = fetch("/unframed", 1000);
        QVERIFY(big && !big->ok());
        QCOMPARE(big->error().kind, Error::Kind::TooLarge);

        // the fake is http, so the downgrade case is checked on the policy itself
        const auto d = net::checkRedirect(QUrl("https://api.example"), QUrl("https://api.example/a"), "http://api.example/b");
        QVERIFY(!d.allowed);
        QVERIFY(d.reason.contains("downgrade"));
    }

    void fetchAssetSizeCap()
    {
        gh->addAsset("acme", "app", "v1.0.0", "big.bin", QByteArray(100000, 'x'));
        auto rels = list();
        auto body = await<Result<QByteArray>>([&](auto cb) { client->fetchAsset((*rels)->at(0).assets[0], cb, 1000); });
        QVERIFY(body && !body->ok());
        QCOMPARE(body->error().kind, Error::Kind::TooLarge);
    }

    void fetchAssetRejectsForeignHost()
    {
        ReleaseAsset a;
        a.apiUrl = QUrl("https://evil.example/asset");
        auto body = await<Result<QByteArray>>([&](auto cb) { client->fetchAsset(a, cb); });
        QVERIFY(body && !body->ok());
        QCOMPARE(gh->requests.size(), 0);
    }

    void assetRequestNeverCarriesTokenToForeignHost()
    {
        const auto foreign = client->assetDownloadRequest(QUrl("https://evil.example/repos/o/r/releases/assets/1"));
        QVERIFY(!foreign.hasRawHeader("Authorization") || foreign.rawHeader("Authorization").isEmpty());
        const auto own = client->assetDownloadRequest(QUrl(gh->baseUrl().toString() + "/repos/o/r/releases/assets/1"));
        QCOMPARE(own.rawHeader("Authorization"), QByteArray("Bearer secret-token"));
    }

    void paginationSurvives304WithoutLink()
    {
        gh->pageSize = 2;
        for (int i = 0; i < 5; ++i)
            gh->addRelease("acme", "app", QStringLiteral("v1.%1.0").arg(i));
        QCOMPARE((*list())->size(), 5);
        const auto before = gh->requests.size();
        auto again = list(); // every page revalidates -> 304, and the fake omits Link on 304
        QVERIFY(again && again->ok());
        QCOMPARE((*again)->size(), 5);
        QCOMPARE(gh->requests.size() - before, 3);
    }

    void fetchFileWithEtag()
    {
        gh->setFile("acme", "policy", "channels.json", R"({"serial":1})");
        const RepoRef policy{"acme", "policy"};
        auto f = await<Result<FetchedFile>>([&](auto cb) { client->fetchFile(policy, "channels.json", "main", {}, cb); });
        QVERIFY(f && f->ok());
        QCOMPARE((*f)->bytes, QByteArray(R"({"serial":1})"));
        QVERIFY(!(*f)->etag.isEmpty());
        QCOMPARE(gh->requests.last().headers.value("accept"), QByteArray("application/vnd.github.raw"));
        QVERIFY(gh->requests.last().target.endsWith("?ref=main"));

        const QByteArray etag = (*f)->etag;
        auto again = await<Result<FetchedFile>>([&](auto cb) { client->fetchFile(policy, "channels.json", "main", etag, cb); });
        QVERIFY(again && again->ok());
        QVERIFY((*again)->notModified);

        gh->setFile("acme", "policy", "channels.json", R"({"serial":2})");
        auto changed = await<Result<FetchedFile>>([&](auto cb) { client->fetchFile(policy, "channels.json", "main", etag, cb); });
        QVERIFY(!(*changed)->notModified);
        QCOMPARE((*changed)->bytes, QByteArray(R"({"serial":2})"));
    }

    void rateLimited()
    {
        gh->addRelease("acme", "app", "v1.0.0");
        gh->rateLimitRemaining = 0;
        auto r = list();
        QVERIFY(r && !r->ok());
        QCOMPARE(r->error().kind, Error::Kind::RateLimited);
        QVERIFY(r->error().retryAfter > QDateTime::currentDateTimeUtc());
        QCOMPARE(client->rateLimit().remaining, 0);

        const auto before = gh->requests.size();
        auto again = list();
        QVERIFY(again && !again->ok());
        QCOMPARE(again->error().kind, Error::Kind::RateLimited);
        QCOMPARE(gh->requests.size(), before); // short-circuited locally
    }

    void serverError()
    {
        gh->failNext = 1;
        auto r = list();
        QVERIFY(r && !r->ok());
        QCOMPARE(r->error().kind, Error::Kind::Http);
        QCOMPARE(r->error().httpStatus, 500);
    }

    void unreachable()
    {
        GitHubConfig c = cfg();
        c.apiBase = QUrl("http://127.0.0.1:1");
        GitHubClient dead(c);
        auto r = await<RelList>([&](auto cb) { dead.listReleases(repo, cb); });
        QVERIFY(r && !r->ok());
        QCOMPARE(r->error().kind, Error::Kind::Network);
    }
};

QTEST_GUILESS_MAIN(TstGitHub)
#include "tst_github.moc"
