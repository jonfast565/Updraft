// Whose signatures count, end to end: an agent follows its fleet's trust file, keeps its own name, and forgets nothing.
#include "RootText.h"
#include "AgentFixture.h"
#include "../support/FleetServerTest.h"
#include "Fetch.h"

#include "updraft/agent/TrustKeeper.h"
#include "updraft/fleet/CommandSigner.h"

#include <functional>
#include <map>
#include <memory>

using base::Json;
using test::Operator;
using test::TestFleet;

namespace
{

struct Machine
{
    Fixture f;
    AgentConfig cfg;
    std::unique_ptr<TestEngine> engine;
    std::map<std::string, Published> packages;
    std::vector<Operator> later; // the keys the publisher's account gets one after the other

    bool init()
    {
        if (!f.init())
        {
            return false;
        }

        cfg = f.config();

        std::string why;
        for (const char* v : { "1.0.0", "2.0.0", "3.0.0" })
        {
            packages[v] = f.makePackage(v, { { "app.txt", v } }, &why);
            REQUIRE_MESSAGE(why.empty(), why);
        }

        for (int i = 0; i < 3; ++i)
        {
            later.push_back(Operator::everything());
        }

        return true;
    }

    void start()
    {
        engine.reset();
        engine = std::make_unique<TestEngine>(cfg);
        std::string err;
        REQUIRE_MESSAGE(engine->start(&err), err);
    }

    void check() { REQUIRE(runUntilIdle(*engine)); }

    Account& account() { return f.fleet.account(f.publisher.id()); }

    void certify(const Operator& key) { f.fleet.certify(f.publisher.id(), 3000 * TestFleet::kDay, key.pair); }

    void dropOldest() { account().certificates.erase(account().certificates.begin()); }

    void keep(const std::string& version)
    {
        f.fleet.file.keptReleases.push_back(base::Crypto::sha256Hex(f.manifests.at(version)));
    }

    void publishNext()
    {
        ++f.fleet.file.serial;
        f.publishTrust();
    }

    std::string installed() const { return f.installed(engine->db()); }

    std::int64_t policy() const { return engine->db().currentPolicySerial().value_or(0); }

    std::int64_t trusts() const { return engine->trust().serial(); }

    std::size_t certificates() const { return engine->trust().file()->find(f.publisher.id())->certificates.size(); }
};

struct Server
{
    test::TempDir updates;
    std::unique_ptr<FleetServer> server;

    Server()
    {
        FleetServer::Options o;
        o.adminToken = "admin";
        o.updates.folder = updates.path();
        server = std::make_unique<FleetServer>(o);
        std::string err;
        REQUIRE_MESSAGE(FleetServerTest::start(*server, &err), err);
    }

    std::string url() const { return "http://127.0.0.1:" + std::to_string(server->port()); }

    void has(const TestFleet& fleet) const
    {
        REQUIRE(writeFile(updates.filePath("trust.json"), fleet.json()));
        REQUIRE(writeFile(updates.filePath("trust.json.sig"), fleet.sig()));
    }

    Json trustOf(const std::string& machine) const
    {
        const Json all =
            Json::parse(test::Fetch::run("GET", url() + "/admin/machines", "admin", {}).body).value_or(Json());
        for (const Json& one : all["machines"].array())
        {
            if (one["id"].asString() == machine)
            {
                return one["trust"];
            }
        }

        return Json();
    }
};

} // namespace

