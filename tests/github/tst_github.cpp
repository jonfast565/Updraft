#include "updraft/github/GitHubClient.h"
#include "../support/FakeGitHub.h"
#include "../support/TestUtil.h"

#include "updraft/base/Redirect.h"
#include "updraft/base/Url.h"
#include "updraft/io/QtHttpClient.h"

#include <QNetworkAccessManager>
#include "Test.h"
#include <QtCore>

using namespace updraft;
using namespace updraft::test;
using Kind = base::Error::Kind;
using RelResult = base::Result<Release>;
using Bytes = base::Result<std::string>;

class TstGitHub : public QObject {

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

public:
    void init()
    {
        gh = new FakeGitHub();
        REQUIRE(gh->start());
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
        REQUIRE((t && t->ok()));
        UPDRAFT_COMPARE((*t)->tag, std::string("v2.0.0-rc.1"));
        REQUIRE((*t)->prerelease);
        auto one = byTag("v1.0.0");
        REQUIRE((one && one->ok()));
        UPDRAFT_COMPARE((*one)->assets.size(), std::size_t(1));
        REQUIRE((*one)->asset("manifest.json"));
        UPDRAFT_COMPARE(gh->requests().first().headers.value("authorization"), QByteArray("Bearer secret-token"));
        UPDRAFT_COMPARE(gh->requests().first().headers.value("x-github-api-version"), QByteArray("2022-11-28"));
        auto missing = byTag("v404");
        REQUIRE((missing && !missing->ok()));
        UPDRAFT_COMPARE(missing->error().kind, Kind::NotFound);
    }

    void tagsAreEncodedIntoOnePathSegment()
    {
        auto r = byTag("a/../b c");
        REQUIRE((r && !r->ok()));
        REQUIRE_MESSAGE(gh->requests().last().target.contains("/releases/tags/a%2F..%2Fb%20c"), gh->requests().last().target.constData());
    }

    void etagRevalidation()
    {
        gh->addRelease("acme", "app", "v1.0.0");
        REQUIRE(byTag("v1.0.0")->ok());
        const int remaining = gh->rateLimitRemaining;
        auto again = byTag("v1.0.0");
        REQUIRE((again && again->ok()));
        UPDRAFT_COMPARE((*again)->tag, std::string("v1.0.0"));
        REQUIRE(!gh->requests().last().headers.value("if-none-match").isEmpty());
        UPDRAFT_COMPARE(gh->rateLimitRemaining, remaining); // 304 is free
    }

    void fetchAssetStripsAuthOnCrossOriginRedirect()
    {
        gh->addAsset("acme", "app", "v1.0.0", "manifest.json", "{\"hello\":1}");
        const ReleaseAsset a = (*byTag("v1.0.0"))->assets[0];
        auto body = asset(a);
        REQUIRE((body && body->ok()));
        UPDRAFT_COMPARE(**body, std::string("{\"hello\":1}"));

        const auto api = gh->requestsMatching("/repos/acme/app/releases/assets/");
        const auto dl = gh->requestsMatching("/dl/");
        UPDRAFT_COMPARE(api.size(), 1);
        UPDRAFT_COMPARE(dl.size(), 1);
        UPDRAFT_COMPARE(api[0].headers.value("authorization"), QByteArray("Bearer secret-token"));
        REQUIRE_MESSAGE(!dl[0].headers.contains("authorization"), "token leaked to storage host");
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
        REQUIRE((loop && !loop->ok()));
        REQUIRE_MESSAGE(loop->error().message.find("too many redirects") != std::string::npos, loop->error().message.c_str());
        UPDRAFT_COMPARE(gh->requestsMatching("/loop").size(), 6);   // the first request and 5 hops

        auto ftp = fetch("/ftp");
        REQUIRE((ftp && !ftp->ok()));
        REQUIRE_MESSAGE(ftp->error().message.find("refusing redirect") != std::string::npos, ftp->error().message.c_str());

        auto big = fetch("/unframed", 1000);
        REQUIRE((big && !big->ok()));
        UPDRAFT_COMPARE(big->error().kind, Kind::TooLarge);

        // the fake is http, so the downgrade case is checked on the policy itself
        const auto d = base::Redirect::check("https://api.example", "https://api.example/a", "http://api.example/b");
        REQUIRE(!d.allowed);
        REQUIRE(d.reason.find("downgrade") != std::string::npos);
    }

    void fetchAssetSizeCap()
    {
        gh->addAsset("acme", "app", "v1.0.0", "big.bin", QByteArray(100000, 'x'));
        auto body = asset((*byTag("v1.0.0"))->assets[0], 1000);
        REQUIRE((body && !body->ok()));
        UPDRAFT_COMPARE(body->error().kind, Kind::TooLarge);
    }

