// Whose signatures count, end to end: an agent follows its fleet's trust file, keeps its own name, and forgets nothing.
#include "Fixture.h"
#include "support/Fetch.h"
#include "support/RootText.h"
#include "support/TestAdmin.h"
#include "support/TestMachines.h"
#include "TrustFileMachine.h"
#include "TrustFileServer.h"
#include "updraft/agent/TrustKeeper.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/Rights.h"

using base::Json;
using test::Operator;
using test::TestFleet;

class TstTrustFile
{
public:
    // One certificate after another of the same account; the machine keeps its name.
    void anAccountsKeyIsReplaced()
    {
        TrustFileMachine machine;

        REQUIRE(machine.init());
        machine.f.publish("1.0.0", machine.packages["1.0.0"]);
        machine.f.setPolicy(1, "1.0.0");
        machine.start();

        const std::string id = machine.engine->machineHash();

        machine.check();
        UPDRAFT_COMPARE(machine.installed(), std::string("1.0.0"));

        machine.certify(machine.later[0]); // known before anything is signed with it
        machine.publishNext();
        machine.check();
        UPDRAFT_COMPARE(machine.certificates(), std::size_t(2));
        machine.f.publish("2.0.0", machine.packages["2.0.0"], false, machine.later[0].pair.secretKey);
        machine.f.setPolicy(2, "2.0.0", {}, {}, machine.later[0].pair.secretKey);
        machine.check();
        UPDRAFT_COMPARE(machine.installed(), std::string("2.0.0"));

        // the first one goes; what it signed as a release stays good
        machine.dropOldest();
        machine.keep("1.0.0");
        machine.publishNext();
        machine.check();
        UPDRAFT_COMPARE(machine.certificates(), std::size_t(1));
        machine.f.setPolicy(3, "3.0.0"); // with the old key
        machine.check();
        REQUIRE((machine.policy() == 2 && machine.installed() == "2.0.0"));

        machine.start(); // it is remembered, and the machine is the same one
        UPDRAFT_COMPARE(machine.engine->machineHash(), id);
        UPDRAFT_COMPARE(machine.certificates(), std::size_t(1));
        machine.f.setPolicy(4, "1.0.0", {}, { "2.0.0" }, machine.later[0].pair.secretKey);
        base::Fs::removeTree(machine.cfg.stateDir + "/cache"); // so that the old release comes from its server again
        base::Fs::makeDirs(machine.cfg.stateDir + "/cache");
        machine.check();
        UPDRAFT_COMPARE(machine.installed(), std::string("1.0.0"));
    }

    // It slept through two rotations: the root signs the trust file, so the newest one is all it needs.
    void aMachineThatWasOff()
    {
        TrustFileMachine machine;

        REQUIRE(machine.init());
        machine.f.publish("1.0.0", machine.packages["1.0.0"]);
        machine.f.setPolicy(1, "1.0.0");
        machine.start();
        machine.check();

        for (int i = 0; i < 2; ++i)
        {
            machine.certify(machine.later[std::size_t(i)]);
            machine.dropOldest();
            ++machine.f.fleet.file.serial;
        }

        machine.f.publish("3.0.0", machine.packages["3.0.0"], false, machine.later[1].pair.secretKey);
        machine.f.setPolicy(2, "3.0.0", {}, {}, machine.later[1].pair.secretKey);
        machine.check();
        UPDRAFT_COMPARE(machine.installed(), std::string("3.0.0"));
        UPDRAFT_COMPARE(machine.trusts(), machine.f.fleet.file.serial);
    }

    // Set up with nothing but the root: until there is a trust file nothing is taken, not even from who will be an
    // account.
    void aFreshMachineHasOnlyTheRoot()
    {
        TrustFileMachine machine;

        REQUIRE(machine.init());
        machine.f.publish("1.0.0", machine.packages["1.0.0"]);
        machine.f.setPolicy(1, "1.0.0");
        machine.f.gh.setFile("acme", "policy", "trust.json", "");
        machine.start();
        machine.check();
        REQUIRE((machine.policy() == 0 && machine.installed().empty() && machine.trusts() == 0));
        REQUIRE_MESSAGE(base::Text::contains(machine.engine->status()["lastCheckError"].asString(), "trust file"),
                        machine.engine->status()["lastCheckError"].asString());
        machine.f.publishTrust();
        machine.check();
        UPDRAFT_COMPARE(machine.installed(), std::string("1.0.0"));
    }

