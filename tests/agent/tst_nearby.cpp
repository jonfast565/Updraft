// Packages from a machine nearby: what the owner may configure, what the sharing machine gives out, and that a peer that
// lies, stalls or sends somewhere else never changes or stops an update.
#include "RootText.h"
#include "AgentFixture.h"

#include "ContainerOps.h"
#include "Fetch.h"
#include "Joined.h"
#include "TestHttpServer.h"
#include "Utility.h"
#include "updraft/agent/NearbyPass.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"

#include "../fuzz/FuzzSupport.h"

#include <set>

using namespace updraft;
using namespace updraft::agent;
using updraft::base::Json;
using updraft::base::Text;
using updraft::test::TestHttpServer;

namespace
{

// A peer that misbehaves in one way, and remembers what it was asked and with which headers.
class Peer
{
public:
    enum class Mode
    {
        Missing,
        WrongBytes,
        TooLong,
        Redirect,
        Silent,
        Crawl,
        Good
    };

    explicit Peer(Mode m, std::string bytes = {}, std::string elsewhere = {})
        : m_mode(m),
          m_bytes(std::move(bytes)),
          m_elsewhere(std::move(elsewhere))
    {
        REQUIRE(m_server.start());
    }

    std::string url() const
    {
        const std::string u = m_server.baseUrl();
        return u.substr(0, u.size() - 1);
    }

    std::vector<TestHttpServer::Request> asked()
    {
        const std::lock_guard g(m_server.mutex());
        return m_asked;
    }

private:
    using Conn = std::shared_ptr<TestHttpServer::Connection>;

    void answer(const Conn& c, const TestHttpServer::Request& q)
    {
        m_asked.push_back(q);
        const auto send =
            [&](int status, const std::string& headers, std::size_t length, std::string_view body, bool close)
        {
            c->write(TestHttpServer::statusLine(status) + headers + "Content-Length: " + std::to_string(length) +
                     "\r\nConnection: close\r\n\r\n" + std::string(body));

            if (close)
            {
                c->close();
            }
        };

        switch (m_mode)
        {
        case Mode::Missing:
            return send(404, "", 0, "", true);
        case Mode::WrongBytes:
            return send(200, "", m_bytes.size(), std::string(m_bytes.size(), 'x'), true);
        case Mode::TooLong:
            return send(200, "", m_bytes.size() + 7, m_bytes + "trailer", true);
        case Mode::Redirect:
            return send(302, "Location: " + m_elsewhere + "/package/x\r\n", 0, "", true);
        case Mode::Silent:
            return send(200, "", m_bytes.size(), m_bytes.substr(0, m_bytes.size() / 2), false); // half, then nothing
        case Mode::Crawl:
            send(200, "", m_bytes.size(), "", false);
            return drip(c, 0);
        case Mode::Good:
            return send(200, "", m_bytes.size(), m_bytes, true);
        }
    }

    void drip(const Conn& c, std::size_t at)
    {
        if (!c->isOpen() || at >= m_bytes.size())
        {
            return;
        }

        c->write(std::string_view(m_bytes).substr(at, 1));
        c->after(std::chrono::milliseconds(20),
                 [this, weak = std::weak_ptr(c), at]
                 {
                     if (const auto conn = weak.lock())
                     {
                         drip(conn, at + 1);
                     }
                 });
    }

    Mode m_mode;
    std::string m_bytes, m_elsewhere;
    std::vector<TestHttpServer::Request> m_asked;
    TestHttpServer m_server
    {
        [this](const Conn& c, const TestHttpServer::Request& q)
        {
            answer(c, q);
        }
    };
};

std::string said(AgentEngine& e)
{
    std::string all;

    for (const Json& v : e.history(100))
    {
        all += v["message"].asString() + "\n";
    }

    return all;
}

} // namespace

// A site of a fleet whose server gives machines their certificates.
struct Site
{
    Fixture f;
    std::string server = f.fleet.service("server-1", { Right::kPolicy });
    std::map<std::string, base::Crypto::KeyPair> keys;

