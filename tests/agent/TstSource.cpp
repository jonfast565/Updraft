// The agent against a static host (an HTTPS folder or bucket) and a file: mirror instead of GitHub: the same signed
// policy and manifests, the same verification, a different place for the bytes.
#include "../../libs/fleet_server/src/FleetServer.h"
#include "AgentFixture.h"
#include "EventSpy.h"
#include "Fixture.h"
#include "support/JsonMap.h"
#include "support/JsonOps.h"
#include "support/JsonParseError.h"
#include "support/MapOps.h"
#include "support/Process.h"
#include "support/Random.h"
#include "support/RootText.h"
#include "support/TestLoop.h"
#include "support/TextOps.h"
#include "support/Url.h"
#include "TestEngine.h"
#include "updraft/agent/SoftwarePortal.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/io_curl/CurlHttpClient.h"
#include "updraft/package/Delta.h"

#include <array>
#include <iterator>
#include <regex>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::agent;
using namespace agenttest;
using updraft::test::StaticHost;

namespace
{

const std::string kJson0 =
    R"({"root_certificate":")" UPDRAFT_TEST_ROOT
    R"(","source":{"kind":"https","url":"https://cdn.example/acme/","authorization":"Bearer t"},"products":[{"name":"acme-app"}]})";

const std::string kJson1 =
    R"({"root_certificate":")" UPDRAFT_TEST_ROOT
    R"(","source":{"kind":"https","url":"file:///srv/mirror/"},"products":[{"name":"acme-app"}]})";

const std::string kJson2 = R"({"root_certificate":")" UPDRAFT_TEST_ROOT
                           R"(","source":{"kind":"https","url":"http://cdn.example/"},"products":[]})";

const std::string kJson3 = R"({"root_certificate":")" UPDRAFT_TEST_ROOT
                           R"(","source":{"kind":"https","url":"https://cdn.example/?sig=x"},"products":[]})";

const std::string kJson4 =
    R"({"root_certificate":")" UPDRAFT_TEST_ROOT R"(","source":{"kind":"ftp","url":"https://x/"}})";

const std::string kJson5 = R"({"root_certificate":")" UPDRAFT_TEST_ROOT
                           R"(","source":{"kind":"https","url":"https://x/"},"products":[{"name":"a/b"}]})";

const std::string kJson6 = R"({"root_certificate":")" UPDRAFT_TEST_ROOT R"(","products":[]})";
const std::string kJson8 = R"({"root_certificate":")" UPDRAFT_TEST_ROOT
                           R"(","source":{"kind":"https","url":"https://user:pw@cdn.example/"},"products":[]})";

const std::string kJson9 =
    R"({"root_certificate":")" UPDRAFT_TEST_ROOT
    R"(","policy_repo":"a/p","products":[],"report":{"url":"https://agent:pw@fleet.example/v1/report"}})";

const std::string kJson10 =
    R"({"root_certificate":")" UPDRAFT_TEST_ROOT
    R"(","policy_repo":"a/p","products":[],"report":{"url":"https://fleet.example/v1/report"}})";

const std::string kJson7 =
    R"({"tag":"v1.0.0","assets":[{"name":"../../../channels.json","size":1},{"name":"manifest.json","size":1}]})";

}

