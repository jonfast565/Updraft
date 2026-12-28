#include "support/FakeGitHub.h"
#include "support/MapOps.h"
#include "support/Test.h"
#include "support/TestLoop.h"
#include "support/TestUtil.h"
#include "updraft/base/Redirect.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/github/GitHubApi.h"
#include "updraft/github/GitHubClient.h"
#include "updraft/github/GitHubConfig.h"
#include "updraft/github/ReleaseDocuments.h"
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
        GitHubConfig config;
        config.apiBase = gh->baseUrl().toString();
        config.token = token;
        config.timeoutMs = 5000;

        return config;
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

        auto found = byTag("v2.0.0-rc.1");

        REQUIRE((found && found->ok()));
        UPDRAFT_COMPARE((*found)->tag, std::string("v2.0.0-rc.1"));
        REQUIRE((*found)->prerelease);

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
        auto found = byTag("a/../b c");

        REQUIRE((found && !found->ok()));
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

        const ReleaseAsset found = (*byTag("v1.0.0"))->assets[0];
        auto body = asset(found);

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
            ReleaseAsset releaseAsset;
            releaseAsset.apiUrl = (gh->baseUrl().toString() + path);

            return asset(releaseAsset, cap);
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
        const auto checked =
            base::Redirect::check("https://api.example", "https://api.example/a", "http://api.example/b");

        REQUIRE(!checked.allowed);
        REQUIRE(checked.reason.find("downgrade") != std::string::npos);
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
        ReleaseAsset releaseAsset;
        releaseAsset.apiUrl = "https://evil.example/asset";
        auto body = asset(releaseAsset);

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

        auto answer = get({});

        REQUIRE((answer && answer->ok()));
        UPDRAFT_COMPARE((*answer)->bytes, std::string(R"({"serial":1})"));
        REQUIRE(!(*answer)->etag.empty());
        UPDRAFT_COMPARE(::updraft::test::MapOps::value(gh->requests().back().headers, "accept"),
                        std::string("application/vnd.github.raw"));
        REQUIRE(gh->requests().back().target.ends_with("?ref=main"));

        const std::string etag = (*answer)->etag;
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

        auto found = byTag("v1.0.0");

        REQUIRE((found && !found->ok()));
        UPDRAFT_COMPARE(found->error().kind, Kind::RateLimited);
        REQUIRE((found->error().retryAfter && *found->error().retryAfter > base::Time::now()));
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

        auto found = byTag("v1.0.0");

        REQUIRE((found && !found->ok()));
        UPDRAFT_COMPARE(found->error().kind, Kind::Http);
        UPDRAFT_COMPARE(found->error().httpStatus, 500);
    }

    // One of its own that isn't approved yet doesn't make another product's manifest count.
    void aReleaseWithSeveralProducts()
    {
        const auto release = [](const std::vector<std::string>& names)
        {
            Release made;

            for (const std::string& name : names)
            {
                made.assets.emplace_back().name = name;
            }

            return made;
        };

        const Release both = release(
        {
            "a.manifest.json", "a.manifest.json.sig", "b.manifest.json", "manifest.json", "manifest.json.sig", "a.upkg"
        });

        UPDRAFT_COMPARE(ReleaseDocuments::of(both, "a").manifest->name, std::string("a.manifest.json"));
        UPDRAFT_COMPARE(ReleaseDocuments::of(both, "a").signature->name, std::string("a.manifest.json.sig"));
        REQUIRE(!ReleaseDocuments::of(both, "b").there());
        UPDRAFT_COMPARE(ReleaseDocuments::of(both, "c").manifest->name, std::string("manifest.json"));
        UPDRAFT_COMPARE(ReleaseDocuments::all(both).size(), std::size_t(2));
        REQUIRE(!ReleaseDocuments::of(release({ "a.upkg" }), "a").there());
    }

    // Without a token files come from their public addresses, also when the API answers nothing more for now.
    void publicFilesDoNotCount()
    {
        gh->addAsset("acme", "app", "v1.0.0", "a.txt", "hello");
        gh->setFile("acme", "app", "dir/x.json", "{}");

        GitHubConfig config = cfg({});
        config.filesBase = gh->altBaseUrl().toString() + "/raw";

        client = std::make_unique<GitHubClient>(config, http);

        const ReleaseAsset found = (*byTag("v1.0.0"))->assets[0];

        gh->rateLimitRemaining = 0;
        REQUIRE(byTag("v1.0.1")->error().kind == Kind::RateLimited);
        UPDRAFT_COMPARE(**asset(found), std::string("hello"));

        const auto start = [&](auto cb)
        {
            client->fetchFile(repo, "dir/x.json", "updates", {}, cb);
        };

        const auto file = await<base::Result<FetchedFile>>(start);

        REQUIRE((file && file->ok()));
        UPDRAFT_COMPARE((*file)->bytes, std::string("{}"));
        UPDRAFT_COMPARE(gh->requests().back().target, std::string("/raw/acme/app/updates/dir/x.json"));
    }

    void whereFilesArePublic()
    {
        GitHubConfig config;

        UPDRAFT_COMPARE(GitHubApi::publicFile(config, repo, "updates", "trust.json"),
                        std::string("https://raw.githubusercontent.com/acme/app/updates/trust.json"));
        config.token = "secret-token";
        REQUIRE(GitHubApi::publicFile(config, repo, "updates", "trust.json").empty());
        config.token.clear();
        config.apiBase = "https://ghe.example/api/v3"; // nobody knows where that one keeps them
        REQUIRE(GitHubApi::publicFile(config, repo, "updates", "trust.json").empty());
    }

    void unreachable()
    {
        GitHubConfig config = cfg();
        config.apiBase = "http://127.0.0.1:1";
        GitHubClient dead(config, http);
        auto found = byTag("v1.0.0", &dead);

        REQUIRE((found && !found->ok()));
        UPDRAFT_COMPARE(found->error().kind, Kind::Network);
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
UPDRAFT_CASE(TstGitHub, aReleaseWithSeveralProducts)
UPDRAFT_CASE(TstGitHub, publicFilesDoNotCount)
UPDRAFT_CASE(TstGitHub, whereFilesArePublic)
UPDRAFT_CASE(TstGitHub, unreachable)