    // It joined: its key and certificate are in its state folder.
    void joined(const AgentConfig& c)
    {
        const std::string id = Fixture::machineHash(c);
        std::string why;
        const auto key = keys.try_emplace(id, base::Crypto::generateKeyPair()).first->second;
        const auto me = test::Joined::in(c.stateDir, id, key);
        REQUIRE_MESSAGE(me->keepCertificate(base::Crypto::toBase64(certificate(id, key).der()), &why), why);
    }

    certs::Certificate certificate(const std::string& id, const base::Crypto::KeyPair& key,
                                   std::chrono::hours days = 60 * test::TestFleet::kDay)
    {
        return f.fleet.machine("server-1", server, id, key.publicKey, days);
    }

    static std::string pass(const certs::Certificate& c, const std::string& secret, const std::string& path,
                            base::TimePoint now = base::Time::now())
    {
        return NearbyPass::header(c.der(), path, now,
                                  [&](std::string_view t)
                                  {
                                      return Signature::make(DocumentKind::Nearby, t, secret)->signature;
                                  });
    }

    // What any machine of this fleet would send.
    std::string pass(const std::string& path)
    {
        const auto key = base::Crypto::generateKeyPair();
        return pass(certificate(std::string(32, 'd'), key), key.secretKey, path);
    }

    test::Fetch::Answer ask(const std::string& method, const std::string& base, const std::string& path,
                            const std::string& body = {})
    {
        return raw(method, base, path, pass(path), body);
    }

    static test::Fetch::Answer raw(const std::string& method, const std::string& base, const std::string& path,
                                   const std::string& authorization, const std::string& body = {})
    {
        io::HttpRequest r;
        r.method = method;
        r.url = base + path;
        r.body = body;

        if (!authorization.empty())
        {
            r.setHeader("Authorization", authorization);
        }

        return test::Fetch::run(std::move(r));
    }
};

class TstNearby
{
    // A second machine at the same site: a state folder and a home of its own.
    static AgentConfig machine(const Fixture& f, const std::string& name)
    {
        AgentConfig c = f.config();
        c.stateDir = f.root + "/state-" + name;
        c.machineId = name;
        c.system.home = f.root + "/home-" + name;
        return c;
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
            if (const std::string n = e.path().filename().string();
                n.find("nearby") != std::string::npos || n.ends_with(".part"))
            {
                out.push_back(n);
            }
        }

        return out;
    }

