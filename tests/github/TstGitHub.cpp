#include "support/FakeGitHub.h"
#include "support/MapOps.h"
#include "support/Test.h"
#include "support/TestLoop.h"
#include "support/TestUtil.h"
#include "updraft/base/Redirect.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/github/GitHubClient.h"
#include "updraft/github/GitHubConfig.h"
#include "updraft/io_curl/CurlHttpClient.h"

#include <string>

using namespace updraft;
using namespace updraft::test;
using Kind = base::Error::Kind;
using RelResult = base::Result<Release>;
using Bytes = base::Result<std::string>;

class TstGitHub
{
    FakeGitHub* gh = nullptr;
    io::CurlHttpClient http{ ::updraft::test::TestLoop::loop() };
    std::unique_ptr<GitHubClient> client;
    const RepoRef repo{ "acme", "app" };

    GitHubConfig cfg(const std::string& token = "secret-token")
    {
        GitHubConfig c;
        c.apiBase = gh->baseUrl().toString();
        c.token = token;
        c.timeoutMs = 5000;
        return c;
    }

    std::optional<RelResult> byTag(const std::string& tag, GitHubClient* c = nullptr)
    {
        const auto start = [&](auto cb)
        {
            (c ? c : client.get())->releaseByTag(repo, tag, cb);
        };

        return await<RelResult>(start);
    }

    std::optional<Bytes> asset(const ReleaseAsset& a, std::int64_t cap = 4 * 1024 * 1024)
    {
        const auto start = [&](auto cb)
        {
            client->fetchAsset(a, cb, cap);
        };

        return await<Bytes>(start);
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
        UPDRAFT_COMPARE(::updraft::test::MapOps::value(gh->requests().front().headers, "authorization"),
                        std::string("Bearer secret-token"));
        UPDRAFT_COMPARE(::updraft::test::MapOps::value(gh->requests().front().headers, "x-github-api-version"),
                        std::string("2022-11-28"));
        auto missing = byTag("v404");
        REQUIRE((missing && !missing->ok()));
        UPDRAFT_COMPARE(missing->error().kind, Kind::NotFound);
    }

    void tagsAreEncodedIntoOnePathSegment()
    {
        auto r = byTag("a/../b c");
        REQUIRE((r && !r->ok()));
        REQUIRE_MESSAGE(::updraft::base::Text::contains(gh->requests().back().target, "/releases/tags/a%2F..%2Fb%20c"),
                        gh->requests().back().target.c_str());
    }

    void etagRevalidation()
    {
        gh->addRelease("acme", "app", "v1.0.0");
        REQUIRE(byTag("v1.0.0")->ok());
        const int remaining = gh->rateLimitRemaining;
        auto again = byTag("v1.0.0");
        REQUIRE((again && again->ok()));
        UPDRAFT_COMPARE((*again)->tag, std::string("v1.0.0"));
        REQUIRE(!::updraft::test::MapOps::value(gh->requests().back().headers, "if-none-match").empty());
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
        UPDRAFT_COMPARE(::updraft::test::MapOps::value(api[0].headers, "authorization"),
                        std::string("Bearer secret-token"));
        REQUIRE_MESSAGE(!dl[0].headers.contains("authorization"), "token leaked to storage host");
    }

    // The redirect policy: a non-http(s) target is refused, a loop stops after 5 hops, and the size cap also holds
    // when the server sends no Content-Length.
    void redirectPolicyAndUnframedSizeCap()
    {
        auto fetch = [&](const std::string& path, std::int64_t cap = 4096)
        {
            ReleaseAsset a;
            a.apiUrl = (gh->baseUrl().toString() + path);
            return asset(a, cap);
        };

        gh->rawResponses["/loop"] = "HTTP/1.1 302 Found\r\nLocation: /loop\r\nContent-Length: 0\r\n\r\n";
        gh->rawResponses["/ftp"] = "HTTP/1.1 302 Found\r\nLocation: ftp://127.0.0.1/x\r\nContent-Length: 0\r\n\r\n";
        gh->rawResponses["/unframed"] = "HTTP/1.1 200 OK\r\nConnection: close\r\n\r\n" + std::string(100000, 'x');

        auto loop = fetch("/loop");
        REQUIRE((loop && !loop->ok()));
        REQUIRE_MESSAGE(loop->error().message.find("too many redirects") != std::string::npos,
                        loop->error().message.c_str());
        UPDRAFT_COMPARE(gh->requestsMatching("/loop").size(), 6); // the first request and 5 hops

        auto ftp = fetch("/ftp");
        REQUIRE((ftp && !ftp->ok()));
        REQUIRE_MESSAGE(ftp->error().message.find("refusing redirect") != std::string::npos,
                        ftp->error().message.c_str());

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
        gh->addAsset("acme", "app", "v1.0.0", "big.bin", std::string(100000, 'x'));
        auto body = asset((*byTag("v1.0.0"))->assets[0], 1000);
        REQUIRE((body && !body->ok()));
        UPDRAFT_COMPARE(body->error().kind, Kind::TooLarge);
    }

    void fetchAssetRefusesForeignHost()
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
        const std::string base = gh->baseUrl().toString();
        UPDRAFT_COMPARE(client->assetDownloadRequest(base + "/repos/o/r/releases/assets/1").header("Authorization"),
                        std::string("Bearer secret-token"));
        // another port of the same host is another origin
        const auto port = base::Url::parse(base)->port();
        UPDRAFT_COMPARE(
            client->assetDownloadRequest("http://127.0.0.1:" + std::to_string(port + 1) + "/x").header("Authorization"),
            std::string());
    }

    void fetchFileWithEtag()
    {
        gh->setFile("acme", "policy", "channels.json", R"({"serial":1})");
        const RepoRef policy{ "acme", "policy" };
        const auto get = [&](const std::string& etag)
        {
            const auto start = [&](auto cb)
            {
                client->fetchFile(policy, "channels.json", "main", etag, cb);
            };

            return await<base::Result<FetchedFile>>(start);
        };

        auto f = get({});
        REQUIRE((f && f->ok()));
        UPDRAFT_COMPARE((*f)->bytes, std::string(R"({"serial":1})"));
        REQUIRE(!(*f)->etag.empty());
        UPDRAFT_COMPARE(::updraft::test::MapOps::value(gh->requests().back().headers, "accept"),
                        std::string("application/vnd.github.raw"));
        REQUIRE(gh->requests().back().target.ends_with("?ref=main"));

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
UPDRAFT_CASE(TstGitHub, fetchAssetRefusesForeignHost)
UPDRAFT_CASE(TstGitHub, assetRequestNeverCarriesTokenToForeignHost)
UPDRAFT_CASE(TstGitHub, fetchFileWithEtag)
UPDRAFT_CASE(TstGitHub, rateLimited)
UPDRAFT_CASE(TstGitHub, serverError)
UPDRAFT_CASE(TstGitHub, unreachable)
