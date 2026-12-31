// Packages from a machine nearby: what the owner may configure, what the sharing machine gives out, and that a peer
// that lies, stalls or sends somewhere else never changes or stops an update.
#include "../fuzz/FuzzSupport.h"
#include "AgentFixture.h"
#include "Fixture.h"
#include "Peer.h"
#include "Site.h"
#include "support/ListOps.h"
#include "support/MapOps.h"
#include "support/Random.h"
#include "support/RootText.h"
#include "TestEngine.h"
#include "updraft/agent/NearbyPass.h"
#include "updraft/agent/NearbyServer.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_install/NearbyFetch.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"

using namespace updraft;
using namespace updraft::agent;
using updraft::base::Json;
using updraft::base::Text;

namespace
{

std::string said(AgentEngine& e)
{
    std::string all;

    for (const Json& v : e.history(100))
    {
        all += v["message"].asString() + "\n";
    }

    return all;
}

}

class TstNearby
{
    // A second machine at the same site: a state folder and a home of its own.
    static AgentConfig machine(const Fixture& f, const std::string& name)
    {
        AgentConfig config = f.config();
        config.stateDir = f.root + "/state-" + name;
        config.machineId = name;
        config.system.home = f.root + "/home-" + name;

        return config;
    }

    static std::size_t downloads(const Fixture& f, const std::string& version)
    {
        return f.gh.requestsMatching("/dl/" + std::to_string(f.pkgAssetId.at(version))).size();
    }

