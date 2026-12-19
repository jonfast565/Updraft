#include "updraft/github/GitHubClient.h"
#include "../support/FakeGitHub.h"
#include "../support/TestUtil.h"

#include "updraft/base/Redirect.h"
#include "updraft/base/Url.h"
#include "updraft/io/QtHttpClient.h"

#include <QNetworkAccessManager>
#include <QtTest>

using namespace updraft;
using namespace updraft::test;
using Kind = base::Error::Kind;
using RelResult = base::Result<Release>;
using Bytes = base::Result<std::string>;

class TstGitHub : public QObject {
    Q_OBJECT

    FakeGitHub *gh = nullptr;
    QNetworkAccessManager nam;
    io::QtHttpClient http{&nam};
    std::unique_ptr<GitHubClient> client;
    const RepoRef repo{"acme", "app"};

    GitHubConfig cfg(const std::string &token = "secret-token")
    {
        GitHubConfig c;
        c.apiBase = gh->baseUrl().toString().toStdString();
        c.token = token;
        c.timeoutMs = 5000;
        return c;
    }

    std::optional<RelResult> byTag(const std::string &tag, GitHubClient *c = nullptr)
    {
        return await<RelResult>([&](auto cb) { (c ? c : client.get())->releaseByTag(repo, tag, cb); });
    }

    std::optional<Bytes> asset(const ReleaseAsset &a, std::int64_t cap = 4 * 1024 * 1024)
    {
        return await<Bytes>([&](auto cb) { client->fetchAsset(a, cb, cap); });
    }

private slots:
    void init()
    {
        gh = new FakeGitHub(this);
        QVERIFY(gh->start());
        client = std::make_unique<GitHubClient>(cfg(), http);
    }
    void cleanup()
    {
        client.reset();
        delete gh;
    }

    void releaseByTag()
    {
        gh->addAsset("acme", "app", "v1.0.0", "manifest.json", "{}");
        gh->addRelease("acme", "app", "v2.0.0-rc.1", true);
        auto t = byTag("v2.0.0-rc.1");
        QVERIFY(t && t->ok());
        QCOMPARE((*t)->tag, std::string("v2.0.0-rc.1"));
        QVERIFY((*t)->prerelease);
        auto one = byTag("v1.0.0");
        QVERIFY(one && one->ok());
        QCOMPARE((*one)->assets.size(), std::size_t(1));
        QVERIFY((*one)->asset("manifest.json"));
        QCOMPARE(gh->requests.first().headers.value("authorization"), QByteArray("Bearer secret-token"));
        QCOMPARE(gh->requests.first().headers.value("x-github-api-version"), QByteArray("2022-11-28"));
        auto missing = byTag("v404");
        QVERIFY(missing && !missing->ok());
        QCOMPARE(missing->error().kind, Kind::NotFound);
    }

    void tagsAreEncodedIntoOnePathSegment()
    {
        auto r = byTag("a/../b c");
        QVERIFY(r && !r->ok());
        QVERIFY2(gh->requests.last().target.contains("/releases/tags/a%2F..%2Fb%20c"), gh->requests.last().target.constData());
    }

    void etagRevalidation()
    {
        gh->addRelease("acme", "app", "v1.0.0");
        QVERIFY(byTag("v1.0.0")->ok());
        const int remaining = gh->rateLimitRemaining;
        auto again = byTag("v1.0.0");
        QVERIFY(again && again->ok());
        QCOMPARE((*again)->tag, std::string("v1.0.0"));
        QVERIFY(!gh->requests.last().headers.value("if-none-match").isEmpty());
        QCOMPARE(gh->rateLimitRemaining, remaining); // 304 is free
    }

    void fetchAssetStripsAuthOnCrossOriginRedirect()
    {
        gh->addAsset("acme", "app", "v1.0.0", "manifest.json", "{\"hello\":1}");
        const ReleaseAsset a = (*byTag("v1.0.0"))->assets[0];
        auto body = asset(a);
        QVERIFY(body && body->ok());
        QCOMPARE(**body, std::string("{\"hello\":1}"));

        const auto api = gh->requestsMatching("/repos/acme/app/releases/assets/");
        const auto dl = gh->requestsMatching("/dl/");
        QCOMPARE(api.size(), 1);
        QCOMPARE(dl.size(), 1);
        QCOMPARE(api[0].headers.value("authorization"), QByteArray("Bearer secret-token"));
        QVERIFY2(!dl[0].headers.contains("authorization"), "token leaked to storage host");
    }

