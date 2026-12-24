// One signing key after another, end to end: an agent follows its publisher's keys, keeps its name, and forgets nothing.
#include "AgentFixture.h"
#include "../support/FleetServerTest.h"
#include "KeyLine.h"
#include "Fetch.h"

#include "updraft/agent/KeyKeeper.h"
#include "updraft/keys/KeyBackup.h"
#include "updraft/rotation/KeyRotation.h"

#include <functional>
#include <memory>

using base::Json;
using test::KeyLine;

namespace {

struct Machine {
    Fixture f;
    KeyLine line{4};
    AgentConfig cfg;
    std::unique_ptr<TestEngine> engine;

    bool init()
    {
        if (!f.init()) return false;
        f.keys = line.keys[0];
        cfg = f.config();
        std::string why;
        for (const char *v : {"1.0.0", "2.0.0", "3.0.0"}) {
            packages[v] = f.makePackage(v, {{"app.txt", v}}, &why);
            REQUIRE_MESSAGE(why.empty(), why);
        }
        return true;
    }
    std::map<std::string, Published> packages;

    void start()
    {
        engine.reset();
        engine = std::make_unique<TestEngine>(cfg);
        std::string err;
        REQUIRE_MESSAGE(engine->start(&err), err);
    }
    void keysFile() { f.gh.setFile("acme", "policy", "keys.json", line.file()); }
    std::string installed() { return f.installed(engine->db()); }
    std::string manifestHash(const std::string &version) { return base::Crypto::sha256Hex(f.manifests.at(version)); }
};

std::int64_t asked(Machine &m) { return std::int64_t(m.f.gh.requestsMatching("/repos/acme/policy/contents/keys.json").size()); }

} // namespace

class TstTwoKeys {
public:
    void aWholeRotation()
    {
        Machine m;
        REQUIRE(m.init());
        m.f.publish("1.0.0", m.packages["1.0.0"]);
        m.f.setPolicy(1, "1.0.0");
        m.start();
        const std::string id = m.engine->machineHash();
        REQUIRE(runUntilIdle(*m.engine));
        UPDRAFT_COMPARE(m.installed(), std::string("1.0.0"));

        // introduced while the policy stays as it was
        m.line.add(0, 1);
        m.keysFile();
        m.engine->db().setSetting("trust.absent", {});   // a day later
        REQUIRE(runUntilIdle(*m.engine));
        UPDRAFT_COMPARE(m.engine->trustedKeys().publisher().size(), std::size_t(2));

        // everything is signed with the second
        m.f.publish("2.0.0", m.packages["2.0.0"], false, m.line.secret(1));
        m.f.setPolicy(2, "2.0.0", {}, {}, m.line.secret(1));
        REQUIRE(runUntilIdle(*m.engine));
        UPDRAFT_COMPARE(m.installed(), std::string("2.0.0"));

        // the first one goes; what it signed as a release stays good
        m.line.retire(1, 0, {m.manifestHash("1.0.0")});
        m.keysFile();
        REQUIRE(runUntilIdle(*m.engine));
        UPDRAFT_COMPARE(m.engine->trustedKeys().publisher().size(), std::size_t(1));
        m.f.setPolicy(3, "3.0.0");   // with the retired key
        REQUIRE(runUntilIdle(*m.engine));
        REQUIRE((m.engine->db().currentPolicySerial() == 2 && m.installed() == "2.0.0"));

        m.start();   // it is remembered, and the machine is the same one
        UPDRAFT_COMPARE(m.engine->machineHash(), id);
        UPDRAFT_COMPARE(m.engine->trustedKeys().publisher().size(), std::size_t(1));
        m.f.setPolicy(4, "1.0.0", {}, {"2.0.0"}, m.line.secret(1));
        base::Fs::removeTree(m.cfg.stateDir + "/cache");   // so that the old release comes from its server again
        base::Fs::makeDirs(m.cfg.stateDir + "/cache");
        REQUIRE(runUntilIdle(*m.engine));
        UPDRAFT_COMPARE(m.installed(), std::string("1.0.0"));
    }