    static std::vector<std::string> leftovers(const std::string& dir)
    {
        std::vector<std::string> out;

        for (const auto& e : std::filesystem::directory_iterator(dir))
        {
            if (const std::string filename = e.path().filename().string();
                filename.find("nearby") != std::string::npos || filename.ends_with(".part"))
            {
                out.push_back(filename);
            }
        }

        return out;
    }

public:
    void theOwnerNamesAddresses()
    {
        const auto read = [](const std::string& json, std::string* why)
        {
            NearbyConfig config;
            const bool ok = NearbyConfig::read(*Json::parse(json), &config, why);

            return ok ? std::optional(config) : std::nullopt;
        };

        std::string why;
        const auto content = read(
            R"({"serve":{"enabled":true,"bind":"10.0.0.5"},"from":["http://10.0.0.5:8071/","http://10.0.0.5:8071","https://cache.example"]})",
            &why);

        REQUIRE_MESSAGE(content, why.c_str());
        UPDRAFT_COMPARE(content->port, std::uint16_t(8071));
        UPDRAFT_COMPARE(content->from, (std::vector<std::string>{ "http://10.0.0.5:8071", "https://cache.example" }));
        REQUIRE(!read("{}", &why)->serve);
        REQUIRE(read(R"({"serve":{"enabled":true,"bind":"fd00::5","port":9000}})", &why));

        for (
            const char* bad :
            {
                R"([])",
                R"({"form":[]})",
                R"({"serve":true})",
                R"({"serve":{"bind":"10.0.0.5"}})",
                R"({"serve":{"enabled":"yes","bind":"10.0.0.5"}})",
                R"({"serve":{"enabled":true}})",
                R"({"serve":{"enabled":true,"bind":"0.0.0.0"}})",
                R"({"serve":{"enabled":true,"bind":"::"}})",
                R"({"serve":{"enabled":true,"bind":"::ffff:0.0.0.0"}})",
                R"({"serve":{"enabled":true,"bind":"cache.example"}})",
                R"({"serve":{"enabled":true,"bind":"10.0.0.5","port":0}})",
                R"({"serve":{"enabled":true,"bind":"10.0.0.5","port":65536}})",
                R"({"serve":{"enabled":true,"bind":"10.0.0.5","prot":1}})",
                R"({"from":"http://a"})",
                R"({"from":["ftp://a"]})",
                R"({"from":["http://a/x"]})",
                R"({"from":["http://u:p@a"]})",
                R"({"from":["http://a?x"]})",
                R"({"from":["10.0.0.5"]})",
                R"({"from":[1]})",
                R"({"from":["http://a","http://b","http://c","http://d","http://e","http://f","http://g","http://h","http://i"]})"
            })
        {
            why.clear();
            REQUIRE_MESSAGE(!read(bad, &why), bad);
            REQUIRE_MESSAGE(why.find("nearby") != std::string::npos, why.c_str());
        }

        // a mistake in it refuses the whole config
        REQUIRE(!AgentConfig::fromJson(R"({"root_certificate":")" UPDRAFT_TEST_ROOT
                                       R"(","policy_repo":"a/p","products":[],"nearby":{"from":["nope"]}})",
                                       &why));
    }

    void onlyOneMachineAtTheSiteDownloads()
    {
        Site site;
        Fixture& fixture = site.f;

        REQUIRE(fixture.init());

        std::string why;
        const auto v1 =
            fixture.makePackage("1.0.0", { { "app.txt", "one" }, { "big.bin", std::string(700'000, 'b') } }, &why);

        REQUIRE_MESSAGE(!v1.pkg.empty(), why.c_str());
        fixture.publish("1.0.0", v1);
        fixture.setPolicy(1, "1.0.0");

        AgentConfig ca = machine(fixture, "a");
        ca.nearby.serve = true;
        ca.nearby.bind = "127.0.0.1";
        ca.nearby.port = 0;

        site.joined(ca);

        std::uint16_t port = 0;
        {
            TestEngine engine(ca);

            REQUIRE_MESSAGE(engine.start(&why), why.c_str());
            REQUIRE(runUntilIdle(engine));
            UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
            UPDRAFT_COMPARE(downloads(fixture, "1.0.0"), std::size_t(1));
            port = engine.nearbyServer()->port();
            REQUIRE(port != 0);

            const std::string base = "http://127.0.0.1:" + std::to_string(port);
            const auto got = site.ask("GET", base, "/package/" + v1.sha);

            UPDRAFT_COMPARE(got.status, 200);
            REQUIRE(got.body == v1.pkg);

            // nothing else is there to find
            const std::string other(64, 'a');
            for (const std::string& path :
                 {
                     std::string("/"), std::string("/package/"), "/package/" + other, "/package/" + v1.sha + "/",
                     std::string("/package/acme-app-1.0.0"), std::string("/v1/report")
                 })
            {
                REQUIRE_MESSAGE(site.ask("GET", base, path).status == 404, path.c_str());
            }

            UPDRAFT_COMPARE(site.ask("GET", base, "/package/../updraft.db").status,
                            403); // curl asks for /updraft.db, which is not what was signed
            UPDRAFT_COMPARE(site.ask("POST", base, "/package/" + v1.sha, "x").status, 405);
            UPDRAFT_TRY_COMPARE(engine.nearbyServer()->transfers(), 0, 5000); // every answer gave its place back
        }

        // The sharing machine restarted: what is in its cache is offered again. The other one takes it from there.
        TestEngine engine(ca);

        REQUIRE_MESSAGE(engine.start(&why), why.c_str());

        const std::string base = "http://127.0.0.1:" + std::to_string(engine.nearbyServer()->port());

        UPDRAFT_TRY(site.ask("HEAD", base, "/package/" + v1.sha).status == 200, 10000);

        AgentConfig cb = machine(fixture, "b");
        cb.nearby.from = { base };

        site.joined(cb);

        TestEngine testEngine(cb);

        REQUIRE_MESSAGE(testEngine.start(&why), why.c_str());
        REQUIRE(runUntilIdle(testEngine));
        UPDRAFT_COMPARE(fixture.installed(testEngine.db()), std::string("1.0.0"));
        UPDRAFT_COMPARE(downloads(fixture, "1.0.0"), std::size_t(1)); // still only the first machine's
        REQUIRE_MESSAGE(Text::contains(said(testEngine), "package downloaded from " + base), said(testEngine).c_str());
        UPDRAFT_COMPARE(leftovers(cb.stateDir + "/cache"), std::vector<std::string>{});

        // pruned from the cache: gone from here
        ::updraft::test::Dir(ca.stateDir + "/cache").removeRecursively();
        UPDRAFT_COMPARE(site.ask("GET", base, "/package/" + v1.sha).status, 404);
    }

    void aBadPeerNeitherChangesNorStopsAnUpdate()
    {
        Site site;
        Fixture& fixture = site.f;

        REQUIRE(fixture.init());

        std::string why;
        const auto v1 = fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why);

        REQUIRE_MESSAGE(!v1.pkg.empty(), why.c_str());
        fixture.publish("1.0.0", v1);
        fixture.setPolicy(1, "1.0.0");

        Peer target(Peer::Mode::Good, v1.pkg); // where the redirecting one points
        Peer missing(Peer::Mode::Missing);
        Peer wrong(Peer::Mode::WrongBytes, v1.pkg);
        Peer longer(Peer::Mode::TooLong, v1.pkg);
        Peer away(Peer::Mode::Redirect, {}, target.url());
        Peer silent(Peer::Mode::Silent, v1.pkg);
        AgentConfig config = machine(fixture, "c");

        config.nearby.from =
        {
            "http://127.0.0.1:1", missing.url(), wrong.url(), longer.url(), away.url(), silent.url()
        };

        site.joined(config);

        TestEngine engine(config);

        REQUIRE_MESSAGE(engine.start(&why), why.c_str());
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        UPDRAFT_COMPARE(readAll(fixture.root + "/home-c/acme/bin/app.txt"), std::string("one"));
        UPDRAFT_COMPARE(downloads(fixture, "1.0.0"), std::size_t(1));
        UPDRAFT_COMPARE(target.asked().size(), std::size_t(0)); // a redirect is not followed

        for (Peer* p : { &missing, &wrong, &longer, &away, &silent })
        {
            const auto asked = p->asked();

            UPDRAFT_COMPARE(asked.size(), std::size_t(1)); // one attempt each
            UPDRAFT_COMPARE(asked[0].target, "/package/" + v1.sha);

            for (const char* h : { "cookie", "range", "x-github-api-version" })
            {
                REQUIRE_MESSAGE(asked[0].header(h).empty(), h);
            }

            REQUIRE(asked[0].header("authorization").starts_with("Updraft-Nearby ")); // no token of anything else
        }

        REQUIRE_MESSAGE(Text::contains(said(engine), "not from a machine nearby"), said(engine).c_str());
        UPDRAFT_COMPARE(leftovers(config.stateDir + "/cache"), std::vector<std::string>{});
    }

    void aMangledPass()
    {
        ::updraft::test::Random rng(0x9A55);
        Site site;
        const std::string path = "/package/" + std::string(64, 'a');
        const std::string good = site.pass(path);
        const auto now = base::Time::now();

        REQUIRE(NearbyPass::problem(good, path, site.f.fleet.file, now).empty());

        for (int i = 0; i < kTextIters; ++i)
        {
            const std::string bad = mutate(rng, good);

            REQUIRE((bad == good || !NearbyPass::problem(bad, path, site.f.fleet.file, now).empty()));
        }
    }

    // Only a machine of the same fleet is given anything, and only what it signed for.
    void strangersGetNothing()
    {
        Site site;
        Fixture& fixture = site.f;
        auto& fleet = fixture.fleet;
        const auto now = base::Time::now();
        const std::string path = "/package/" + std::string(64, 'a');
        const std::string id(32, 'd');
        const auto key = base::Crypto::generateKeyPair();
        const auto other = base::Crypto::generateKeyPair();
        const auto mine = site.certificate(id, key);

        const auto says = [&](const std::string& header, base::TimePoint at)
        {
            return NearbyPass::problem(header, path, fleet.file, at);
        };

        const std::string good = Site::pass(mine, key.secretKey, path, now);

        UPDRAFT_COMPARE(says(good, now), std::string());
        UPDRAFT_COMPARE(says(good, now + std::chrono::minutes(9)), std::string());

        const auto refused = [&](const std::string& header, const std::string& part, base::TimePoint at)
        {
            const std::string why = says(header, at);

            REQUIRE_MESSAGE(Text::contains(why, part), (header.substr(0, 60) + ": " + why));
        };

        refused(good, "clock", now + std::chrono::minutes(11));
        refused(good, "clock", now - std::chrono::minutes(3 + 8));
        refused(Site::pass(mine, other.secretKey, path, now), "the key of its certificate", now);
        refused(Site::pass(mine, key.secretKey, path + "b", now), "the key of its certificate",
                now); // signed for another package

        for (const std::string& bad :
             {
                 std::string(), std::string("Bearer admin"), std::string("Updraft-Nearby "), good + ".x",
                 good.substr(0, good.size() - 4), "Updraft-Nearby " + std::string(9000, 'A')
             })
        {
            REQUIRE_MESSAGE(!says(bad, now).empty(), bad.substr(0, 60));
        }

        // who else has a certificate: a person, the server itself, a machine of another fleet, and one whose
        // certificate has ended
        const std::string alex = fleet.person("alex", {});

        refused(Site::pass(*certs::Certificate::parse(fleet.account("alex").certificates[0].x509, nullptr), alex, path,
                           now),
                "not from this fleet", now);
        refused(Site::pass(*certs::Certificate::parse(fleet.account("server-1").certificates[0].x509, nullptr),
                           site.server, path, now),
                "not from this fleet", now);

        Site elsewhere;

        refused(Site::pass(elsewhere.certificate(id, key), key.secretKey, path, now), "not from this fleet", now);

        const auto later = now + std::chrono::hours(48);

        refused(Site::pass(site.certificate(id, key, std::chrono::hours(24)), key.secretKey, path, later),
                "not from this fleet", later);

        // the server was thrown out, and what it issued with it
        TrustFile without = fleet.file;

        const auto hasId = [](const Account& a)
        {
            return a.id == "server-1";
        };

        std::erase_if(without.accounts, hasId);
        REQUIRE(Text::contains(NearbyPass::problem(good, path, without, now), "not from this fleet"));

        TrustFile limited = fleet.file;

        for (Account& a : limited.accounts)
        {
            if (a.id == "server-1")
            {
                a.allMachines = false;
                a.machines = { std::string(32, 'e') };
            }
        }

        REQUIRE(!NearbyPass::problem(good, path, limited, now).empty());

        // over the network: nothing for who does not say, and nothing before the machine knows its fleet
        ::updraft::test::TestLoop::install();

        NearbyConfig config;
        config.serve = true;
        config.bind = "127.0.0.1";
        config.port = 0;
        const auto log = [](const std::string&, const std::string&) {};
        NearbyServer server(::updraft::test::TestLoop::loop(), config, log);

        server.start({});

        const std::string base = "http://127.0.0.1:" + std::to_string(server.port());

        UPDRAFT_COMPARE(site.ask("GET", base, path).status, 403);
        server.believe(fleet.file);
        UPDRAFT_COMPARE(site.ask("GET", base, path).status, 404); // let in; there is no such package
        UPDRAFT_COMPARE(Site::raw("GET", base, path, {}).status, 403);

        // without a certificate nobody nearby is asked
        REQUIRE(fixture.init());

        AgentConfig alone = machine(fixture, "alone");
        std::string why;

        fixture.publish("1.0.0", fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
        fixture.setPolicy(1, "1.0.0");

        Peer peer(Peer::Mode::Missing);

        alone.nearby.from = { peer.url() };

        TestEngine engine(alone);

        REQUIRE_MESSAGE(engine.start(&why), why);
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        UPDRAFT_COMPARE(peer.asked().size(), std::size_t(0));
        REQUIRE(Text::contains(said(engine), "no certificate of its fleet server"));
    }

    void aCrawlingPeerIsLeftAndNoProxyIsAsked()
    {
        ::updraft::test::TempDir dir;
        const std::string bytes(200'000, 'p');
        Peer crawl(Peer::Mode::Crawl, bytes);
        Peer good(Peer::Mode::Good, bytes);

        ::updraft::test::TestLoop::install();

        io::CurlHttpClient http(::updraft::test::TestLoop::loop());
        Peer proxy(Peer::Mode::Missing);
        const auto proxyUrl = base::Url::parse(proxy.url());
        io::Proxy through;
        through.host = proxyUrl->host();
        through.port = std::uint16_t(proxyUrl->port());

        http.setProxy(through);

        std::string from;
        std::string gaveUp;
        NearbyFetch::Events ev;

        ev.done = [&](const std::string& peer)
        {
            from = peer;
        };

        ev.gaveUp = [&](const std::string& why)
        {
            gaveUp = why;
        };

        const auto pass = [](const std::string&)
        {
            return std::string("Updraft-Nearby x");
        };

        NearbyFetch fetch(http, ::updraft::test::TestLoop::loop(), { crawl.url(), good.url() }, pass, ev);

        fetch.setLimits({ 5000, 300, 64 * 1024 });

        const NearbyFetch::Package package
        {
            base::Crypto::sha256Hex(bytes),
            std::int64_t(bytes.size()),
            dir.filePath("p.upkg")
        };

        fetch.start(package);
        UPDRAFT_TRY(!from.empty() || !gaveUp.empty(), 10000);
        UPDRAFT_COMPARE(from, good.url());
        REQUIRE(readAll(package.dest) == bytes);
        UPDRAFT_COMPARE(proxy.asked().size(), std::size_t(0));
        UPDRAFT_COMPARE(leftovers(dir.path()), std::vector<std::string>{});

        // called off half way: no event, nothing left behind
        from.clear();
        base::Fs::remove(package.dest);

        const auto wrongAuthorization = [](const std::string&)
        {
            return std::string("Updraft-Nearby x");
        };

        NearbyFetch slow(http, ::updraft::test::TestLoop::loop(), { crawl.url() }, wrongAuthorization, ev);

        slow.start(package);
        UPDRAFT_TRY(crawl.asked().size() == 2, 5000);
        slow.cancel();
        REQUIRE(!slow.active());

        const auto done = []
        {
            return false;
        };

        (void)::updraft::test::Wait::waitFor(done, 200);
        REQUIRE((from.empty() && gaveUp.empty()));
        UPDRAFT_COMPARE(leftovers(dir.path()), std::vector<std::string>{});
    }

    void vendorInstallersAreNotOffered()
    {
        ::updraft::test::TempDir dir;
        const std::string vendor = dir.filePath("vendor-1.0-x.upkg");

        REQUIRE(writeFile(vendor, "MZ a vendor's setup program"));
        ::updraft::test::TestLoop::install();

        NearbyConfig config;
        config.serve = true;
        config.bind = "127.0.0.1";
        config.port = 0;
        std::vector<std::string> lines;

        const auto log = [&](const std::string&, const std::string& l)
        {
            lines.push_back(l);
        };

        NearbyServer server(::updraft::test::TestLoop::loop(), config, log);
        Site site;

        server.believe(site.f.fleet.file);
        server.start({ vendor });

        const std::string base = "http://127.0.0.1:" + std::to_string(server.port());

        const auto done = []
        {
            return false;
        };

        (void)::updraft::test::Wait::waitFor(done, 300);
        UPDRAFT_COMPARE(
            site.ask("GET", base, "/package/" + base::Crypto::sha256Hex("MZ a vendor's setup program")).status, 404);

        // an address this machine does not have is said once
        config.bind = "192.0.2.77";

        const auto keepLine = [&](const std::string&, const std::string& l)
        {
            lines.push_back(l);
        };

        NearbyServer off(::updraft::test::TestLoop::loop(), config, keepLine);

        off.start({});
        UPDRAFT_COMPARE(off.port(), std::uint16_t(0));
        REQUIRE_MESSAGE(Text::contains(lines.back(), "cannot serve packages on 192.0.2.77"), lines.back().c_str());
    }
};

UPDRAFT_CASE(TstNearby, theOwnerNamesAddresses)
UPDRAFT_CASE(TstNearby, onlyOneMachineAtTheSiteDownloads)
UPDRAFT_CASE(TstNearby, strangersGetNothing)
UPDRAFT_CASE(TstNearby, aMangledPass)
UPDRAFT_CASE(TstNearby, aBadPeerNeitherChangesNorStopsAnUpdate)
UPDRAFT_CASE(TstNearby, aCrawlingPeerIsLeftAndNoProxyIsAsked)
UPDRAFT_CASE(TstNearby, vendorInstallersAreNotOffered)