class TstTrustFile
{
public:
    // One certificate after another of the same account; the machine keeps its name.
    void anAccountsKeyIsReplaced()
    {
        Machine m;
        REQUIRE(m.init());
        m.f.publish("1.0.0", m.packages["1.0.0"]);
        m.f.setPolicy(1, "1.0.0");
        m.start();
        const std::string id = m.engine->machineHash();
        m.check();
        UPDRAFT_COMPARE(m.installed(), std::string("1.0.0"));

        m.certify(m.later[0]); // known before anything is signed with it
        m.publishNext();
        m.check();
        UPDRAFT_COMPARE(m.certificates(), std::size_t(2));
        m.f.publish("2.0.0", m.packages["2.0.0"], false, m.later[0].pair.secretKey);
        m.f.setPolicy(2, "2.0.0", {}, {}, m.later[0].pair.secretKey);
        m.check();
        UPDRAFT_COMPARE(m.installed(), std::string("2.0.0"));

        // the first one goes; what it signed as a release stays good
        m.dropOldest();
        m.keep("1.0.0");
        m.publishNext();
        m.check();
        UPDRAFT_COMPARE(m.certificates(), std::size_t(1));
        m.f.setPolicy(3, "3.0.0"); // with the old key
        m.check();
        REQUIRE((m.policy() == 2 && m.installed() == "2.0.0"));

        m.start(); // it is remembered, and the machine is the same one
        UPDRAFT_COMPARE(m.engine->machineHash(), id);
        UPDRAFT_COMPARE(m.certificates(), std::size_t(1));
        m.f.setPolicy(4, "1.0.0", {}, { "2.0.0" }, m.later[0].pair.secretKey);
        base::Fs::removeTree(m.cfg.stateDir + "/cache"); // so that the old release comes from its server again
        base::Fs::makeDirs(m.cfg.stateDir + "/cache");
        m.check();
        UPDRAFT_COMPARE(m.installed(), std::string("1.0.0"));
    }

    // It slept through two rotations: the root signs the trust file, so the newest one is all it needs.
    void aMachineThatWasOff()
    {
        Machine m;
        REQUIRE(m.init());
        m.f.publish("1.0.0", m.packages["1.0.0"]);
        m.f.setPolicy(1, "1.0.0");
        m.start();
        m.check();

        for (int i = 0; i < 2; ++i)
        {
            m.certify(m.later[std::size_t(i)]);
            m.dropOldest();
            ++m.f.fleet.file.serial;
        }

        m.f.publish("3.0.0", m.packages["3.0.0"], false, m.later[1].pair.secretKey);
        m.f.setPolicy(2, "3.0.0", {}, {}, m.later[1].pair.secretKey);
        m.check();
        UPDRAFT_COMPARE(m.installed(), std::string("3.0.0"));
        UPDRAFT_COMPARE(m.trusts(), m.f.fleet.file.serial);
    }

    // Set up with nothing but the root: until there is a trust file nothing is taken, not even from who will be an account.
    void aFreshMachineHasOnlyTheRoot()
    {
        Machine m;
        REQUIRE(m.init());
        m.f.publish("1.0.0", m.packages["1.0.0"]);
        m.f.setPolicy(1, "1.0.0");
        m.f.gh.setFile("acme", "policy", "trust.json", "");
        m.start();
        m.check();
        REQUIRE((m.policy() == 0 && m.installed().empty() && m.trusts() == 0));
        REQUIRE_MESSAGE(base::Text::contains(m.engine->status()["lastCheckError"].asString(), "trust file"),
                        m.engine->status()["lastCheckError"].asString());
        m.f.publishTrust();
        m.check();
        UPDRAFT_COMPARE(m.installed(), std::string("1.0.0"));
    }

    // The root signs trust files, and nothing else.
    void theRootApprovesNoPolicyAndNoRelease()
    {
        Machine m;
        REQUIRE(m.init());
        const std::string root = m.f.fleet.rootPair.secretKey;
        m.f.publish("1.0.0", m.packages["1.0.0"], false, root);
        m.f.setPolicy(1, "1.0.0", {}, {}, root);
        m.start();
        m.check();
        UPDRAFT_COMPARE(m.policy(), std::int64_t(0));
        m.f.setPolicy(1, "1.0.0");
        m.check();
        REQUIRE((m.policy() == 1 && m.installed().empty()));
    }