    // It slept through two rotations: the policy's signature is what tells it to look again.
    void aMachineThatWasOff()
    {
        Machine m;
        REQUIRE(m.init());
        m.f.publish("1.0.0", m.packages["1.0.0"]);
        m.f.setPolicy(1, "1.0.0");
        m.start();
        REQUIRE(runUntilIdle(*m.engine));
        const auto before = asked(m);
        REQUIRE(runUntilIdle(*m.engine));
        UPDRAFT_COMPARE(asked(m), before);   // there was none: not asked at every check

        m.line.add(0, 1);
        m.line.retire(1, 0, {m.manifestHash("1.0.0")});
        m.line.add(1, 2);
        m.line.retire(2, 1);
        m.keysFile();
        m.f.publish("3.0.0", m.packages["3.0.0"], false, m.line.secret(2));
        m.f.setPolicy(2, "3.0.0", {}, {}, m.line.secret(2));
        REQUIRE(runUntilIdle(*m.engine));
        UPDRAFT_COMPARE(m.installed(), std::string("3.0.0"));
        UPDRAFT_COMPARE(m.engine->trustedKeys().sequence(), std::int64_t(4));
    }

    void whatItDoesNotFollow()
    {
        Machine m;
        REQUIRE(m.init());
        m.f.publish("1.0.0", m.packages["1.0.0"]);
        m.f.publish("2.0.0", m.packages["2.0.0"], false, m.line.secret(1));
        m.f.setPolicy(1, "1.0.0");
        m.f.gh.setFile("acme", "policy", "keys.json", "{\"format\":1");
        m.start();
        REQUIRE(runUntilIdle(*m.engine));
        UPDRAFT_COMPARE(m.installed(), std::string("1.0.0"));   // a broken keys.json stops nothing that was good

        KeyLine rival = m.line;
        rival.add(0, 3);
        m.line.add(0, 1);
        m.keysFile();
        REQUIRE(runUntilIdle(*m.engine));
        m.f.gh.setFile("acme", "policy", "keys.json", rival.file());
        m.f.setPolicy(2, "2.0.0", {}, {}, m.line.secret(3));
        REQUIRE(runUntilIdle(*m.engine));
        REQUIRE((m.engine->db().currentPolicySerial() == 1 && m.installed() == "1.0.0"));
        UPDRAFT_COMPARE(m.engine->trustedKeys().sequence(), std::int64_t(1));

        // a damaged record trusts nobody, and above all not the configured key again
        m.engine->db().setSetting("trust.keys", "{");
        m.start();
        m.f.setPolicy(3, "2.0.0");
        REQUIRE(runUntilIdle(*m.engine));
        REQUIRE((m.engine->db().currentPolicySerial() == 1 && m.installed() == "1.0.0"));
        REQUIRE(m.engine->trustedKeys().publisher().empty());
    }