class TstSource
{
    static AgentConfig staticConfig(const Fixture& f, const ::updraft::test::Url& base, const std::string& auth = {})
    {
        AgentConfig config = f.config();
        config.source.kind = "https";
        config.source.url = base.toString();
        config.source.authorization = auth;
        config.policyRepo = {};
        config.products[0].repo = {};

        return config;
    }

public:
    void layoutNamesAreChecked()
    {
        REQUIRE(StaticLayout::validSegment("acme-app"));
        REQUIRE(StaticLayout::validSegment("v1.2.3"));
        REQUIRE(StaticLayout::validSegment("Acme Notes 2.0.upkg"));
        REQUIRE(StaticLayout::validSegment("Café ☕.upkg"));

        for (const char* bad :
             { "", ".", "..", "a/b", "a\\b", "x?y", "x#y", "%2e%2e", "a..b", "\n", "\x7f", "\xff\xfe" })
        {
            REQUIRE_MESSAGE(!StaticLayout::validSegment(bad), bad);
        }

        // 200 UTF-16 units, not 200 bytes: 200 two-byte letters still fit, 201 do not
        std::string e200;

        for (int i = 0; i < 200; ++i)
        {
            e200 += "é";
        }

        REQUIRE(StaticLayout::validSegment(e200));
        REQUIRE(!StaticLayout::validSegment(e200 + "é"));
        REQUIRE(!StaticLayout::validSegment(std::string(201, 'a')));
        UPDRAFT_COMPARE(StaticLayout::assetUrl("https://cdn.example/acme/", "a", "t", "n"),
                        std::string("https://cdn.example/acme/releases/a/t/n"));
        UPDRAFT_COMPARE(StaticLayout::assetUrl("https://cdn.example/acme?x=1#f", "a", "t", "n"),
                        std::string("https://cdn.example/acme/releases/a/t/n"));
        UPDRAFT_COMPARE(StaticLayout::assetUrl("file:///srv/mirror", "a", "t", "n"),
                        std::string("file:///srv/mirror/releases/a/t/n"));
    }

    // The static host's credentials go to its own origin (scheme, host and port) only, and it fetches assets under its
    // own folder only, comparing encoded paths.
    void staticHostScopesCredentialsAndAssets()
    {
        io::CurlHttpClient http(::updraft::test::TestLoop::loop());
        const auto src = ReleaseSource::staticHost("https://cdn.example/a%20b/", "Bearer t", http);

        UPDRAFT_COMPARE(src->downloadRequest("https://cdn.example/a%20b/x").header("Authorization"),
                        std::string("Bearer t"));
        UPDRAFT_COMPARE(src->downloadRequest("https://other.example/a%20b/x").header("Authorization"), std::string());
        UPDRAFT_COMPARE(src->downloadRequest("http://cdn.example/a%20b/x").header("Authorization"), std::string());
        UPDRAFT_COMPARE(src->downloadRequest("https://cdn.example:8443/a%20b/x").header("Authorization"),
                        std::string());

        for (const char* url :
             { "https://cdn.example/other/x", "https://cdn.example/a b/x", "https://evil.example/a%20b/x" })
        {
            ReleaseAsset asset;
            asset.name = "x";
            asset.apiUrl = url;
            std::optional<base::Result<std::string>> got;

            const auto callback = [&](base::Result<std::string> r)
            {
                got.emplace(std::move(r));
            };

            src->fetchAsset(asset, callback);
            REQUIRE_MESSAGE((got && !got->ok()), url); // refused before any request
            REQUIRE_MESSAGE(got->error().message.find("not on the update server") != std::string::npos, url);
        }
    }

    void configNeedsAnHttpsSource()
    {
        std::string err;
        const auto ok = AgentConfig::fromJson(kJson0, &err);

        REQUIRE_MESSAGE(ok, err.c_str());
        UPDRAFT_COMPARE(ok->source.url, std::string("https://cdn.example/acme/"));
        REQUIRE(AgentConfig::fromJson(kJson1, &err));
        REQUIRE(!AgentConfig::fromJson(kJson2, &err));
        REQUIRE(base::Text::contains(err, "https"));
        REQUIRE(!AgentConfig::fromJson(kJson3, &err));
        REQUIRE(!AgentConfig::fromJson(kJson4, &err));
        REQUIRE(!AgentConfig::fromJson(kJson5, &err));
        REQUIRE(!AgentConfig::fromJson(kJson6, &err)); // GitHub (the default) still needs policy_repo

        // credentials never go in a URL (status shows the source to anyone): only in authorization / token
        REQUIRE(!AgentConfig::fromJson(kJson8, &err));
        REQUIRE_MESSAGE(base::Text::contains(err, "authorization"), err.c_str());
        REQUIRE(!AgentConfig::fromJson(kJson9, &err));
        REQUIRE_MESSAGE(base::Text::contains(err, "report.url"), err.c_str());
        REQUIRE_MESSAGE(AgentConfig::fromJson(kJson10, &err), err.c_str());
    }