    // The root signs trust files, and nothing else.
    void theRootApprovesNoPolicyAndNoRelease()
    {
        TrustFileMachine machine;

        REQUIRE(machine.init());

        const std::string root = machine.f.fleet.rootPair.secretKey;

        machine.f.publish("1.0.0", machine.packages["1.0.0"], false, root);
        machine.f.setPolicy(1, "1.0.0", {}, {}, root);
        machine.start();
        machine.check();
        UPDRAFT_COMPARE(machine.policy(), std::int64_t(0));
        machine.f.setPolicy(1, "1.0.0");
        machine.check();
        REQUIRE((machine.policy() == 1 && machine.installed().empty()));
    }

    void whatItDoesNotFollow()
    {
        TrustFileMachine machine;

        REQUIRE(machine.init());
        machine.f.publish("1.0.0", machine.packages["1.0.0"]);
        machine.f.publish("2.0.0", machine.packages["2.0.0"], false, machine.later[0].pair.secretKey);
        machine.f.setPolicy(1, "1.0.0");
        machine.start();
        machine.check();

        const std::int64_t known = machine.trusts();
        const TestFleet good = machine.f.fleet;

        const auto refuses = [&](const std::string& what, const std::string& json, const std::string& sig)
        {
            CAPTURE(what);
            machine.f.setPolicy(2, "2.0.0", {}, {}, machine.later[0].pair.secretKey);
            machine.f.gh.setFile("acme", "policy", "trust.json", json);
            machine.f.gh.setFile("acme", "policy", "trust.json.sig", sig);
            machine.check();
            REQUIRE((machine.trusts() == known && machine.policy() == 1 && machine.installed() == "1.0.0"));
        };

        machine.certify(machine.later[0]);
        refuses("same serial, other bytes", machine.f.fleet.json(), machine.f.fleet.sig());
        machine.f.fleet.file.serial = known - 1;
        refuses("an older one", machine.f.fleet.json(), machine.f.fleet.sig());
        machine.f.fleet.file.serial = known + 1;
        refuses("changed after signing", machine.f.fleet.json() + " ", machine.f.fleet.sig());
        refuses("no approval", machine.f.fleet.json(), "");
        refuses("approved by an account", machine.f.fleet.json(),
                Signatures::file(DocumentKind::Trust, machine.f.fleet.json(), machine.f.keys.secretKey));
        refuses("the root's, made for something else", machine.f.fleet.json(),
                Signatures::file(DocumentKind::Policy, machine.f.fleet.json(), machine.f.fleet.rootPair.secretKey));
        refuses("not a trust file", "{\"format\":1",
                Signatures::file(DocumentKind::Trust, "{\"format\":1", machine.f.fleet.rootPair.secretKey));

        TestFleet rival = Fixture::makeFleet(machine.later[0]);
        rival.file.serial = known + 5;

        refuses("another root's", rival.json(), rival.sig());

        // what was good goes on: the policy it knows, and the account it knows
        machine.f.fleet = good;
        machine.f.setPolicy(3, "1.0.0");
        machine.check();
        UPDRAFT_COMPARE(machine.policy(), std::int64_t(3));

        // a damaged record trusts nobody, also not a trust file that would be good
        machine.engine->db().setSetting("trust.file", "{");
        machine.start();
        machine.f.setPolicy(4, "1.0.0");
        machine.check();
        UPDRAFT_COMPARE(machine.policy(), std::int64_t(3));
        REQUIRE(!machine.engine->trust().file());
    }