    // The update source has no keys.json, the fleet server does; the command that needs it comes in the same answer.
    void theFleetServerHandsItOver()
    {
        Machine m;
        REQUIRE(m.init());
        test::TempDir updates;
        m.line.add(0, 1);
        m.line.retire(1, 0);
        writeFile(updates.filePath("keys.json"), m.line.file());
        FleetServer::Options o;
        o.adminToken = "admin";
        o.updates.folder = updates.path();
        FleetServer server(o);
        std::string err;
        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), err);
        m.cfg.report.url = "http://127.0.0.1:" + std::to_string(server.port()) + "/v1/report";
        m.cfg.report.commands = true;
        m.cfg.report.state = true;
        m.f.publish("1.0.0", m.packages["1.0.0"]);
        m.f.setPolicy(1, "1.0.0");
        m.start();
        const std::string id = m.engine->machineHash();
        const auto machine = [&] {
            const auto a = test::Fetch::run("GET", "http://127.0.0.1:" + std::to_string(server.port()) + "/admin/machines", "admin", {});
            const Json all = Json::parse(a.body).value_or(Json());
            for (const Json &one : all["machines"].array()) if (one["id"].asString() == id) return one;
            return Json();
        };
        REQUIRE(runUntilIdle(*m.engine));
        REQUIRE(test::Wait::waitFor([&] { return machine()["trust"]["sequence"].integer() == 2; }, 15000));
        const Json t = machine()["trust"];
        UPDRAFT_COMPARE(t["publisher"].size(), std::size_t(1));
        UPDRAFT_COMPARE(t["publisher"][0].asString(), fleet::KeyFingerprint::of(m.line.pub(1)));
        REQUIRE(!base::Text::contains(t.dump(), m.line.text(1)));   // fingerprints, not keys
        UPDRAFT_COMPARE(m.engine->machineHash(), id);
    }

    // The whole of it with nothing pretended but GitHub: three agents, one of them switched off, their fleet server, and the console's side.
    void aRotationOfARealFleet()
    {
        Machine m;
        REQUIRE(m.init());
        m.f.gh.requiredToken = "t0k";
        FleetServer::Options o;
        o.adminToken = "admin";
        FleetServer server(o);
        std::string err;
        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), err);
        const std::string url = "http://127.0.0.1:" + std::to_string(server.port());
        m.cfg.report.url = url + "/v1/report";
        m.f.publish("1.0.0", m.packages["1.0.0"]);
        m.f.setPolicy(1, "1.0.0");
        std::vector<std::unique_ptr<TestEngine>> agents;
        std::vector<AgentConfig> configs;
        for (int i = 0; i < 3; ++i) {
            AgentConfig c = m.cfg;
            c.machineId = "machine-" + std::to_string(i);
            c.stateDir = m.f.root + "/state-" + std::to_string(i);
            for (ProductConfig &p : c.products) p.installDir = m.f.root + "/installed-" + std::to_string(i);
            configs.push_back(c);
            agents.push_back(std::make_unique<TestEngine>(c));
            REQUIRE_MESSAGE(agents.back()->start(&err), err);
            REQUIRE(runUntilIdle(*agents.back()));
        }
        const auto machines = [&] { return rotation::KeyRotation::Fleet{url, Json::parse(test::Fetch::run("GET", url + "/admin/machines", "admin", {}).body).value_or(Json())["machines"]}; };
        REQUIRE(test::Wait::waitFor([&] { return machines().machines.size() == 3; }, 15000));

        struct Store final : secret_store::MemoryStore { bool persistent() const override { return true; } };
        keys::KeyRing ring(std::make_shared<Store>(), m.f.root + "/ring.json");
        REQUIRE_MESSAGE(ring.add(m.line.secret(0), keys::Role::Commands, &err), err);
        rotation::KeyRotation r({ring, m.f.root + "/rotation.json", "t0k"});
        rotation::KeyRotation::Setup s;
        s.server = url;
        s.destination.kind = publish::Destination::Kind::GitHub;
        s.destination.repo = "acme/policy";
        s.destination.api = m.f.gh.baseUrl().toString();
        s.repos = {"acme/app"};
        s.recoveryKey = keys::RecoveryCode::publicKey(keys::RecoveryCode::make());
        s.backup = m.f.root + "/keys.backup";
        err = r.setUp(s);
        REQUIRE_MESSAGE(err.empty(), err);
        REQUIRE(r.startNow().empty());

        // until only the one that is off holds it up
        const auto until = [&](rotation::Stage stage, std::size_t holdups) {
            return test::Wait::waitFor([&] {
                for (auto &a : agents) if (a) { a->db().setSetting("trust.absent", {}); if (!runUntilIdle(*a)) return false; }
                const rotation::Status now = r.advance(machines());
                INFO(now.problem);
                REQUIRE(now.problem.empty());
                return now.stage == stage && now.holdups.size() == holdups;
            }, 30000);
        };
        agents[2].reset();
        REQUIRE(until(rotation::Stage::Introducing, 1));
        UPDRAFT_COMPARE(ring.signer(keys::Role::Commands)->publicKey, m.line.pub(0));
        agents[2] = std::make_unique<TestEngine>(configs[2]);
        REQUIRE_MESSAGE(agents[2]->start(&err), err);
        REQUIRE(until(rotation::Stage::Idle, 0));
        const std::string now = ring.signer(keys::Role::Commands)->publicKey;
        REQUIRE(now != m.line.pub(0));
        for (auto &a : agents) {
            a->db().setSetting("trust.absent", {});
            REQUIRE(runUntilIdle(*a));
            REQUIRE(a->trustedKeys().publisher() == std::vector<std::string>{now});
        }

        // a new machine with the old key in its settings still gets the old release
        AgentConfig fresh = configs[0];
        fresh.machineId = "machine-9";
        fresh.stateDir = m.f.root + "/state-9";
        for (ProductConfig &p : fresh.products) p.installDir = m.f.root + "/installed-9";
        TestEngine late(fresh);
        REQUIRE_MESSAGE(late.start(&err), err);
        REQUIRE(runUntilIdle(late));
        UPDRAFT_COMPARE(m.f.installed(late.db()), std::string("1.0.0"));
    }

    // What is wrong with a machine's keys reaches the server, though every check fails, and also after a restart.
    void troubleIsReported()
    {
        Machine m;
        REQUIRE(m.init());
        FleetServer::Options o;
        o.adminToken = "admin";
        FleetServer server(o);
        std::string err;
        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), err);
        const std::string url = "http://127.0.0.1:" + std::to_string(server.port());
        m.cfg.report.url = url + "/v1/report";
        m.f.publish("1.0.0", m.packages["1.0.0"]);
        m.f.setPolicy(1, "1.0.0");
        KeyLine rival = m.line;
        rival.add(0, 3);
        m.line.add(0, 1);
        m.keysFile();
        m.start();
        const auto trust = [&] {
            const auto a = test::Fetch::run("GET", url + "/admin/machines", "admin", {});
            return Json::parse(a.body).value_or(Json())["machines"][0]["trust"];
        };
        const auto says = [&](const std::string &problem) {
            return runUntilIdle(*m.engine) && test::Wait::waitFor([&] { const Json t = trust(); return t.isObject() && t["problem"].asString() == problem; }, 8000);
        };
        REQUIRE(says(""));
        m.f.gh.setFile("acme", "policy", "keys.json", rival.file());
        m.f.setPolicy(2, "1.0.0", {}, {}, m.line.secret(3));   // refused too
        REQUIRE(says("refused"));
        m.start();
        REQUIRE(runUntilIdle(*m.engine));
        test::Wait::wait(300);
        UPDRAFT_COMPARE(trust()["problem"].asString(), std::string("refused"));

        m.engine->db().setSetting("trust.keys", "{");
        m.start();
        REQUIRE(says("damaged"));
        UPDRAFT_COMPARE(trust()["publisher"].size(), std::size_t(0));   // not "trusts the new key"
    }

    // The policy may have any name, this one too: then there is no file of keys.
    void aPolicyCalledKeys()
    {
        Machine m;
        REQUIRE(m.init());
        m.cfg.policyPath = "keys.json";
        m.f.gh.setFile("acme", "policy", "keys.json", R"({"serial":1,"products":{}})");
        m.f.gh.setFile("acme", "policy", "keys.json.sig", m.line.sign("something else", 0));
        m.start();
        REQUIRE(runUntilIdle(*m.engine));
        REQUIRE(!m.engine->db().currentPolicySerial());
    }

    // The updater does not go back to a version of itself that knows only the retired key.
    void anUpdaterThatKnowsNoChains()
    {
        Machine m;
        REQUIRE(m.init());
        StateDb db;
        REQUIRE(db.open(m.f.root + "/keeper.sqlite"));
        KeyKeeper k(db, m.cfg, [](const std::string &, const std::string &) {});
        k.load();
        k.ranAs("0.5.0");
        k.ranAs("0.6.0");
        const auto v = [](const char *t) { return *base::Version::parse(t); };
        REQUIRE(k.downgradeRefusal(v("0.4.0")).empty());   // nothing has changed yet
        m.line.add(0, 1);
        REQUIRE((k.take(m.line.file()) && k.downgradeRefusal(v("0.4.0")).empty()));
        m.line.retire(1, 0);
        REQUIRE(k.take(m.line.file()));
        REQUIRE((!k.downgradeRefusal(v("0.4.0")).empty() && k.downgradeRefusal(v("0.5.0")).empty()));
    }

    // An unlisted old release is refused once its key is retired.
    void aReleaseNobodyVouchedFor()
    {
        Machine m;
        REQUIRE(m.init());
        m.line.add(0, 1);
        m.line.retire(1, 0);
        m.keysFile();
        m.f.publish("1.0.0", m.packages["1.0.0"]);
        m.f.setPolicy(1, "1.0.0", {}, {}, m.line.secret(1));
        m.start();
        REQUIRE(runUntilIdle(*m.engine));
        REQUIRE((m.engine->db().currentPolicySerial() == 1 && m.installed().empty()));
    }

    // The tray app is given what it can check with, whichever of the two keys signed.
    void whatTheTrayAppIsGiven()
    {
        Machine m;
        REQUIRE(m.init());
        m.line.add(0, 1);
        StateDb db;
        REQUIRE(db.open(m.f.root + "/keeper.sqlite"));
        const auto quiet = [](const std::string &, const std::string &) {};
        KeyKeeper k(db, m.cfg, quiet);
        k.load();
        REQUIRE(k.take(m.line.file()));
        for (int i : {0, 1}) UPDRAFT_COMPARE(k.trustFor({false, {{fleet::KeyFingerprint::of(m.line.pub(i)), ""}}})["public_key"].asString(), m.line.text(i));
        UPDRAFT_COMPARE(k.trustFor({false, {{fleet::KeyFingerprint::of(m.line.pub(2)), ""}}})["public_key"].asString(), std::string());
    }

    // What was seen counts only for the keys it was seen with.
    void otherKeysInTheSettings()
    {
        Machine m;
        REQUIRE(m.init());
        StateDb db;
        REQUIRE(db.open(m.f.root + "/keeper.sqlite"));
        const auto quiet = [](const std::string &, const std::string &) {};
        KeyLine other(2);
        other.add(0, 1);
        KeyKeeper first(db, m.cfg, quiet);
        first.load();
        REQUIRE((first.take(other.file()) && !first.seen().empty()));   // somebody else's: nothing learned
        first.setEtag("\"e\"");
        AgentConfig changed = m.cfg;
        changed.publicKey = other.text(0);
        KeyKeeper second(db, changed, quiet);
        second.load();
        REQUIRE((second.seen().empty() && second.etag().empty()));
        REQUIRE(second.take(other.file()));
        UPDRAFT_COMPARE(second.keys().publisher().size(), std::size_t(2));
    }
};

UPDRAFT_CASE(TstTwoKeys, aWholeRotation)
UPDRAFT_CASE(TstTwoKeys, aMachineThatWasOff)
UPDRAFT_CASE(TstTwoKeys, whatItDoesNotFollow)
UPDRAFT_CASE(TstTwoKeys, theFleetServerHandsItOver)
UPDRAFT_CASE(TstTwoKeys, aRotationOfARealFleet)
UPDRAFT_CASE(TstTwoKeys, troubleIsReported)
UPDRAFT_CASE(TstTwoKeys, aPolicyCalledKeys)
UPDRAFT_CASE(TstTwoKeys, anUpdaterThatKnowsNoChains)
UPDRAFT_CASE(TstTwoKeys, aReleaseNobodyVouchedFor)
UPDRAFT_CASE(TstTwoKeys, whatTheTrayAppIsGiven)
UPDRAFT_CASE(TstTwoKeys, otherKeysInTheSettings)