    // The redirect policy: a non-http(s) target is refused, a loop stops after 5 hops, and the size cap also holds
    // when the server sends no Content-Length.
    void redirectPolicyAndUnframedSizeCap()
    {
        auto fetch = [&](const QString &path, std::int64_t cap = 4096) {
            ReleaseAsset a;
            a.apiUrl = (gh->baseUrl().toString() + path).toStdString();
            return asset(a, cap);
        };
        gh->rawResponses["/loop"] = "HTTP/1.1 302 Found\r\nLocation: /loop\r\nContent-Length: 0\r\n\r\n";
        gh->rawResponses["/ftp"] = "HTTP/1.1 302 Found\r\nLocation: ftp://127.0.0.1/x\r\nContent-Length: 0\r\n\r\n";
        gh->rawResponses["/unframed"] = "HTTP/1.1 200 OK\r\nConnection: close\r\n\r\n" + QByteArray(100000, 'x');

        auto loop = fetch("/loop");
        QVERIFY(loop && !loop->ok());
        QVERIFY2(loop->error().message.find("too many redirects") != std::string::npos, loop->error().message.c_str());
        QCOMPARE(gh->requestsMatching("/loop").size(), 6);   // the first request and 5 hops

        auto ftp = fetch("/ftp");
        QVERIFY(ftp && !ftp->ok());
        QVERIFY2(ftp->error().message.find("refusing redirect") != std::string::npos, ftp->error().message.c_str());

        auto big = fetch("/unframed", 1000);
        QVERIFY(big && !big->ok());
        QCOMPARE(big->error().kind, Kind::TooLarge);

        // the fake is http, so the downgrade case is checked on the policy itself
        const auto d = base::Redirect::check("https://api.example", "https://api.example/a", "http://api.example/b");
        QVERIFY(!d.allowed);
        QVERIFY(d.reason.find("downgrade") != std::string::npos);
    }

    void fetchAssetSizeCap()
    {
        gh->addAsset("acme", "app", "v1.0.0", "big.bin", QByteArray(100000, 'x'));
        auto body = asset((*byTag("v1.0.0"))->assets[0], 1000);
        QVERIFY(body && !body->ok());
        QCOMPARE(body->error().kind, Kind::TooLarge);
    }

    void fetchAssetRejectsForeignHost()
    {
        ReleaseAsset a;
        a.apiUrl = "https://evil.example/asset";
        auto body = asset(a);
        QVERIFY(body && !body->ok());
        QCOMPARE(gh->requests.size(), 0);
    }

    void assetRequestNeverCarriesTokenToForeignHost()
    {
        const auto foreign = client->assetDownloadRequest("https://evil.example/repos/o/r/releases/assets/1");
        QCOMPARE(foreign.header("Authorization"), std::string());
        const std::string base = gh->baseUrl().toString().toStdString();
        QCOMPARE(client->assetDownloadRequest(base + "/repos/o/r/releases/assets/1").header("Authorization"), std::string("Bearer secret-token"));
        // another port of the same host is another origin
        const auto port = base::Url::parse(base)->port();
        QCOMPARE(client->assetDownloadRequest("http://127.0.0.1:" + std::to_string(port + 1) + "/x").header("Authorization"), std::string());
    }

    void fetchFileWithEtag()
    {
        gh->setFile("acme", "policy", "channels.json", R"({"serial":1})");
        const RepoRef policy{"acme", "policy"};
        const auto get = [&](const std::string &etag) {
            return await<base::Result<FetchedFile>>([&](auto cb) { client->fetchFile(policy, "channels.json", "main", etag, cb); });
        };
        auto f = get({});
        QVERIFY(f && f->ok());
        QCOMPARE((*f)->bytes, std::string(R"({"serial":1})"));
        QVERIFY(!(*f)->etag.empty());
        QCOMPARE(gh->requests.last().headers.value("accept"), QByteArray("application/vnd.github.raw"));
        QVERIFY(gh->requests.last().target.endsWith("?ref=main"));

        const std::string etag = (*f)->etag;
        auto again = get(etag);
        QVERIFY(again && again->ok());
        QVERIFY((*again)->notModified);

        gh->setFile("acme", "policy", "channels.json", R"({"serial":2})");
        auto changed = get(etag);
        QVERIFY(!(*changed)->notModified);
        QCOMPARE((*changed)->bytes, std::string(R"({"serial":2})"));
    }

    void rateLimited()
    {
        gh->addRelease("acme", "app", "v1.0.0");
        gh->rateLimitRemaining = 0;
        auto r = byTag("v1.0.0");
        QVERIFY(r && !r->ok());
        QCOMPARE(r->error().kind, Kind::RateLimited);
        QVERIFY(r->error().retryAfter && *r->error().retryAfter > base::Time::now());
        QCOMPARE(client->rateLimit().remaining, 0);

        const auto before = gh->requests.size();
        auto again = byTag("v1.0.0");
        QVERIFY(again && !again->ok());
        QCOMPARE(again->error().kind, Kind::RateLimited);
        QCOMPARE(gh->requests.size(), before); // short-circuited locally
    }

    void serverError()
    {
        gh->addRelease("acme", "app", "v1.0.0");
        gh->failNext = 1;
        auto r = byTag("v1.0.0");
        QVERIFY(r && !r->ok());
        QCOMPARE(r->error().kind, Kind::Http);
        QCOMPARE(r->error().httpStatus, 500);
    }

    void unreachable()
    {
        GitHubConfig c = cfg();
        c.apiBase = "http://127.0.0.1:1";
        GitHubClient dead(c, http);
        auto r = byTag("v1.0.0", &dead);
        QVERIFY(r && !r->ok());
        QCOMPARE(r->error().kind, Kind::Network);
    }
};

QTEST_GUILESS_MAIN(TstGitHub)
#include "tst_github.moc"