    // The update source has the old one, the fleet server the new one.
    // Nothing is published yet: that is no failure, and the console sees the machine all the same, by its name when
    // that is on.
    void aNewFleetSeesItsMachines()
    {
        TrustFileMachine machine;

        REQUIRE(machine.init());

        const TrustFileServer server;

        machine.cfg.report.url = server.url() + "/v1/report";
        machine.cfg.report.commands = machine.cfg.report.state = machine.cfg.report.identify = true;
        machine.cfg.report.label = "Front desk";
        machine.cfg.source.kind = "https";
        machine.cfg.source.url = server.url() + "/updates/";
        machine.start();

        const std::string id = machine.engine->machineHash();

        const auto listed = [&]
        {
            const Json all = Json::parse(test::Fetch::run("GET", server.url() + "/admin/machines",
                                                          ::updraft::test::TestAdmin::kToken, {})
                                             .body)
                                 .value_or(Json());
            for (const Json& one : all["machines"].array())
            {
                if (one["id"].asString() == id)
                {
                    return one;
                }
            }

            return Json();
        };

        machine.check();
        REQUIRE((machine.engine->status()["nothingPublished"].asBool() &&
                 machine.engine->status()["lastCheckError"].isNull()));
        ::updraft::test::TestMachines::letIn(*server.server, machine.cfg.stateDir);
        machine.check();

        const auto done = [&]
        {
            return listed()["label"].asString() == "Front desk";
        };

        REQUIRE_MESSAGE(test::Wait::waitFor(done, 15000), machine.engine->history(50).dump());
        UPDRAFT_COMPARE(listed()["hostname"].asString(), base::Platform::hostName());

        machine.cfg.report.identify = false;
        machine.start();
        machine.check();

        const auto hasNoName = [&]
        {
            return listed()["label"].isNull() && listed()["hostname"].isNull();
        };

        REQUIRE(test::Wait::waitFor(hasNoName, 15000));

        machine.cfg.source.url =
            "http://127.0.0.1:" + std::to_string(server.server->port()) + "0/updates/"; // elsewhere: it may be mistyped
        machine.start();
        machine.check();
        REQUIRE((!machine.engine->status()["nothingPublished"].asBool() &&
                 !machine.engine->status()["lastCheckError"].asString().empty()));
    }

    void theFleetServerHandsItOver()
    {
        TrustFileMachine machine;

        REQUIRE(machine.init());

        const TrustFileServer server;

        machine.f.publish("1.0.0", machine.packages["1.0.0"]);
        machine.f.setPolicy(1, "1.0.0");
        machine.certify(machine.later[0]);
        machine.dropOldest();
        ++machine.f.fleet.file.serial;
        server.has(machine.f.fleet);
        machine.cfg.report.url = server.url() + "/v1/report";
        machine.cfg.report.commands = machine.cfg.report.state = true;

        // Signed with the new key alone, and waiting there already: the answer that brings it brings the trust file
        // too, which is read first.
        fleet::Command command;
        command.id = "cmd-renewed";
        command.serial = 1;
        command.action = fleet::CommandAction::Pause;
        command.issued = base::Time::now() - std::chrono::seconds(30);
        command.expires = command.issued + std::chrono::hours(1);
        command.allMachines = true;
        command.account = machine.f.publisher.id();
        const auto sent = test::Fetch::run("POST", server.url() + "/admin/commands", ::updraft::test::TestAdmin::kToken,
                                           fleet::CommandSigner::sign(command, machine.later[0].pair.secretKey));

        REQUIRE_MESSAGE(sent.status == 200, sent.body);
        machine.start();

        const std::string id = machine.engine->machineHash();

        machine.check(); // what it has to say waits until it has joined
        ::updraft::test::TestMachines::letIn(*server.server, machine.cfg.stateDir);
        machine.check();

        const std::int64_t serial = machine.f.fleet.file.serial;

        const auto hasNewTrust = [&]
        {
            return server.trustOf(id)["serial"].integer() == serial;
        };

        REQUIRE_MESSAGE(test::Wait::waitFor(hasNewTrust, 15000), machine.engine->history(50).dump());

        Json progress;

        const auto done = [&]
        {
            progress = Json::parse(test::Fetch::run("GET", server.url() + "/admin/commands",
                                                    ::updraft::test::TestAdmin::kToken, {})
                                       .body)
                           .value_or(Json())["commands"][0];
            return progress["applied"].integer() == 1 || progress["refused"].integer() == 1;
        };

        REQUIRE_MESSAGE(test::Wait::waitFor(done, 15000), progress.dump());
        REQUIRE_MESSAGE((progress["applied"].integer() == 1 && progress["refused"].integer() == 0), progress.dump());

        const Json trust = server.trustOf(id);

        UPDRAFT_COMPARE(trust["root"].asString(), KeyFingerprint::of(machine.f.fleet.rootPair.publicKey));
        REQUIRE(!base::Text::contains(trust.dump(), machine.f.publisher.id())); // a number and a fingerprint, no names
        UPDRAFT_COMPARE(machine.engine->machineHash(), id);
        machine.check(); // the older one of the update source changes nothing
        UPDRAFT_COMPARE(machine.trusts(), serial);
    }