    void fetchAssetRejectsForeignHost()
    {
        ReleaseAsset a;
        a.apiUrl = "https://evil.example/asset";
        auto body = asset(a);
        REQUIRE((body && !body->ok()));
        UPDRAFT_COMPARE(gh->requests().size(), 0);
    }

    void assetRequestNeverCarriesTokenToForeignHost()
    {
        const auto foreign = client->assetDownloadRequest("https://evil.example/repos/o/r/releases/assets/1");
        UPDRAFT_COMPARE(foreign.header("Authorization"), std::string());
        const std::string base = gh->baseUrl().toString().toStdString();
        UPDRAFT_COMPARE(client->assetDownloadRequest(base + "/repos/o/r/releases/assets/1").header("Authorization"), std::string("Bearer secret-token"));
        // another port of the same host is another origin
        const auto port = base::Url::parse(base)->port();
        UPDRAFT_COMPARE(client->assetDownloadRequest("http://127.0.0.1:" + std::to_string(port + 1) + "/x").header("Authorization"), std::string());
    }

    void fetchFileWithEtag()
    {
        gh->setFile("acme", "policy", "channels.json", R"({"serial":1})");
        const RepoRef policy{"acme", "policy"};
        const auto get = [&](const std::string &etag) {
            return await<base::Result<FetchedFile>>([&](auto cb) { client->fetchFile(policy, "channels.json", "main", etag, cb); });
        };
        auto f = get({});
        REQUIRE((f && f->ok()));
        UPDRAFT_COMPARE((*f)->bytes, std::string(R"({"serial":1})"));
        REQUIRE(!(*f)->etag.empty());
        UPDRAFT_COMPARE(gh->requests().last().headers.value("accept"), QByteArray("application/vnd.github.raw"));
        REQUIRE(gh->requests().last().target.endsWith("?ref=main"));

        const std::string etag = (*f)->etag;
        auto again = get(etag);
        REQUIRE((again && again->ok()));
        REQUIRE((*again)->notModified);

        gh->setFile("acme", "policy", "channels.json", R"({"serial":2})");
        auto changed = get(etag);
        REQUIRE(!(*changed)->notModified);
        UPDRAFT_COMPARE((*changed)->bytes, std::string(R"({"serial":2})"));
    }

    void rateLimited()
    {
        gh->addRelease("acme", "app", "v1.0.0");
        gh->rateLimitRemaining = 0;
        auto r = byTag("v1.0.0");
        REQUIRE((r && !r->ok()));
        UPDRAFT_COMPARE(r->error().kind, Kind::RateLimited);
        REQUIRE((r->error().retryAfter && *r->error().retryAfter > base::Time::now()));
        UPDRAFT_COMPARE(client->rateLimit().remaining, 0);

        const auto before = gh->requests().size();
        auto again = byTag("v1.0.0");
        REQUIRE((again && !again->ok()));
        UPDRAFT_COMPARE(again->error().kind, Kind::RateLimited);
        UPDRAFT_COMPARE(gh->requests().size(), before); // short-circuited locally
    }

    void serverError()
    {
        gh->addRelease("acme", "app", "v1.0.0");
        gh->failNext = 1;
        auto r = byTag("v1.0.0");
        REQUIRE((r && !r->ok()));
        UPDRAFT_COMPARE(r->error().kind, Kind::Http);
        UPDRAFT_COMPARE(r->error().httpStatus, 500);
    }

    void unreachable()
    {
        GitHubConfig c = cfg();
        c.apiBase = "http://127.0.0.1:1";
        GitHubClient dead(c, http);
        auto r = byTag("v1.0.0", &dead);
        REQUIRE((r && !r->ok()));
        UPDRAFT_COMPARE(r->error().kind, Kind::Network);
    }
};

UPDRAFT_CASE(TstGitHub, releaseByTag)
UPDRAFT_CASE(TstGitHub, tagsAreEncodedIntoOnePathSegment)
UPDRAFT_CASE(TstGitHub, etagRevalidation)
UPDRAFT_CASE(TstGitHub, fetchAssetStripsAuthOnCrossOriginRedirect)
UPDRAFT_CASE(TstGitHub, redirectPolicyAndUnframedSizeCap)
UPDRAFT_CASE(TstGitHub, fetchAssetSizeCap)
UPDRAFT_CASE(TstGitHub, fetchAssetRejectsForeignHost)
UPDRAFT_CASE(TstGitHub, assetRequestNeverCarriesTokenToForeignHost)
UPDRAFT_CASE(TstGitHub, fetchFileWithEtag)
UPDRAFT_CASE(TstGitHub, rateLimited)
UPDRAFT_CASE(TstGitHub, serverError)
UPDRAFT_CASE(TstGitHub, unreachable)