    // install -> upgrade by delta -> recall, served by a static host; the policy check uses ETags
    void agentUpdatesFromAStaticHost()
    {
        Fixture fixture;

        REQUIRE(fixture.init());
        fixture.staticRoot = fixture.root + "/www";

        StaticHost host(fixture.staticRoot);

        REQUIRE(host.start());

        std::string why;
        std::string err;
        std::string big(200'000, '\0');

        ::updraft::test::Random rng(7);
        for (char& c : big)
        {
            c = char(rng.bounded(256u));
        }

        const auto v1 = fixture.makePackage("1.0.0", { { "app.txt", "one" }, { "big.bin", big } }, &why);
        const auto v2 = fixture.makePackage("2.0.0", { { "app.txt", "two" }, { "big.bin", big } }, &why);

        REQUIRE_MESSAGE((!v1.pkg.empty() && !v2.pkg.empty()), (why).c_str());
        fixture.publish("1.0.0", v1);
        REQUIRE(
            pkg::Delta::make(std::string(v1.path), std::string(v2.path), std::string(fixture.root + "/d12.udelta"), 5)
                .ok());
        REQUIRE(fixture.publishWithDelta("2.0.0", v2, "1.0.0", fixture.root + "/d12.udelta"));
        fixture.setPolicy(1, "1.0.0");

        TestEngine engine(staticConfig(fixture, host.baseUrl()));

        REQUIRE_MESSAGE(engine.start(&err), err.c_str());
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        UPDRAFT_COMPARE(readAll(fixture.instDir() + "/bin/app.txt"), std::string("one"));
        UPDRAFT_COMPARE(fixture.gh.requests().size(), 0); // GitHub never asked

        // nothing changed: the policy comes back as 304
        const int before = host.requests().size();

        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(host.requests().size(), before + 3); // the trust file, the policy and the catalogue
        REQUIRE(!::updraft::test::MapOps::value(host.requests().back().headers, "if-none-match").empty());

        fixture.setPolicy(2, "2.0.0");
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("2.0.0"));
        UPDRAFT_COMPARE(readAll(fixture.instDir() + "/bin/app.txt"), std::string("two"));
        UPDRAFT_COMPARE(host.requestsMatching(std::string("/releases/acme-app/v2.0.0/") + v2.asset).size(),
                        0); // only the delta was fetched
        REQUIRE(host.requestsMatching(".udelta").size() > 0);

        fixture.setPolicy(3, "1.0.0", {}, { "2.0.0" });
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        REQUIRE(engine.status()["lastCheckError"].asString().empty());

        // a server hiccup fails one check; the next one works
        host.failNext = 3; // the trust file and the catalogue, which it can do without for once, and the policy
        fixture.setPolicy(4, "2.0.0");
        REQUIRE(runUntilIdle(engine));
        REQUIRE_MESSAGE(::updraft::base::Text::contains(engine.status()["lastCheckError"].asString(), "503"),
                        (engine.status()["lastCheckError"].asString()).c_str());
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("2.0.0"));
    }

    // The fleet server hands out the same folder (--updates).
    void agentUpdatesFromTheFleetServer()
    {
        Fixture fixture;

        REQUIRE(fixture.init());
        fixture.staticRoot = fixture.root + "/www";

        std::string why;
        const auto v1 = fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why);
        const auto v2 = fixture.makePackage("2.0.0", { { "app.txt", "two" } }, &why);

        REQUIRE_MESSAGE((!v1.pkg.empty() && !v2.pkg.empty()), why.c_str());
        fixture.publish("1.0.0", v1);
        fixture.publish("2.0.0", v2);
        fixture.setPolicy(1, "1.0.0");

        FleetServer::Options options;
        options.http.port = 0;
        options.updates.folder = fixture.staticRoot;
        FleetServer server(options);

        REQUIRE_MESSAGE(server.start(&why), why.c_str());

        TestEngine engine(staticConfig(
            fixture, ::updraft::test::Url("http://127.0.0.1:" + std::to_string(server.port()) + "/updates")));

        REQUIRE_MESSAGE(engine.start(&why), why.c_str());
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        fixture.setPolicy(2, "2.0.0");
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("2.0.0"));
        UPDRAFT_COMPARE(readAll(fixture.instDir() + "/bin/app.txt"), std::string("two"));
    }

    // A package whose releases the server fetches from GitHub: the grant names the repository, and the machine asks the
    // server all the same.
    void aFollowedPackageComesFromTheFleetServer()
    {
        Fixture fixture;

        REQUIRE(fixture.init());
        fixture.staticRoot = fixture.root + "/www";

        std::string why;
        const auto package = fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why);

        REQUIRE_MESSAGE(!package.pkg.empty(), why.c_str());
        fixture.publish("1.0.0", package);
        fixture.setPolicy(1, "1.0.0");
        fixture.offer("acme-app", Fixture::release("acme/app"));

        FleetServer::Options options;
        options.http.port = 0;
        options.updates.folder = fixture.staticRoot;
        FleetServer server(options);

        REQUIRE_MESSAGE(server.start(&why), why.c_str());

        auto config = staticConfig(
            fixture, ::updraft::test::Url("http://127.0.0.1:" + std::to_string(server.port()) + "/updates"));

        config.products.clear();

        TestEngine engine(config);

        REQUIRE_MESSAGE(engine.start(&why), why.c_str());
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(engine.portal().install("acme-app"), std::string());
        UPDRAFT_TRY(!engine.busy() && fixture.installed(engine.db()) == "1.0.0", 30000);
        UPDRAFT_COMPARE(readAll(fixture.instDir() + "/bin/app.txt"), std::string("one"));
        UPDRAFT_COMPARE(fixture.gh.requests().size(), std::size_t(0));
    }

    // The unsigned parts (index.json, the files themselves) can be tampered with: that only ever ends in a failed
    // verification, never in installing something else or fetching from elsewhere.
    void tamperedFilesOnTheHostAreRefused()
    {
        Fixture fixture;

        REQUIRE(fixture.init());
        fixture.staticRoot = fixture.root + "/www";

        StaticHost host(fixture.staticRoot);

        REQUIRE(host.start());

        std::string why;
        std::string err;
        const auto v1 = fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why);

        fixture.publish("1.0.0", v1);
        fixture.setPolicy(1, "1.0.0");

        const std::string dir = fixture.staticRoot + "/releases/acme-app/v1.0.0/";

        std::string pkgBytes = v1.pkg;
        pkgBytes[std::ssize(pkgBytes) / 2] =
            char(pkgBytes[std::ssize(pkgBytes) / 2] ^ 0x55); // same size, different bytes

        REQUIRE(writeFile(dir + v1.asset, pkgBytes));

        TestEngine engine(staticConfig(fixture, host.baseUrl()));

        REQUIRE(engine.start(&err));

        EventSpy events(engine);

        REQUIRE(runUntilIdle(engine));
        REQUIRE(fixture.installed(engine.db()).empty());

        std::string error;

        for (const auto& a : events)
        {
            if (a.name == "jobFinished")
            {
                error = a.params["error"].asString();
            }
        }

        REQUIRE_MESSAGE((::updraft::test::TextOps::containsIgnoreCase(error, "hash") ||
                         ::updraft::test::TextOps::containsIgnoreCase(error, "sha")),
                        (error).c_str());

        // an index that points outside the release folder is refused before anything is fetched
        REQUIRE(writeFile(dir + "index.json", kJson7));
        REQUIRE(engine.install("acme-app", "1.0.0", &err));
        UPDRAFT_TRY(!engine.busy(), 30000);
        REQUIRE(::updraft::base::Text::contains(engine.db().recentJobs(1).at(0).error, "invalid asset name"));

        // a manifest that is not the signed one
        REQUIRE(StaticLayout::writeRelease(fixture.staticRoot, "acme-app", "v1.0.0", {},
                                           nullptr)); // rebuilds a clean index
        REQUIRE(writeFile(dir + "index.json", StaticLayout::indexJson("v1.0.0",
        {
            { "manifest.json", 10 },
            { "manifest.json.sig", 10 },
            { v1.asset, v1.pkg.size() }
        })));
        REQUIRE(writeFile(
            dir + "manifest.json",
            ::updraft::base::Text::replaceAll(std::string(readAll(dir + "manifest.json")), "acme-app", "acme-ap2")));
        REQUIRE(engine.install("acme-app", "1.0.0", &err));
        UPDRAFT_TRY(!engine.busy(), 30000);
        REQUIRE_MESSAGE(engine.db().recentJobs(1).at(0).error.find("signature") != std::string::npos,
                        engine.db().recentJobs(1).at(0).error.c_str());
        REQUIRE(fixture.installed(engine.db()).empty());
    }

    // The Authorization header goes to the update server only: a package served from another origin (a CDN redirect)
    // is fetched without it.
    void credentialsStayOnTheUpdateServer()
    {
        Fixture fixture;

        REQUIRE(fixture.init());
        fixture.staticRoot = fixture.root + "/www";

        StaticHost host(fixture.staticRoot);
        StaticHost cdn(fixture.staticRoot);

        REQUIRE((host.start() && cdn.start()));

        ::updraft::test::Url cdnBase = cdn.baseUrl();

        cdnBase.setHost("localhost"); // another origin (same machine)
        host.redirectSuffix = ".upkg";
        host.redirectTo = cdnBase;

        std::string why;
        std::string err;
        const auto v1 = fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why);

        fixture.publish("1.0.0", v1);
        fixture.setPolicy(1, "1.0.0");

        TestEngine engine(staticConfig(fixture, host.baseUrl(), "Bearer s3cret"));

        REQUIRE(engine.start(&err));
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        REQUIRE(!host.requests().empty());

        for (const auto& r : host.requests())
        {
            UPDRAFT_COMPARE(::updraft::test::MapOps::value(r.headers, "authorization"), std::string("Bearer s3cret"));
        }

        REQUIRE(!cdn.requestsMatching(".upkg").empty());

        for (const auto& r : cdn.requests())
        {
            REQUIRE_MESSAGE(!r.headers.contains("authorization"), r.target.c_str());
        }

        REQUIRE(!::updraft::base::Text::contains(::updraft::base::Json(engine.status()).dumpPretty(), "s3cret"));
    }

    // What the publisher writes is what the agent reads: updraftctl release create --to dir: + policy promote --file,
    // then an agent pointed at that folder installs it.
    void publisherAndAgentAgreeOnTheLayout()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;
        std::string err;
        const auto v1 = fixture.makePackage("1.0.0", { { "app.txt", "published" } }, &why);

        REQUIRE_MESSAGE(!v1.pkg.empty(), (why).c_str());
        REQUIRE(writeFile(fixture.root + "/pub.key", ::updraft::base::Crypto::toBase64(fixture.keys.secretKey)));

        const std::string www = fixture.root + "/www";

        for (const char* name : { "/trust.json", "/trust.json.sig" })
        {
            REQUIRE(writeFile(www + name, name[11] ? fixture.fleet.sig() : fixture.fleet.json()));
        }

        const auto ctl = [&](const std::vector<std::string>& args)
        {
            ::updraft::test::Process p;
            ::updraft::base::Environment env = ::updraft::base::Environment::system();

            fixture.fleet.tell(fixture.root, &env);
            p.setProcessEnvironment(env);
            p.start(UPDRAFTCTL_EXE, args);
            p.waitForFinished(60000);
            return std::pair{ p.exitCode(), std::string(p.readAllStandardOutput() + p.readAllStandardError()) };
        };

        auto result = ctl({ "release", "create", "--to", "dir:" + www, "--key", fixture.root + "/pub.key", v1.path });

        REQUIRE_MESSAGE(result.first == 0, (result.second).c_str());
        result = ctl(
        {
            "policy", "promote", "acme-app", "1.0.0", "--file", www + "/channels.json", "--channel", "stable", "--key",
            fixture.root + "/pub.key"
        });
        REQUIRE_MESSAGE(result.first == 0, (result.second).c_str());

        TestEngine engine(staticConfig(fixture, ::updraft::test::Url::fromLocalFile(www)));

        REQUIRE(engine.start(&err));
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        UPDRAFT_COMPARE(readAll(fixture.instDir() + "/bin/app.txt"), std::string("published"));
    }

    // An air-gapped mirror: a folder (a USB stick, a network share) given as file:///
    void agentUpdatesFromAFileMirror()
    {
        Fixture fixture;

        REQUIRE(fixture.init());
        fixture.staticRoot = fixture.root + "/mirror";

        std::string why;
        std::string err;
        const auto v1 = fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why);
        const auto v2 = fixture.makePackage("2.0.0", { { "app.txt", "two" } }, &why);

        fixture.publish("1.0.0", v1);
        fixture.publish("2.0.0", v2);
        fixture.setPolicy(1, "1.0.0");

        TestEngine engine(staticConfig(fixture, ::updraft::test::Url::fromLocalFile(fixture.staticRoot + "/")));

        REQUIRE(engine.start(&err));
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        fixture.setPolicy(2, "2.0.0");
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("2.0.0"));
        UPDRAFT_COMPARE(readAll(fixture.instDir() + "/bin/app.txt"), std::string("two"));

        // a release missing from the mirror is a clear error
        REQUIRE(engine.install("acme-app", "9.9.9", &err));
        UPDRAFT_TRY(!engine.busy(), 30000);
        REQUIRE_MESSAGE(engine.db().recentJobs(1).at(0).error.find("not found") != std::string::npos,
                        engine.db().recentJobs(1).at(0).error.c_str());
    }

    // Agents in the field ask for these addresses: a file with an odd name is still found.
    void addressesOfFilesWithOddNames()
    {
        const auto url = [](const char* name, const char* base = "https://cdn.example/acme")
        {
            return StaticLayout::assetUrl(base, "acme-app", "v1.0 beta", name);
        };

        const std::string folder = "https://cdn.example/acme/releases/acme-app/v1.0%20beta/";

        UPDRAFT_COMPARE(url("Acme 1.0.upkg"), folder + "Acme%201.0.upkg");
        UPDRAFT_COMPARE(url("Caf\u00e9 \u2615.upkg"), folder + "Caf%C3%A9%20%E2%98%95.upkg");
        UPDRAFT_COMPARE(url("a+b=c;d,e!f$g&h'i(j)k*l.zip"), folder + "a+b=c;d,e!f$g&h'i(j)k*l.zip");
        UPDRAFT_COMPARE(url("x@y:z~_-.bin"), folder + "x@y:z~_-.bin");
        UPDRAFT_COMPARE(url("q\"<>{}|^`[].pkg"), folder + "q%22%3C%3E%7B%7D%7C%5E%60%5B%5D.pkg");
        UPDRAFT_COMPARE(url("a.zip", "https://cdn.example/a%20b/"),
                        std::string("https://cdn.example/a%20b/releases/acme-app/v1.0%20beta/a.zip"));
        UPDRAFT_COMPARE(url("a.zip", "file:///srv/mirror"),
                        std::string("file:///srv/mirror/releases/acme-app/v1.0%20beta/a.zip"));
    }
};

UPDRAFT_CASE(TstSource, layoutNamesAreChecked)
UPDRAFT_CASE(TstSource, staticHostScopesCredentialsAndAssets)
UPDRAFT_CASE(TstSource, configNeedsAnHttpsSource)
UPDRAFT_CASE(TstSource, agentUpdatesFromAStaticHost)
UPDRAFT_CASE(TstSource, agentUpdatesFromTheFleetServer)
UPDRAFT_CASE(TstSource, aFollowedPackageComesFromTheFleetServer)
UPDRAFT_CASE(TstSource, tamperedFilesOnTheHostAreRefused)
UPDRAFT_CASE(TstSource, credentialsStayOnTheUpdateServer)
UPDRAFT_CASE(TstSource, publisherAndAgentAgreeOnTheLayout)
UPDRAFT_CASE(TstSource, agentUpdatesFromAFileMirror)
UPDRAFT_CASE(TstSource, addressesOfFilesWithOddNames)