    // What is wrong with a machine's trust file reaches the server, though every check fails, and also after a restart.
    void troubleIsReported()
    {
        TrustFileMachine machine;

        REQUIRE(machine.init());

        const TrustFileServer server;

        machine.cfg.report.url = server.url() + "/v1/report";
        ::updraft::test::TestMachines::letIn(*server.server, machine.cfg.stateDir);
        machine.f.publish("1.0.0", machine.packages["1.0.0"]);
        machine.f.setPolicy(1, "1.0.0");
        machine.start();

        const std::string id = machine.engine->machineHash();

        const auto says = [&](const std::string& problem)
        {
            machine.check();

            const auto done = [&]
            {
                const Json trust = server.trustOf(id);

                return trust.isObject() && trust["problem"].asString() == problem;
            };

            return test::Wait::waitFor(done, 8000);
        };

        REQUIRE(says(""));

        const TestFleet good = machine.f.fleet;

        machine.certify(machine.later[0]); // without a new number
        machine.f.publishTrust();
        REQUIRE(says("refused"));
        machine.start();
        machine.check();
        test::Wait::wait(300);
        UPDRAFT_COMPARE(server.trustOf(id)["problem"].asString(), std::string("refused"));
        machine.f.fleet = good;
        machine.publishNext();
        REQUIRE(says(""));

        machine.engine->db().setSetting("trust.file", "{");
        machine.start();
        REQUIRE(says("damaged"));
        UPDRAFT_COMPARE(server.trustOf(id)["serial"].asInt(-1), std::int64_t(0)); // not "has the newest"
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
        TrustFileMachine machine;

        REQUIRE(machine.init());
        machine.f.publish("1.0.0", machine.packages["1.0.0"]);
        machine.certify(machine.later[0]);
        machine.dropOldest();
        ++machine.f.fleet.file.serial;
        machine.f.setPolicy(1, "1.0.0", {}, {}, machine.later[0].pair.secretKey);
        machine.start();
        machine.check();
        REQUIRE((machine.policy() == 1 && machine.installed().empty()));
        machine.keep("1.0.0");
        machine.publishNext();
        machine.check();
        UPDRAFT_COMPARE(machine.installed(), std::string("1.0.0"));
    }