    void whatItDoesNotFollow()
    {
        Machine m;
        REQUIRE(m.init());
        m.f.publish("1.0.0", m.packages["1.0.0"]);
        m.f.publish("2.0.0", m.packages["2.0.0"], false, m.later[0].pair.secretKey);
        m.f.setPolicy(1, "1.0.0");
        m.start();
        m.check();
        const std::int64_t known = m.trusts();
        const TestFleet good = m.f.fleet;
        const auto refuses = [&](const std::string& what, const std::string& json, const std::string& sig)
        {
            CAPTURE(what);
            m.f.setPolicy(2, "2.0.0", {}, {}, m.later[0].pair.secretKey);
            m.f.gh.setFile("acme", "policy", "trust.json", json);
            m.f.gh.setFile("acme", "policy", "trust.json.sig", sig);
            m.check();
            REQUIRE((m.trusts() == known && m.policy() == 1 && m.installed() == "1.0.0"));
        };

        m.certify(m.later[0]);
        refuses("same serial, other bytes", m.f.fleet.json(), m.f.fleet.sig());
        m.f.fleet.file.serial = known - 1;
        refuses("an older one", m.f.fleet.json(), m.f.fleet.sig());
        m.f.fleet.file.serial = known + 1;
        refuses("changed after signing", m.f.fleet.json() + " ", m.f.fleet.sig());
        refuses("no approval", m.f.fleet.json(), "");
        refuses("approved by an account", m.f.fleet.json(),
                Signatures::file(DocumentKind::Trust, m.f.fleet.json(), m.f.keys.secretKey));
        refuses("the root's, made for something else", m.f.fleet.json(),
                Signatures::file(DocumentKind::Policy, m.f.fleet.json(), m.f.fleet.rootPair.secretKey));
        refuses("not a trust file", "{\"format\":1",
                Signatures::file(DocumentKind::Trust, "{\"format\":1", m.f.fleet.rootPair.secretKey));
        TestFleet rival = Fixture::makeFleet(m.later[0]);
        rival.file.serial = known + 5;
        refuses("another root's", rival.json(), rival.sig());

        // what was good goes on: the policy it knows, and the account it knows
        m.f.fleet = good;
        m.f.setPolicy(3, "1.0.0");
        m.check();
        UPDRAFT_COMPARE(m.policy(), std::int64_t(3));

        // a damaged record trusts nobody, also not a trust file that would be good
        m.engine->db().setSetting("trust.file", "{");
        m.start();
        m.f.setPolicy(4, "1.0.0");
        m.check();
        UPDRAFT_COMPARE(m.policy(), std::int64_t(3));
        REQUIRE(!m.engine->trust().file());
    }

    // The update source has the old one, the fleet server the new one.
    // Nothing is published yet: that is no failure, and the console sees the machine all the same, by its name when that is on.
    void aNewFleetSeesItsMachines()
    {
        Machine m;
        REQUIRE(m.init());
        const Server s;
        m.cfg.report.url = s.url() + "/v1/report";
        m.cfg.report.commands = m.cfg.report.state = m.cfg.report.identify = true;
        m.cfg.report.label = "Front desk";
        m.cfg.source.kind = "https";
        m.cfg.source.url = s.url() + "/updates/";
        m.start();
        const std::string id = m.engine->machineHash();
        const auto listed = [&]
        {
            const Json all =
                Json::parse(test::Fetch::run("GET", s.url() + "/admin/machines", "admin", {}).body).value_or(Json());
            for (const Json& one : all["machines"].array())
            {
                if (one["id"].asString() == id)
                {
                    return one;
                }
            }

            return Json();
        };

        m.check();
        REQUIRE((m.engine->status()["nothingPublished"].asBool() && m.engine->status()["lastCheckError"].isNull()));
        ::updraft::test::TestMachines::letIn(*s.server, m.cfg.stateDir);
        m.check();
        REQUIRE_MESSAGE(test::Wait::waitFor(
                            [&]
                            {
                                return listed()["label"].asString() == "Front desk";
                            },
                            15000),
                        m.engine->history(50).dump());
        UPDRAFT_COMPARE(listed()["hostname"].asString(), base::Platform::hostName());

        m.cfg.report.identify = false;
        m.start();
        m.check();
        REQUIRE(test::Wait::waitFor(
            [&]
            {
                return listed()["label"].isNull() && listed()["hostname"].isNull();
            },
            15000));

        m.cfg.source.url =
            "http://127.0.0.1:" + std::to_string(s.server->port()) + "0/updates/"; // elsewhere: it may be mistyped
        m.start();
        m.check();
        REQUIRE((!m.engine->status()["nothingPublished"].asBool() &&
                 !m.engine->status()["lastCheckError"].asString().empty()));
    }