public:
    void theOwnerNamesAddresses()
    {
        const auto read = [](const std::string& json, std::string* why)
        {
            NearbyConfig c;
            const bool ok = NearbyConfig::read(*Json::parse(json), &c, why);
            return ok ? std::optional(c) : std::nullopt;
        };

        std::string why;
        const auto c = read(
            R"({"serve":{"enabled":true,"bind":"10.0.0.5"},"from":["http://10.0.0.5:8071/","http://10.0.0.5:8071","https://cache.example"]})",
            &why);
        REQUIRE_MESSAGE(c, why.c_str());
        UPDRAFT_COMPARE(c->port, std::uint16_t(8071));
        UPDRAFT_COMPARE(c->from, (std::vector<std::string>{ "http://10.0.0.5:8071", "https://cache.example" }));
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
        Fixture& f = site.f;
        REQUIRE(f.init());
        std::string why;
        const auto v1 =
            f.makePackage("1.0.0", { { "app.txt", "one" }, { "big.bin", std::string(700'000, 'b') } }, &why);
        REQUIRE_MESSAGE(!v1.pkg.empty(), why.c_str());
        f.publish("1.0.0", v1);
        f.setPolicy(1, "1.0.0");
        AgentConfig ca = machine(f, "a");
        ca.nearby.serve = true;
        ca.nearby.bind = "127.0.0.1";
        ca.nearby.port = 0;
        site.joined(ca);

        std::uint16_t port = 0;
        {
            TestEngine a(ca);
            REQUIRE_MESSAGE(a.start(&why), why.c_str());
            REQUIRE(runUntilIdle(a));
            UPDRAFT_COMPARE(f.installed(a.db()), std::string("1.0.0"));
            UPDRAFT_COMPARE(downloads(f, "1.0.0"), std::size_t(1));
            port = a.nearbyServer()->port();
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
            UPDRAFT_TRY_COMPARE(a.nearbyServer()->transfers(), 0, 5000); // every answer gave its place back
        }

        // The sharing machine restarted: what is in its cache is offered again. The other one takes it from there.
        TestEngine a(ca);
        REQUIRE_MESSAGE(a.start(&why), why.c_str());
        const std::string base = "http://127.0.0.1:" + std::to_string(a.nearbyServer()->port());
        UPDRAFT_TRY(site.ask("HEAD", base, "/package/" + v1.sha).status == 200, 10000);
        AgentConfig cb = machine(f, "b");
        cb.nearby.from = { base };
        site.joined(cb);
        TestEngine b(cb);
        REQUIRE_MESSAGE(b.start(&why), why.c_str());
        REQUIRE(runUntilIdle(b));
        UPDRAFT_COMPARE(f.installed(b.db()), std::string("1.0.0"));
        UPDRAFT_COMPARE(downloads(f, "1.0.0"), std::size_t(1)); // still only the first machine's
        REQUIRE_MESSAGE(Text::contains(said(b), "package downloaded from " + base), said(b).c_str());
        UPDRAFT_COMPARE(leftovers(cb.stateDir + "/cache"), std::vector<std::string>{});
        // pruned from the cache: gone from here
        ::updraft::test::Dir(ca.stateDir + "/cache").removeRecursively();
        UPDRAFT_COMPARE(site.ask("GET", base, "/package/" + v1.sha).status, 404);
    }

    void aBadPeerNeitherChangesNorStopsAnUpdate()
    {
        Site site;
        Fixture& f = site.f;
        REQUIRE(f.init());
        std::string why;
        const auto v1 = f.makePackage("1.0.0", { { "app.txt", "one" } }, &why);
        REQUIRE_MESSAGE(!v1.pkg.empty(), why.c_str());
        f.publish("1.0.0", v1);
        f.setPolicy(1, "1.0.0");
        Peer target(Peer::Mode::Good, v1.pkg); // where the redirecting one points
        Peer missing(Peer::Mode::Missing), wrong(Peer::Mode::WrongBytes, v1.pkg), longer(Peer::Mode::TooLong, v1.pkg),
            away(Peer::Mode::Redirect, {}, target.url()), silent(Peer::Mode::Silent, v1.pkg);
        AgentConfig c = machine(f, "c");
        c.nearby.from = { "http://127.0.0.1:1", missing.url(), wrong.url(), longer.url(), away.url(), silent.url() };
        site.joined(c);
        TestEngine e(c);
        REQUIRE_MESSAGE(e.start(&why), why.c_str());
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));
        UPDRAFT_COMPARE(readAll(f.root + "/home-c/acme/bin/app.txt"), std::string("one"));
        UPDRAFT_COMPARE(downloads(f, "1.0.0"), std::size_t(1));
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

        REQUIRE_MESSAGE(Text::contains(said(e), "not from a machine nearby"), said(e).c_str());
        UPDRAFT_COMPARE(leftovers(c.stateDir + "/cache"), std::vector<std::string>{});
    }

    void aMangledPass()
    {
        ::updraft::test::Random rng(0x9A55);
        Site site;
        const std::string path = "/package/" + std::string(64, 'a'), good = site.pass(path);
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
        Fixture& f = site.f;
        auto& fleet = f.fleet;
        const auto now = base::Time::now();
        const std::string path = "/package/" + std::string(64, 'a'), id(32, 'd');
        const auto key = base::Crypto::generateKeyPair(), other = base::Crypto::generateKeyPair();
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

        // who else has a certificate: a person, the server itself, a machine of another fleet, and one whose certificate has ended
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
        std::erase_if(without.accounts,
                      [](const Account& a)
                      {
                          return a.id == "server-1";
                      });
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
        NearbyConfig c;
        c.serve = true;
        c.bind = "127.0.0.1";
        c.port = 0;
        NearbyServer s(::updraft::test::TestLoop::loop(), c, [](const std::string&, const std::string&) {});
        s.start({});
        const std::string base = "http://127.0.0.1:" + std::to_string(s.port());
        UPDRAFT_COMPARE(site.ask("GET", base, path).status, 403);
        s.believe(fleet.file);
        UPDRAFT_COMPARE(site.ask("GET", base, path).status, 404); // let in; there is no such package
        UPDRAFT_COMPARE(Site::raw("GET", base, path, {}).status, 403);
        // without a certificate nobody nearby is asked
        REQUIRE(f.init());
        AgentConfig alone = machine(f, "alone");
        std::string why;
        f.publish("1.0.0", f.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
        f.setPolicy(1, "1.0.0");
        Peer peer(Peer::Mode::Missing);
        alone.nearby.from = { peer.url() };
        TestEngine e(alone);
        REQUIRE_MESSAGE(e.start(&why), why);
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));
        UPDRAFT_COMPARE(peer.asked().size(), std::size_t(0));
        REQUIRE(Text::contains(said(e), "no certificate of its fleet server"));
    }

    void aCrawlingPeerIsLeftAndNoProxyIsAsked()
    {
        ::updraft::test::TempDir dir;
        const std::string bytes(200'000, 'p');
        Peer crawl(Peer::Mode::Crawl, bytes), good(Peer::Mode::Good, bytes);
        ::updraft::test::TestLoop::install();
        io::CurlHttpClient http(::updraft::test::TestLoop::loop());
        Peer proxy(Peer::Mode::Missing);
        const auto proxyUrl = base::Url::parse(proxy.url());
        io::Proxy through;
        through.host = proxyUrl->host();
        through.port = std::uint16_t(proxyUrl->port());
        http.setProxy(through);
        std::string from, gaveUp;
        NearbyFetch::Events ev;
        ev.done = [&](const std::string& peer)
        {
            from = peer;
        };

        ev.gaveUp = [&](const std::string& why)
        {
            gaveUp = why;
        };

        NearbyFetch fetch(
            http, ::updraft::test::TestLoop::loop(), { crawl.url(), good.url() },
            [](const std::string&)
            {
                return std::string("Updraft-Nearby x");
            },
            ev);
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
        NearbyFetch slow(
            http, ::updraft::test::TestLoop::loop(), { crawl.url() },
            [](const std::string&)
            {
                return std::string("Updraft-Nearby x");
            },
            ev);
        slow.start(package);
        UPDRAFT_TRY(crawl.asked().size() == 2, 5000);
        slow.cancel();
        REQUIRE(!slow.active());
        (void)::updraft::test::Wait::waitFor(
            []
            {
                return false;
            },
            200);
        REQUIRE((from.empty() && gaveUp.empty()));
        UPDRAFT_COMPARE(leftovers(dir.path()), std::vector<std::string>{});
    }

    void vendorInstallersAreNotOffered()
    {
        ::updraft::test::TempDir dir;
        const std::string vendor = dir.filePath("vendor-1.0-x.upkg");
        REQUIRE(writeFile(vendor, "MZ a vendor's setup program"));
        ::updraft::test::TestLoop::install();
        NearbyConfig c;
        c.serve = true;
        c.bind = "127.0.0.1";
        c.port = 0;
        std::vector<std::string> lines;
        NearbyServer s(::updraft::test::TestLoop::loop(), c,
                       [&](const std::string&, const std::string& l)
                       {
                           lines.push_back(l);
                       });
        Site site;
        s.believe(site.f.fleet.file);
        s.start({ vendor });
        const std::string base = "http://127.0.0.1:" + std::to_string(s.port());
        (void)::updraft::test::Wait::waitFor(
            []
            {
                return false;
            },
            300);
        UPDRAFT_COMPARE(
            site.ask("GET", base, "/package/" + base::Crypto::sha256Hex("MZ a vendor's setup program")).status, 404);
        // an address this machine does not have is said once
        c.bind = "192.0.2.77";
        NearbyServer off(::updraft::test::TestLoop::loop(), c,
                         [&](const std::string&, const std::string& l)
                         {
                             lines.push_back(l);
                         });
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