    // Two people publish. Neither uses up the other's numbers once they may no longer sign.
    void anAccountThatIsGoneBlocksNobody()
    {
        TrustFileMachine machine;

        REQUIRE(machine.init());
        machine.f.publish("1.0.0", machine.packages["1.0.0"]);

        const Operator sam("Sam", {});

        machine.f.fleet.enter(sam.id(), Account::Kind::Person, { Right::kPolicy }, "Sam", sam.pair);
        ++machine.f.fleet.file.serial;
        machine.f.setPolicy(9'000'000'000, "1.0.0", {}, {}, sam.pair.secretKey);
        machine.start();
        machine.check();
        UPDRAFT_COMPARE(machine.policy(), std::int64_t(9'000'000'000));
        machine.f.setPolicy(5, "1.0.0");
        machine.check();
        UPDRAFT_COMPARE(machine.policy(), std::int64_t(9'000'000'000)); // while Sam counts, 5 is an old one

        const auto hasId = [&](const Account& a)
        {
            return a.id == sam.id();
        };

        std::erase_if(machine.f.fleet.file.accounts, hasId);
        machine.f.fleet.file.revoked.push_back(sam.id());
        machine.publishNext();
        machine.check();
        UPDRAFT_COMPARE(machine.policy(), std::int64_t(5));
    }

    // The tray app is given the accounts of those who signed, and no others.
    void whatTheTrayAppIsGiven()
    {
        TrustFileMachine machine;

        REQUIRE(machine.init());

        StateDb db;

        REQUIRE(db.open(machine.f.root + "/keeper.sqlite"));

        const auto log = [](const std::string&, const std::string&) {};
        TrustKeeper keeper(db, machine.cfg, log);

        keeper.load();
        REQUIRE(keeper.trustFor({}).isNull());
        REQUIRE(keeper.take(machine.f.fleet.json(), machine.f.fleet.sig(), {}));

        const Json given =
            keeper.trustFor({ { fleet::Approver::of(keeper.trust(), machine.f.publisher.fingerprint()) } });
        std::string why;
        const auto accounts = TrustFile::parse(given.dump(), &why);

        REQUIRE_MESSAGE(accounts, why);
        UPDRAFT_COMPARE(accounts->accounts.size(), std::size_t(1));
        UPDRAFT_COMPARE(accounts->accounts[0].id, machine.f.publisher.id());
        REQUIRE(TrustFile::parse(
                    keeper.trustFor({ { fleet::Approver::of(keeper.trust(), machine.later[0].fingerprint()) } }).dump(),
                    &why)
                    .value_or(TrustFile{})
                    .accounts.empty());
    }

    // What was learned counts only under the root it was learned with.
    void anotherRootInTheSettings()
    {
        TrustFileMachine machine;

        REQUIRE(machine.init());

        StateDb db;

        REQUIRE(db.open(machine.f.root + "/keeper.sqlite"));

        const auto quiet = [](const std::string&, const std::string&) {};
        TrustKeeper first(db, machine.cfg, quiet);

        first.load();
        REQUIRE(first.take(machine.f.fleet.json(), machine.f.fleet.sig(), {}));
        first.setEtag("\"e\"");

        const TestFleet other = Fixture::makeFleet(machine.later[0]);
        AgentConfig changed = machine.cfg;
        changed.rootCertificate = other.root.front().der();
        TrustKeeper second(db, changed, quiet);

        second.load();
        REQUIRE((!second.trust().file() && second.seen().empty() && second.etag().empty()));
        REQUIRE(second.take(other.json(), other.sig(), {}));
        REQUIRE(second.trust().file()->find(machine.later[0].id()));
    }

    // Off while the fleet changed its root twice, then restarted: it follows, keeps its id, and goes on from there.
    void offForTwoRootChanges()
    {
        TrustFileMachine machine;

        REQUIRE(machine.init());
        machine.f.publish("1.0.0", machine.packages["1.0.0"]);
        machine.f.setPolicy(1, "1.0.0");
        machine.start();
        machine.check();

        const std::string id = machine.engine->machineId();

        machine.engine.reset();

        for (int i = 0; i < 2; ++i)
        {
            machine.f.fleet.changeRoot();
            machine.publishNext();
        }

        machine.f.publish("2.0.0", machine.packages["2.0.0"]);
        machine.f.setPolicy(2, "2.0.0");
        machine.start();
        machine.check();
        UPDRAFT_COMPARE(machine.installed(), std::string("2.0.0"));
        machine.start(); // what it learnt is still there
        REQUIRE(
            (machine.engine->trust().root() == machine.f.fleet.root.back().key() && machine.engine->machineId() == id));
        machine.f.setPolicy(3, "1.0.0");
        machine.check();
        UPDRAFT_COMPARE(machine.policy(), std::int64_t(3));
    }

    // The trust file is there before the chain is: refused, but looked at again.
    void theChainComesLate()
    {
        TrustFileMachine machine;

        REQUIRE(machine.init());
        machine.f.setPolicy(1, "1.0.0");
        machine.start();
        machine.check();
        machine.f.fleet.changeRoot();

        const RootChain chain = machine.f.fleet.chain;

        machine.f.fleet.chain = {};
        machine.publishNext();
        machine.check();
        REQUIRE((machine.trusts() == 1 && machine.engine->trust().root() == machine.f.fleet.root.front().key()));
        machine.f.fleet.chain = chain;
        machine.f.publishTrust();
        machine.check();
        REQUIRE((machine.trusts() == 2 && machine.engine->trust().root() == machine.f.fleet.root.back().key()));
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