    void theFleetServerHandsItOver()
    {
        Machine m;
        REQUIRE(m.init());
        const Server s;
        m.f.publish("1.0.0", m.packages["1.0.0"]);
        m.f.setPolicy(1, "1.0.0");
        m.certify(m.later[0]);
        m.dropOldest();
        ++m.f.fleet.file.serial;
        s.has(m.f.fleet);
        m.cfg.report.url = s.url() + "/v1/report";
        m.cfg.report.commands = m.cfg.report.state = true;
        // Signed with the new key alone, and waiting there already: the answer that brings it brings the trust file too, which is read first.
        fleet::Command c;
        c.id = "cmd-renewed";
        c.serial = 1;
        c.action = fleet::CommandAction::Pause;
        c.issued = base::Time::now() - std::chrono::seconds(30);
        c.expires = c.issued + std::chrono::hours(1);
        c.allMachines = true;
        c.account = m.f.publisher.id();
        const auto sent = test::Fetch::run("POST", s.url() + "/admin/commands", "admin",
                                           fleet::CommandSigner::sign(c, m.later[0].pair.secretKey));
        REQUIRE_MESSAGE(sent.status == 200, sent.body);
        m.start();
        const std::string id = m.engine->machineHash();
        m.check(); // what it has to say waits until it has joined
        ::updraft::test::TestMachines::letIn(*s.server, m.cfg.stateDir);
        m.check();
        const std::int64_t serial = m.f.fleet.file.serial;
        REQUIRE_MESSAGE(test::Wait::waitFor(
                            [&]
                            {
                                return s.trustOf(id)["serial"].integer() == serial;
                            },
                            15000),
                        m.engine->history(50).dump());
        Json progress;
        const auto done = [&]
        {
            progress = Json::parse(test::Fetch::run("GET", s.url() + "/admin/commands", "admin", {}).body)
                           .value_or(Json())["commands"][0];
            return progress["applied"].integer() == 1 || progress["refused"].integer() == 1;
        };

        REQUIRE_MESSAGE(test::Wait::waitFor(done, 15000), progress.dump());
        REQUIRE_MESSAGE((progress["applied"].integer() == 1 && progress["refused"].integer() == 0), progress.dump());
        const Json t = s.trustOf(id);
        UPDRAFT_COMPARE(t["root"].asString(), KeyFingerprint::of(m.f.fleet.rootPair.publicKey));
        REQUIRE(!base::Text::contains(t.dump(), m.f.publisher.id())); // a number and a fingerprint, no names
        UPDRAFT_COMPARE(m.engine->machineHash(), id);
        m.check(); // the older one of the update source changes nothing
        UPDRAFT_COMPARE(m.trusts(), serial);
    }

    // What is wrong with a machine's trust file reaches the server, though every check fails, and also after a restart.
    void troubleIsReported()
    {
        Machine m;
        REQUIRE(m.init());
        const Server s;
        m.cfg.report.url = s.url() + "/v1/report";
        ::updraft::test::TestMachines::letIn(*s.server, m.cfg.stateDir);
        m.f.publish("1.0.0", m.packages["1.0.0"]);
        m.f.setPolicy(1, "1.0.0");
        m.start();
        const std::string id = m.engine->machineHash();
        const auto says = [&](const std::string& problem)
        {
            m.check();
            return test::Wait::waitFor(
                [&]
                {
                    const Json t = s.trustOf(id);
                    return t.isObject() && t["problem"].asString() == problem;
                },
                8000);
        };

        REQUIRE(says(""));
        const TestFleet good = m.f.fleet;
        m.certify(m.later[0]); // without a new number
        m.f.publishTrust();
        REQUIRE(says("refused"));
        m.start();
        m.check();
        test::Wait::wait(300);
        UPDRAFT_COMPARE(s.trustOf(id)["problem"].asString(), std::string("refused"));
        m.f.fleet = good;
        m.publishNext();
        REQUIRE(says(""));

        m.engine->db().setSetting("trust.file", "{");
        m.start();
        REQUIRE(says("damaged"));
        UPDRAFT_COMPARE(s.trustOf(id)["serial"].asInt(-1), std::int64_t(0)); // not "has the newest"
    }

    // The policy may have any name, but not the trust file's.
    void aPolicyIsNotCalledTrust()
    {
        const auto read = [](const std::string& path)
        {
            std::string why;
            return AgentConfig::fromJson(R"({"policy_repo":"a/b","root_certificate":")" UPDRAFT_TEST_ROOT
                                         R"(","policy_path":")" +
                                             path + "\"}",
                                         &why)
                .has_value();
        };

        REQUIRE((read("channels.json") && read("a/trusted.json")));

        for (const char* path : { "trust.json", "a/trust.json" })
        {
            CHECK_MESSAGE(!read(path), path);
        }
    }

    // A release whose signer is gone is refused, unless the trust file vouches for it.
    void aReleaseNobodyVouchesFor()
    {
        Machine m;
        REQUIRE(m.init());
        m.f.publish("1.0.0", m.packages["1.0.0"]);
        m.certify(m.later[0]);
        m.dropOldest();
        ++m.f.fleet.file.serial;
        m.f.setPolicy(1, "1.0.0", {}, {}, m.later[0].pair.secretKey);
        m.start();
        m.check();
        REQUIRE((m.policy() == 1 && m.installed().empty()));
        m.keep("1.0.0");
        m.publishNext();
        m.check();
        UPDRAFT_COMPARE(m.installed(), std::string("1.0.0"));
    }

    // Two people publish. Neither uses up the other's numbers once they may no longer sign.
    void anAccountThatIsGoneBlocksNobody()
    {
        Machine m;
        REQUIRE(m.init());
        m.f.publish("1.0.0", m.packages["1.0.0"]);
        const Operator sam("Sam", {});
        m.f.fleet.enter(sam.id(), Account::Kind::Person, { Right::kPolicy }, "Sam", sam.pair);
        ++m.f.fleet.file.serial;
        m.f.setPolicy(9'000'000'000, "1.0.0", {}, {}, sam.pair.secretKey);
        m.start();
        m.check();
        UPDRAFT_COMPARE(m.policy(), std::int64_t(9'000'000'000));
        m.f.setPolicy(5, "1.0.0");
        m.check();
        UPDRAFT_COMPARE(m.policy(), std::int64_t(9'000'000'000)); // while Sam counts, 5 is an old one
        std::erase_if(m.f.fleet.file.accounts,
                      [&](const Account& a)
                      {
                          return a.id == sam.id();
                      });
        m.f.fleet.file.revoked.push_back(sam.id());
        m.publishNext();
        m.check();
        UPDRAFT_COMPARE(m.policy(), std::int64_t(5));
    }

    // The tray app is given the accounts of those who signed, and no others.
    void whatTheTrayAppIsGiven()
    {
        Machine m;
        REQUIRE(m.init());
        StateDb db;
        REQUIRE(db.open(m.f.root + "/keeper.sqlite"));
        TrustKeeper k(db, m.cfg, [](const std::string&, const std::string&) {});
        k.load();
        REQUIRE(k.trustFor({}).isNull());
        REQUIRE(k.take(m.f.fleet.json(), m.f.fleet.sig(), {}));
        const Json given = k.trustFor({ { fleet::Approver::of(k.trust(), m.f.publisher.fingerprint()) } });
        std::string why;
        const auto accounts = TrustFile::parse(given.dump(), &why);
        REQUIRE_MESSAGE(accounts, why);
        UPDRAFT_COMPARE(accounts->accounts.size(), std::size_t(1));
        UPDRAFT_COMPARE(accounts->accounts[0].id, m.f.publisher.id());
        REQUIRE(
            TrustFile::parse(k.trustFor({ { fleet::Approver::of(k.trust(), m.later[0].fingerprint()) } }).dump(), &why)
                .value_or(TrustFile{})
                .accounts.empty());
    }

    // What was learned counts only under the root it was learned with.
    void anotherRootInTheSettings()
    {
        Machine m;
        REQUIRE(m.init());
        StateDb db;
        REQUIRE(db.open(m.f.root + "/keeper.sqlite"));
        const auto quiet = [](const std::string&, const std::string&) {};
        TrustKeeper first(db, m.cfg, quiet);
        first.load();
        REQUIRE(first.take(m.f.fleet.json(), m.f.fleet.sig(), {}));
        first.setEtag("\"e\"");
        const TestFleet other = Fixture::makeFleet(m.later[0]);
        AgentConfig changed = m.cfg;
        changed.rootCertificate = other.root.front().der();
        TrustKeeper second(db, changed, quiet);
        second.load();
        REQUIRE((!second.trust().file() && second.seen().empty() && second.etag().empty()));
        REQUIRE(second.take(other.json(), other.sig(), {}));
        REQUIRE(second.trust().file()->find(m.later[0].id()));
    }

    // Off while the fleet changed its root twice, then restarted: it follows, keeps its id, and goes on from there.
    void offForTwoRootChanges()
    {
        Machine m;
        REQUIRE(m.init());
        m.f.publish("1.0.0", m.packages["1.0.0"]);
        m.f.setPolicy(1, "1.0.0");
        m.start();
        m.check();
        const std::string id = m.engine->machineId();
        m.engine.reset();

        for (int i = 0; i < 2; ++i)
        {
            m.f.fleet.changeRoot();
            m.publishNext();
        }

        m.f.publish("2.0.0", m.packages["2.0.0"]);
        m.f.setPolicy(2, "2.0.0");
        m.start();
        m.check();
        UPDRAFT_COMPARE(m.installed(), std::string("2.0.0"));
        m.start(); // what it learnt is still there
        REQUIRE((m.engine->trust().root() == m.f.fleet.root.back().key() && m.engine->machineId() == id));
        m.f.setPolicy(3, "1.0.0");
        m.check();
        UPDRAFT_COMPARE(m.policy(), std::int64_t(3));
    }

    // The trust file is there before the chain is: refused, but looked at again.
    void theChainComesLate()
    {
        Machine m;
        REQUIRE(m.init());
        m.f.setPolicy(1, "1.0.0");
        m.start();
        m.check();
        m.f.fleet.changeRoot();
        const RootChain chain = m.f.fleet.chain;
        m.f.fleet.chain = {};
        m.publishNext();
        m.check();
        REQUIRE((m.trusts() == 1 && m.engine->trust().root() == m.f.fleet.root.front().key()));
        m.f.fleet.chain = chain;
        m.f.publishTrust();
        m.check();
        REQUIRE((m.trusts() == 2 && m.engine->trust().root() == m.f.fleet.root.back().key()));
    }
};

UPDRAFT_CASE(TstTrustFile, anAccountsKeyIsReplaced)
UPDRAFT_CASE(TstTrustFile, aMachineThatWasOff)
UPDRAFT_CASE(TstTrustFile, aFreshMachineHasOnlyTheRoot)
UPDRAFT_CASE(TstTrustFile, theRootApprovesNoPolicyAndNoRelease)
UPDRAFT_CASE(TstTrustFile, whatItDoesNotFollow)
UPDRAFT_CASE(TstTrustFile, aNewFleetSeesItsMachines)
UPDRAFT_CASE(TstTrustFile, theFleetServerHandsItOver)
UPDRAFT_CASE(TstTrustFile, troubleIsReported)
UPDRAFT_CASE(TstTrustFile, aPolicyIsNotCalledTrust)
UPDRAFT_CASE(TstTrustFile, aReleaseNobodyVouchesFor)
UPDRAFT_CASE(TstTrustFile, anAccountThatIsGoneBlocksNobody)
UPDRAFT_CASE(TstTrustFile, whatTheTrayAppIsGiven)
UPDRAFT_CASE(TstTrustFile, anotherRootInTheSettings)
UPDRAFT_CASE(TstTrustFile, offForTwoRootChanges)
UPDRAFT_CASE(TstTrustFile, theChainComesLate)
