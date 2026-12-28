// Accounts and second signatures end to end: a real agent against a real in-process fleet server, and against a
// server that lies. Whether a command ran is read from a file its script writes, never from what anyone reports.
#include "AgentFixture.h"
#include "Honest.h"
#include "Liar.h"
#include "Shell.h"
#include "support/Answered.h"
#include "support/DeadlineTimer.h"
#include "support/Fetch.h"
#include "support/FleetServerTest.h"
#include "support/Operator.h"
#include "support/Operators.h"
#include "support/Process.h"
#include "support/SealedScripts.h"
#include "support/TestUtil.h"
#include "TestEngine.h"
#include "TwoPeopleMachine.h"
#include "updraft/agent/CommandExecutor.h"
#include "updraft/agent/CommandTarget.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/CommandReview.h"
#include "updraft/fleet/CommandTarget.h"
#include "updraft/fleet/TaskRun.h"

#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <vector>

using base::Json;
using fleet::Command;
using fleet::CommandAction;
using test::Operator;
using test::Operators;

namespace
{

// Runs updraftctl while the servers in this process keep serving.
std::pair<int, std::string> ctl(const std::vector<std::string>& args, const TwoPeopleMachine& of,
                                const test::TestFleet* known, bool yes = false)
{
    test::Process process;
    base::Environment env = base::Environment::system();

    if (known)
    {
        known->tell(of.f.root + "/cli", &env); // whose fleet it is
    }
    else
    {
        env.insert("UPDRAFT_ROOT", of.f.root + "/none.pem");
    }

    process.setProcessEnvironment(env);

    if (yes)
    {
        const test::Answered::Call call = test::Answered::yes(UPDRAFTCTL_EXE, args);

        process.start(call.program, call.args);
    }
#ifdef _WIN32
    else
    {
        process.start(UPDRAFTCTL_EXE, args);
    }
#else // nothing to read, whatever runs the suite: a question gets no answer
    else
    {
        std::vector<std::string> all{ "-c", "exec \"$0\" \"$@\" </dev/null", UPDRAFTCTL_EXE };

        all.insert(all.end(), args.begin(), args.end());
        process.start("/bin/sh", all);
    }
#endif

    if (!process.waitForStarted(5000))
    {
        return { -1, {} };
    }

    test::DeadlineTimer limit(60000);
    while (process.state() != test::Process::NotRunning && !limit.hasExpired())
    {
        test::Wait::wait(20);
    }

    return { process.exitCode(), std::string(process.readAllStandardOutput() + process.readAllStandardError()) };
}

}

class TstTwoPeople
{
public:
    void aCommandRunsOnlyOnceTwoPeopleApprovedIt()
    {
        Honest honest;

        REQUIRE(honest.init());
        honest.start();

        const Command command = honest.script(10, "both");
        const auto pushed = honest.pushFirst(command, honest.alex);

        REQUIRE_MESSAGE(pushed.status == 200, pushed.body.dump());
        honest.poll(1000);
        UPDRAFT_COMPARE(honest.ran(), std::string()); // waiting: no agent is sent it
        UPDRAFT_COMPARE(honest.waiting(), std::size_t(1));

        const auto ok = honest.approve(command.id, honest.sam);

        REQUIRE_MESSAGE(ok.status == 200, ok.body.dump());
        UPDRAFT_COMPARE(honest.waiting(), std::size_t(0));

        const auto done = [&]
        {
            return honest.result(command.id)["final"].asBool();
        };

        REQUIRE(honest.until(done));

        const Json result = honest.result(command.id);

        UPDRAFT_COMPARE(result["outcome"].asString(), std::string("applied"));
        UPDRAFT_COMPARE(result["signers"].size(), std::size_t(2)); // kept from the first result to the last
        UPDRAFT_COMPARE(result["signers"][0].asString(), honest.alex.fingerprint());
        UPDRAFT_COMPARE(result["signers"][1].asString(), honest.sam.fingerprint());
        UPDRAFT_COMPARE(honest.call("GET", "/admin/jobs").body["jobs"][0]["signers"].size(), std::size_t(2));

        const std::string sent = FleetServerTest::bodies(*honest.server);

        REQUIRE(!base::Text::contains(sent, "Alex from IT")); // names stay on the machine
        REQUIRE(!base::Text::contains(sent, base::Crypto::toBase64(honest.alex.pair.publicKey)));
        honest.poll(600);
        honest.start();
        honest.poll(600);
        UPDRAFT_COMPARE(honest.ran(), std::string("both\n")); // once, also across a restart
    }

    // Alex has a new key. The trust file comes in the same answer as the command that needs it, and the two keys are
    // still one person.
    void aNewKeyApprovesInPlaceOfTheOld()
    {
        Liar liar;

        REQUIRE(liar.init());
        liar.start();

        const Operator next = Operator::everything(); // the new key; the account stays

        const auto by = [&](std::int64_t serial, const std::string& word, const std::vector<const Operator*>& who)
        {
            Command command = liar.script(serial, word);
            command.account = liar.alex.id();

            return Operators::envelope(command, who);
        };

        liar.send({ by(9, "alone", { &liar.alex, &next }), by(10, "both", { &next, &liar.sam }) });
        liar.poll(600);
        UPDRAFT_COMPARE(liar.ran(), std::string()); // nobody has said whose key that is
        liar.start();                               // refusals are remembered until then
        liar.f.fleet.certify(liar.alex.id(), 90 * test::TestFleet::kDay, next.pair);
        ++liar.f.fleet.file.serial;
        liar.handOver();

        const auto done = [&]
        {
            return !liar.ran().empty();
        };

        REQUIRE(liar.until(done));
        liar.poll(300);
        UPDRAFT_COMPARE(liar.ran(), std::string("both\n"));

        auto& certificates = liar.f.fleet.account(liar.alex.id()).certificates;

        certificates.erase(certificates.begin());
        ++liar.f.fleet.file.serial;
        liar.handOver();
        liar.send({ by(11, "old", { &liar.alex, &liar.sam }) });
        liar.poll(800);
        UPDRAFT_COMPARE(liar.ran(), std::string("both\n"));
        liar.send({ by(12, "new", { &next, &liar.sam }) });

        const auto ranBoth = [&]
        {
            return liar.ran() == "both\nnew\n";
        };

        REQUIRE(liar.until(ranBoth));
    }

    // With report.live the second signature is what the machine hears of.
    void theSecondSignatureWakesTheMachine()
    {
        Honest honest;

        REQUIRE(honest.init());
        honest.cfg.report.live = true;
        honest.start();
        honest.poll(500);

        const Command command = honest.script(10, "both");

        UPDRAFT_COMPARE(honest.pushFirst(command, honest.alex).status, 200);
        test::Wait::wait(500);
        UPDRAFT_COMPARE(honest.ran(), std::string());
        UPDRAFT_COMPARE(honest.approve(command.id, honest.sam).status, 200);
        UPDRAFT_TRY_COMPARE(honest.ran(), std::string("both\n"), 10000); // without another check
    }

    // Commands one person signs go on during the wait; they neither block the waiting one nor are blocked by it.
    void laterSingleCommandsDoNotBlockAWaitingOne()
    {
        Honest honest;

        REQUIRE(honest.init());
        honest.start();
        REQUIRE(honest.pushFirst(honest.script(10, "waited"), honest.alex).status == 200);

        Command pause = honest.script(11, "");
        pause.action = CommandAction::Pause;
        pause.script = {};

        pause.sealedScript.clear();
        REQUIRE(honest.call("POST", "/admin/commands", Operators::sign(pause, honest.alex)).status == 200);

        const auto done = [&]
        {
            return honest.result("cmd-11")["outcome"].asString() == "applied";
        };

        REQUIRE(honest.until(done));
        REQUIRE(honest.approve("cmd-10", honest.sam).status == 200);

        const auto ranWaited = [&]
        {
            return honest.ran() == "waited\n";
        };

        REQUIRE(honest.until(ranWaited));

        // the other lane still only goes up
        Command resume = pause;
        resume.action = CommandAction::Resume;
        resume.serial = 9;
        resume.id = "cmd-9";

        REQUIRE(honest.call("POST", "/admin/commands", Operators::sign(resume, honest.alex)).status == 200);
        honest.poll(600);
        REQUIRE(honest.result("cmd-9").isNull());

        // a serial that is waiting is taken for both kinds, so nothing is in the way when the second signature comes
        REQUIRE(honest.pushFirst(honest.script(20, "x"), honest.alex).status == 200);
        pause.serial = 20;
        REQUIRE(honest.call("POST", "/admin/commands", Operators::sign(pause, honest.alex)).status == 400);
    }

    // Among commands of one account that two people sign, the newer retires the older on the same machine: never out of
    // order.
    void approvingOutOfOrderNeverRunsTheOlderOne()
    {
        Honest honest;

        REQUIRE(honest.init());
        honest.start();
        REQUIRE(honest.pushFirst(honest.script(10, "older"), honest.alex).status == 200);
        REQUIRE(honest.pushFirst(honest.script(12, "newer"), honest.alex).status == 200);
        REQUIRE(honest.approve("cmd-12", honest.sam).status == 200);

        const auto done = [&]
        {
            return honest.ran() == "newer\n";
        };

        REQUIRE(honest.until(done));
        REQUIRE(honest.approve("cmd-10", honest.lee).status == 200);
        honest.poll(800);
        UPDRAFT_COMPARE(honest.ran(), std::string("newer\n"));
    }

    void theServerKeepsJunkOutOfTheSecondPlace()
    {
        Honest honest;

        REQUIRE(honest.init());

        const Command command = honest.script(10, "x");
        const std::string good = Honest::first(command, honest.alex);
        const Json body = *Json::parse(good);

        for (const Operator* no : { &honest.stranger, &honest.kim })
        {
            REQUIRE(honest.pushFirst(command, *no).status == 400); // no account, and not for this
        }

        REQUIRE(
            honest
                .call("POST", "/admin/pending",
                      Json(body)
                          .set("envelope", *Json::parse(Operators::envelope(command, { &honest.alex, &honest.sam })))
                          .dump())
                .status == 400);
        REQUIRE(honest
                    .call("POST", "/admin/pending",
                          Json(body)
                              .set("envelope", *Json::parse(Operators::envelopeOf(fleet::CommandCodec::encode(command),
                                                                                  { &honest.alex })))
                              .dump())
                    .status == 400);
        REQUIRE(honest.call("POST", "/admin/pending", "junk").status == 400);
        REQUIRE(honest.call("POST", "/admin/pending", good).status == 200);
        REQUIRE(honest.call("POST", "/admin/pending", good).status == 400);

        // nor does either form of a command made for two get in by the other door
        const std::string envelope = body["envelope"].dump();

        REQUIRE(honest.call("POST", "/admin/commands", envelope).status == 400);
        REQUIRE(honest.call("POST", "/admin/commands", Operators::stripped(envelope)).status == 400);
        REQUIRE(honest
                    .call("POST", "/admin/commands",
                          Operators::envelope(honest.script(11, "y"), { &honest.alex, &honest.sam }))
                    .status == 400);

        const std::string at = "/admin/pending/cmd-10/cosign";

        const auto second = [&](const Operator& by, const std::string& payload)
        {
            const auto signature = fleet::CommandSigner::signPayload(payload, by.pair.secretKey);

            return Json().set("key", signature->key).set("signature", base::Crypto::toBase64(signature->signature));
        };

        const std::string payload = fleet::CommandEnvelope::parse(envelope)->payload;

        REQUIRE(honest.call("POST", at, second(honest.alex, payload).dump()).status == 400);      // the same key again
        REQUIRE(honest.call("POST", at, second(honest.sam, payload + " ").dump()).status == 400); // other bytes
        REQUIRE(
            honest.call("POST", at, second(honest.sam, payload).set("key", honest.lee.fingerprint()).dump()).status ==
            400); // under another name
        REQUIRE(
            honest.call("POST", at, second(honest.alex, payload).set("key", honest.sam.fingerprint()).dump()).status ==
            400);

        for (const Operator* no : { &honest.stranger, &honest.kim })
        {
            REQUIRE(honest.call("POST", at, second(*no, payload).dump()).status == 400);
        }

        REQUIRE(honest.call("POST", at, "{}").status == 400);
        REQUIRE(honest.call("GET", at).status == 405);
        REQUIRE(test::Fetch::run("GET", honest.url() + "/admin/pending", "agents").status == 401);
        UPDRAFT_COMPARE(honest.waiting(), std::size_t(1)); // none of that took its place
        REQUIRE(honest.call("POST", at, second(honest.sam, payload).dump()).status == 200);
        REQUIRE(honest.call("POST", at, second(honest.lee, payload).dump()).status == 400); // no longer waiting
    }

    void denyingTakesItOffTheList()
    {
        Honest honest;

        REQUIRE(honest.init());
        honest.start();
        REQUIRE(honest.pushFirst(honest.script(10, "no"), honest.alex).status == 200);
        REQUIRE(honest.call("POST", "/admin/pending/cmd-10/decline").status == 200);
        REQUIRE(honest.call("POST", "/admin/pending/cmd-10/decline").status == 404);
        UPDRAFT_COMPARE(honest.waiting(), std::size_t(0));
        REQUIRE(honest.approve("cmd-10", honest.sam).status == 0);
        honest.poll(500);
        UPDRAFT_COMPARE(honest.ran(), std::string());
    }

    void expiryDuringTheWaitEndsIt()
    {
        Honest honest;

        REQUIRE(honest.init());

        Command command = honest.script(10, "late");
        command.expires = base::Time::now() + std::chrono::milliseconds(2500);

        REQUIRE(honest.pushFirst(command, honest.alex).status == 200);

        auto review = fleet::CommandReview::openAll(honest.call("GET", "/admin/pending").body, honest.f.fleet.trust(),
                                                    base::Time::now(), nullptr);

        REQUIRE(review.size() == 1);
        review[0].setScript(
            *sealed_script::ScriptSealer::open(review[0].command(), honest.sam.pair.secretKey, nullptr));

        const std::string body =
            review[0].approve(honest.sam.pair.secretKey, base::Time::now()).body; // signed in time, sent late

        REQUIRE(!body.empty());
        test::Wait::wait(2700);
        REQUIRE(honest.call("POST", "/admin/pending/cmd-10/cosign", body).status == 400);
        UPDRAFT_COMPARE(honest.waiting(), std::size_t(0));

        // and an agent that is sent it anyway refuses it
        Liar liar;

        REQUIRE(liar.init());
        liar.start();

        Command late = liar.script(10, "late");
        late.expires = base::Time::now() - std::chrono::seconds(1);

        liar.send({ Operators::envelope(late, { &liar.alex, &liar.sam }) });
        liar.poll(700);
        UPDRAFT_COMPARE(liar.ran(), std::string());
    }

    // What the operators learn when an agent will not take a command, and that asking again does not go on for ever.
    void refusalsReachTheHistoryOnce()
    {
        Honest honest;

        REQUIRE(honest.init(false)); // a server without the trust file passes on what it can't check
        honest.start();

        const auto push = [&](const Command& c, const Operator& by)
        {
            return honest.call("POST", "/admin/commands", Operators::sign(c, by)).status;
        };

        REQUIRE(push(honest.script(10, "a"), honest.stranger) == 200);
        REQUIRE(push(honest.script(11, "b"), honest.alex) == 200);

        Command check = honest.script(12, "");
        check.action = CommandAction::CheckNow;
        check.script = {};

        check.sealedScript.clear();
        REQUIRE(push(check, honest.alex) == 200);
        check.id = "cmd-13";
        check.serial = 9'000'000'000'000;
        REQUIRE(push(check, honest.kim) == 200);
        REQUIRE(push(honest.script(14, "c"), honest.f.publisher) == 200); // it may publish, and nothing else

        const std::vector<std::pair<std::string, std::string>> expected
        {
            {
                "cmd-10",
                "unknown-key"
            },
            {
                "cmd-11",
                "cosign-missing"
            },
            {
                "cmd-12",
                "not-allowed"
            },
            {
                "cmd-13",
                "serial-ahead"
            },
            {
                "cmd-14",
                "not-allowed"
            }
        };

        for (const auto& [id, code] : expected)
        {
            CAPTURE(id);

            const auto done = [&]
            {
                return !honest.result(id).isNull();
            };

            REQUIRE(honest.until(done));
            UPDRAFT_COMPARE(honest.result(id)["outcome"].asString(), std::string("refused"));
            UPDRAFT_COMPARE(honest.result(id)["code"].asString(), code);
        }

        UPDRAFT_COMPARE(honest.result("cmd-11")["signers"][0].asString(), honest.alex.fingerprint());
        UPDRAFT_COMPARE(honest.result("cmd-10")["signers"][0].asString(),
                        honest.stranger.fingerprint()); // the key it names
        UPDRAFT_COMPARE(honest.ran(), std::string());
        honest.server->clearReceivedBodies();
        test::Wait::wait(800); // nobody polls: nothing should be going back and forth
        CHECK(FleetServerTest::count(*honest.server) <= 3);
        honest.poll(500);
        REQUIRE(!base::Text::contains(FleetServerTest::bodies(*honest.server), "\"outcome\":\"refused\""));
        REQUIRE(base::Text::contains(FleetServerTest::bodies(*honest.server), "\"refused\":["));

        // refused commands do not use up serials: a good one below them still runs
        honest.tellServer();
        REQUIRE(honest.pushFirst(honest.script(9, "ok"), honest.alex).status == 200);
        REQUIRE(honest.approve("cmd-9", honest.sam).status == 200);

        const auto ranOk = [&]
        {
            return honest.ran() == "ok\n";
        };

        REQUIRE(honest.until(ranOk));
    }

    // Every way a server can rearrange what it was given; none of it runs, and the genuine command then runs once.
    // A command that no person signed runs where the machine's owner allows that. A refused one is not taken later.
    void withoutAPersonOnlyWhereItsOwnerSaysSo()
    {
        Honest honest;

        honest.TwoPeopleMachine::needsTwo.clear();
        REQUIRE(honest.init());

        const std::string bot = honest.f.fleet.automation("bot", { "command:run-script" }, { honest.me });

        ++honest.f.fleet.file.serial;
        honest.f.publishTrust();
        honest.tellServer();

        const auto push = [&](std::int64_t serial, const std::string& word)
        {
            Command command = Operators::script(serial, honest.me, Shell::append(word, honest.log), Shell::kName);
            command.account = "bot";
            command = test::SealedScripts::of(command, { { honest.me, honest.key.publicKey } }, bot, {});
            const auto answer = honest.call("POST", "/admin/commands", fleet::CommandSigner::sign(command, bot));

            REQUIRE_MESSAGE(answer.status == 200, answer.body.dump());

            const auto done = [&]
            {
                const Json result = honest.result(command.id);

                return !result.isNull() &&
                       (result["outcome"].asString() == "refused" || result["outcome"].asString() == "applied" ||
                        result["outcome"].asString() == "failed");
            };

            REQUIRE(honest.until(done));
            return honest.result(command.id);
        };

        honest.start();

        const Json refused = push(10, "a");

        UPDRAFT_COMPARE(refused["code"].asString(), std::string("automation-off"));
        UPDRAFT_COMPARE(honest.ran(), std::string());
        honest.cfg.automationEnabled = true;
        honest.start();
        REQUIRE(runUntilIdle(*honest.engine)); // its first install

        const Json ran = push(11, "b");

        REQUIRE_MESSAGE(ran["outcome"].asString() == "applied", ran.dump());

        const auto ranSecond = [&]
        {
            return base::Text::trimmed(honest.ran()) == "b";
        };

        REQUIRE(honest.until(ranSecond)); // "applied" says it was started
    }

    void aLyingServerCannotMakeAnythingRun()
    {
        Liar liar;

        REQUIRE(liar.init());
        liar.start();

        const Command command = liar.script(10, "good");
        Command inTheNameOfLee = command;
        inTheNameOfLee.account = liar.lee.id();
        const std::string good = Operators::envelope(command, { &liar.alex, &liar.sam });

        const auto edit = [&](const std::function<void(fleet::CommandEnvelope&)>& change)
        {
            auto envelope = *fleet::CommandEnvelope::parse(good);

            change(envelope);
            return envelope.dump();
        };

        const Json raw = *Json::parse(good);

        const auto field = [](auto& e)
        {
            e.signatures.pop_back();
        };

        const auto dropFirstSignature = [](auto& e)
        {
            e.signatures.erase(e.signatures.begin());
        };

        const auto copyFirstSignature = [](auto& e)
        {
            e.signatures[1] = e.signatures[0];
        };

        const auto repeatFirstSignature = [](auto& e)
        {
            e.signatures.push_back(e.signatures[0]);
            e.signatures.erase(e.signatures.begin() + 1);
        };

        const auto copySignatureBytes = [](auto& e)
        {
            e.signatures[1].signature = e.signatures[0].signature;
        };

        const auto swapSignatureBytes = [](auto& e)
        {
            std::swap(e.signatures[0].signature, e.signatures[1].signature);
        };

        const auto changeId = [](auto& e)
        {
            e.payload.replace(e.payload.find("cmd-10"), 6, "cmd-11");
        };

        const auto changeFormat = [](auto& e)
        {
            e.payload.replace(e.payload.find("\"v\":2"), 5, "\"v\":1");
        };

        const auto changeAccount = [&](auto& e)
        {
            e.payload.replace(e.payload.find(liar.alex.id()), liar.alex.id().size(), liar.lee.id());
        };

        const std::vector<std::string> attacks =
        {
            edit(field), // stripped
            edit(dropFirstSignature),
            Operators::stripped(good, 0), // stripped to the old form
            Operators::stripped(good, 1),
            Json(raw).set("signature", raw["signatures"][0]["signature"]).dump(), // both forms at once
            edit(copyFirstSignature),                                             // one key twice
            edit(repeatFirstSignature),
            edit(copySignatureBytes), // under the other's name
            edit(swapSignatureBytes), // swapped
            edit(changeId),           // changed payload
            edit(changeFormat),
            Operators::envelope(command, { &liar.alex, &liar.kim }), // a key not allowed this action
            Operators::envelope(command, { &liar.alex, &liar.stranger }),
            Operators::envelope(command, { &liar.stranger }),
            edit(changeAccount), // in another's name
            Operators::envelope(inTheNameOfLee, { &liar.alex, &liar.sam }),
            Operators::sign(command, liar.alex), // made for one
            liar.f.sign(command),                // the publisher
            Operators::envelopeOf(fleet::CommandCodec::encode(command), { &liar.alex, &liar.sam }),
            R"({"payload":"","signatures":[]})",
            "{}",
            "[]",
            "null",
            "7",
        };

        for (const std::string& a : attacks)
        {
            liar.send({ a });
            liar.poll(250);
            CAPTURE(a);
            REQUIRE(liar.ran().empty());
        }

        liar.send(attacks);
        liar.poll(500);
        REQUIRE(liar.ran().empty());

        std::vector<std::string> mixed = attacks;

        const auto swapSignatures = [](auto& e)
        {
            std::swap(e.signatures[0], e.signatures[1]);
        };

        mixed.push_back(edit(swapSignatures)); // reordered: the same command
        mixed.push_back(good);
        liar.send(mixed);

        const auto done = [&]
        {
            return liar.ran() == "good\n";
        };

        REQUIRE(liar.until(done));
        liar.poll(600);
        liar.send(
        {
            good, Operators::envelope(command, { &liar.alex, &liar.lee }),
            Operators::envelope(liar.script(9, "older"), { &liar.alex, &liar.sam })
        }); // replays
        liar.poll(600);
        liar.start();
        liar.poll(600);
        UPDRAFT_COMPARE(liar.ran(), std::string("good\n"));
    }

    void whatOnePersonApprovedDoesNotComeBack()
    {
        Liar liar;
        liar.needsTwo = {};

        REQUIRE(liar.init());
        liar.start();

        const std::string old = Operators::sign(liar.script(10, "old"), liar.alex);

        liar.send({ old });

        const auto done = [&]
        {
            return liar.ran() == "old\n";
        };

        REQUIRE(liar.until(done));

        // now two people are wanted: the old command stays used, and one signature is not enough for a new one
        liar.needsTwo = { "run-script" };
        liar.publishTrust();
        liar.start();
        REQUIRE(runUntilIdle(*liar.engine));
        liar.send({ old, Operators::sign(liar.script(11, "one"), liar.alex) });
        liar.poll(700);
        UPDRAFT_COMPARE(liar.ran(), std::string("old\n"));
        liar.send({ Operators::envelope(liar.script(12, "two"), { &liar.alex, &liar.sam }) });

        const auto ranBoth = [&]
        {
            return liar.ran() == "old\ntwo\n";
        };

        REQUIRE(liar.until(ranBoth));
    }

    // The first person asked for a second one: that holds also where the fleet would be content with one.
    void aCommandMadeForTwoNeedsBothEverywhere()
    {
        Liar liar;
        liar.needsTwo = {};

        REQUIRE(liar.init());
        liar.start();

        const std::string both = Operators::envelope(liar.script(10, "both"), { &liar.alex, &liar.sam });

        liar.send(
        {
            Operators::stripped(both, 0), Operators::stripped(both, 1),
            Operators::envelope(liar.script(10, "no"), { &liar.alex })
        });
        liar.poll(800);
        UPDRAFT_COMPARE(liar.ran(), std::string());
        liar.send({ both });

        const auto done = [&]
        {
            return liar.ran() == "both\n";
        };

        REQUIRE(liar.until(done));
    }

    // The whole way: signed and encrypted, planned by the machine, run at its time under an id of its own, and read on
    // the server.
    void aScriptWithTimesRunsByItselfAndAMessageWaits()
    {
        Honest honest;
        honest.TwoPeopleMachine::needsTwo = {};
        honest.alex.actions = { "run-script", "message", "job" };

        REQUIRE(honest.init());

        base::TimePoint now = base::Time::now();

        honest.cfg.scripts.enabled = true;

        std::string err;

        honest.engine = std::make_unique<TestEngine>(honest.cfg);

        const auto clock = [&now]
        {
            return now;
        };

        honest.engine->setClock(clock);
        REQUIRE_MESSAGE(honest.engine->start(&err), err);

        fleet::Command command = Operators::script(10, honest.me, Shell::append("tick", honest.log), Shell::kName);

        command.schedule.emplace();
        command.schedule->name = "Clean up";
        command.schedule->kind = fleet::TaskSchedule::Kind::Every;
        command.schedule->everyMinutes = 60;
        command.schedule->until = command.issued + std::chrono::hours(3);
        command.account = honest.alex.id();

        const fleet::Command sealed =
            test::SealedScripts::of(command, { { honest.me, honest.key.publicKey } }, honest.alex.pair.secretKey,
                                    { honest.alex.pair.publicKey });

        const auto push = [&](const fleet::Command& cmd)
        {
            return honest.call("POST", "/admin/commands", Operators::sign(cmd, honest.alex));
        };

        const auto sent = push(sealed);

        REQUIRE_MESSAGE(sent.status == 200, sent.body.dump());

        const auto done = [&]
        {
            return honest.result("cmd-10")["code"].asString() == "scheduled";
        };

        REQUIRE(honest.until(done));
        UPDRAFT_COMPARE(honest.ran(), std::string());

        const Json coming = honest.engine->schedules(); // for the window: which, and when next

        UPDRAFT_COMPARE(coming.size(), std::size_t(1));
        UPDRAFT_COMPARE(coming[0].size(), std::size_t(3));
        UPDRAFT_COMPARE(coming[0]["name"].asString(), std::string("Clean up"));
        UPDRAFT_COMPARE(coming[0]["next"].asString(), base::Time::toIso(command.issued + std::chrono::minutes(60)));
        now += std::chrono::minutes(60);
        honest.engine->tasks()->look();

        const auto ranTick = [&]
        {
            return honest.ran() == "tick\n";
        };

        REQUIRE(honest.until(ranTick));

        const auto runs = [&]
        {
            return honest.call("GET", "/admin/commands/cmd-10/runs").body;
        };

        const auto isRunFinal = [&]
        {
            return runs()["runs"][0]["final"].asBool();
        };

        REQUIRE(honest.until(isRunFinal));

        const Json run = runs();

        UPDRAFT_COMPARE(run["name"].asString(), std::string("Clean up"));
        UPDRAFT_COMPARE(run["runs"].size(), std::size_t(1));

        const std::string id = run["runs"][0]["command"].asString();

        UPDRAFT_COMPARE(fleet::TaskRun::taskOf(id), std::string("cmd-10"));
        UPDRAFT_COMPARE(run["runs"][0]["exit_code"].asInt(-1), std::int64_t(0));
        UPDRAFT_COMPARE(
            honest.call("GET", "/admin/commands/" + id + "/output?machine=" + honest.me).body["action"].asString(),
            std::string("run-script"));
        UPDRAFT_COMPARE(honest.result("cmd-10")["code"].asString(),
                        std::string("scheduled")); // the task itself goes on
        UPDRAFT_COMPARE(honest.call("GET", "/admin/commands/cmd-10/runs?machine=nonsense").status, 400);

        fleet::Command said = Operators::script(11, honest.me);
        said.action = fleet::CommandAction::Message;
        said.script = {};
        said.message = { "Printer", "It moved", false };
        said.account = honest.alex.id();

        now = base::Time::now() + std::chrono::minutes(59); // the server's clock is the real one
        said.issued = base::Time::now() - std::chrono::seconds(30);
        said.expires = said.issued + std::chrono::hours(4);

        const auto told = push(said);

        REQUIRE_MESSAGE(told.status == 200, told.body.dump());

        const auto isQueued = [&]
        {
            return honest.result("cmd-11")["code"].asString() == "queued";
        };

        REQUIRE(honest.until(isQueued));
        REQUIRE(honest.engine->messages()->shown("cmd-11"));

        const auto isShown = [&]
        {
            return honest.result("cmd-11")["code"].asString() == "shown";
        };

        REQUIRE(honest.until(isShown));
    }

    // A server that answers every request with the same or ever new junk gets a bounded number of answers.
    void refusalsNeverBecomeALoop()
    {
        Liar liar;

        REQUIRE(liar.init());
        liar.start();

        std::vector<std::string> junk;

        for (int i = 0; i < 60; ++i)
        {
            junk.push_back(Operators::envelope(liar.script(100 + i, "x"), { &liar.stranger }));
        }

        liar.send(junk);
        liar.engine->checkNow();
        test::Wait::wait(1500);
        CHECK(liar.count() < 12);

        const std::string all = liar.all();
        std::size_t refusals = 0;

        for (std::size_t at = all.find("\"code\":\"unknown-key\""); at != std::string::npos;
             at = all.find("\"code\":\"unknown-key\"", at + 1))
        {
            ++refusals;
        }

        UPDRAFT_COMPARE(refusals, fleet::CommandDoor::kMaxRefusals);
        REQUIRE(liar.ran().empty());
    }

    void theCommandLineApprovesFirstShowsAndApprovesSecond()
    {
        Honest honest;

        REQUIRE(honest.init());
        honest.start();

        const auto file = [&](const std::string& name, const std::string& text)
        {
            writeFile(honest.f.root + "/" + name, text);
            return honest.f.root + "/" + name;
        };

        const std::string alex = file("alex.key", base::Crypto::toBase64(honest.alex.pair.secretKey));
        const std::string sam = file("sam.key", base::Crypto::toBase64(honest.sam.pair.secretKey));
        const std::string kim = file("kim.key", base::Crypto::toBase64(honest.kim.pair.secretKey));
        const std::string stranger = file("x.key", base::Crypto::toBase64(honest.stranger.pair.secretKey));
        const std::string script = file("script", Shell::append("cli", honest.log) + "# \u202e\n");

        const auto fleetAs = [&](std::vector<std::string> args, const test::TestFleet* known)
        {
            args.insert(args.begin(), "fleet");
            args.insert(args.end(), { "--server", honest.url(), "--token-file", ::updraft::test::tokenFile("admin") });
            return ctl(args, honest, known);
        };

        const auto fleet = [&](std::vector<std::string> args)
        {
            return fleetAs(std::move(args), &honest.f.fleet);
        };

        const auto has = [](const std::string& text, const std::string& part)
        {
            return base::Text::contains(text, part);
        };

        const std::vector<std::string> push
        {
            "push", "--action", "run-script", "--interpreter", Shell::kName, "--script", script, "--machine", honest.me
        };

        const auto with = [&](std::vector<std::string> extra)
        {
            auto otherPush = push;

            otherPush.insert(otherPush.end(), extra.begin(), extra.end());
            return fleet(otherPush);
        };

        const auto one = with({ "--key", alex });

        REQUIRE_MESSAGE((one.first == 2 && has(one.second, "needs two approvals")), one.second);
        REQUIRE(has(with({ "--key", kim, "--two-people" }).second, "Kim may not approve run-script"));
        REQUIRE(has(with({ "--key", stranger, "--two-people" }).second, "belongs to no account"));

        const auto left = with({ "--key", alex, "--two-people" });

        REQUIRE_MESSAGE((left.first == 0 && has(left.second, "waiting for a second approval: cmd-")), left.second);

        const std::string id = left.second.substr(left.second.find("cmd-"), 20);
        const auto list = fleet({ "pending" });

        REQUIRE_MESSAGE((list.first == 0 && has(list.second, id) && has(list.second, "approved first by Alex from IT")),
                        list.second);

        auto without = honest.f.fleet; // somebody whose trust file does not have Alex

        const auto hasId = [&](const Account& a)
        {
            return a.id == honest.alex.id();
        };

        std::erase_if(without.file.accounts, hasId);

        const auto blind = fleetAs({ "pending" }, &without);

        REQUIRE_MESSAGE(has(blind.second, "approved first by unknown key " + honest.alex.fingerprint().substr(0, 16)),
                        blind.second);
        REQUIRE(fleetAs({ "approve", id, "--key", sam, "--yes" }, &without).first !=
                0); // what can't be checked is not signed
        REQUIRE(has(fleetAs({ "approve", id, "--key", sam, "--yes" }, nullptr).second, "root certificate"));
        REQUIRE(has(fleet({ "approve", id, "--key", alex, "--yes" }).second, "approved it first"));
        REQUIRE(has(fleet({ "approve", "cmd-nope", "--key", sam, "--yes" }).second, "is waiting"));

        const auto unsure = fleet({ "approve", id, "--key", sam }); // nobody answers the question

        REQUIRE_MESSAGE((unsure.first == 1 && has(unsure.second, "not approved")), unsure.second);
        UPDRAFT_COMPARE(honest.waiting(), std::size_t(1));

        const auto done = fleet({ "approve", id, "--key", sam, "--yes" });

        REQUIRE_MESSAGE(done.first == 0, done.second);
        REQUIRE_MESSAGE((has(done.second, "  | " + Shell::append("cli", honest.log).substr(0, 24)) &&
                         has(done.second, "<U+202E>") && has(done.second, "Targets: Machine " + honest.me)),
                        done.second);

        const auto ranCli = [&]
        {
            return honest.ran() == "cli\n";
        };

        REQUIRE(honest.until(ranCli));

        const auto second = with({ "--key", sam, "--two-people" });
        const std::string other = second.second.substr(second.second.find("cmd-"), 20);

        REQUIRE(has(fleet({ "deny", other, "--yes" }).second, "denied"));
        REQUIRE(has(fleet({ "pending" }).second, "nothing is waiting"));
        UPDRAFT_COMPARE(fleet({ "pending", "extra" }).first, 2);
    }

    // Anyone with the admin token can store a command with a huge serial. It is refused, and later pushes do not follow
    // it.
    void aHugeSerialOnTheServerDoesNotJamLaterPushes()
    {
        Honest honest;

        REQUIRE(honest.init());
        honest.alex.actions.push_back("check-now");
        honest.publishTrust();
        honest.tellServer();
        honest.start();

        Command huge = honest.script(9'000'000'000'000, "");
        huge.action = CommandAction::CheckNow;
        huge.script = {};

        huge.sealedScript.clear();
        REQUIRE(honest.call("POST", "/admin/commands", Operators::sign(huge, honest.kim)).status == 200);
        REQUIRE(honest.pushFirst(honest.script(9'000'000'000'001, "x"), honest.alex).status ==
                400); // the waiting list does not take one at all

        // the highest one machines do accept uses up Kim's own numbers only
        huge.serial = fleet::CommandVerifier::highestAllowedSerial(base::Time::now()) - 60;
        huge.id = "cmd-high";
        REQUIRE(honest.call("POST", "/admin/commands", Operators::sign(huge, honest.kim)).status == 200);

        const auto isHighApplied = [&]
        {
            return honest.result("cmd-high")["outcome"].asString() == "applied";
        };

        REQUIRE(honest.until(isHighApplied));

        const auto file = [&](const std::string& name, const std::string& text)
        {
            writeFile(honest.f.root + "/" + name, text);
            return honest.f.root + "/" + name;
        };

        const std::string alex = file("alex.key", base::Crypto::toBase64(honest.alex.pair.secretKey));
        const std::string sam = file("sam.key", base::Crypto::toBase64(honest.sam.pair.secretKey));
        const std::string script = file("script", Shell::append("after", honest.log));

        const std::vector<std::string> at
        {
            "--server", honest.url(), "--token-file", ::updraft::test::tokenFile("admin")
        };

        const auto fleet = [&](std::vector<std::string> args, bool yes = false)
        {
            args.insert(args.begin(), "fleet");
            args.insert(args.end(), at.begin(), at.end());
            return ctl(args, honest, &honest.f.fleet, yes);
        };

        const auto idIn = [](const std::string& text)
        {
            const auto found = text.find("cmd-");

            return found == std::string::npos ? text : text.substr(found, 20);
        };

        const auto one = fleet({ "push", "--action", "check-now", "--all", "--key", alex });

        REQUIRE_MESSAGE(one.first == 0, one.second);

        const auto isSecondApplied = [&]
        {
            return honest.result(idIn(one.second))["outcome"].asString() == "applied";
        };

        REQUIRE(honest.until(isSecondApplied));

        const auto two = fleet(
        {
            "push", "--action", "run-script", "--interpreter", Shell::kName, "--script", script, "--all", "--key", alex,
            "--two-people"
        },
                               true); // a script to everyone: whom that means is shown and asked

        REQUIRE_MESSAGE(two.first == 0, two.second);

        const auto done = fleet({ "approve", idIn(two.second), "--key", sam, "--yes" });

        REQUIRE_MESSAGE(done.first == 0, done.second);

        const auto ranAfter = [&]
        {
            return honest.ran() == "after\n";
        };

        REQUIRE(honest.until(ranAfter));
    }

    // A message and a schedule from the command line: what is wrong with one is said before anything is signed.
    void theCommandLineSendsMessagesAndSchedules()
    {
        Honest honest;

        REQUIRE(honest.init());
        honest.start();

        const auto file = [&](const std::string& name, const std::string& text)
        {
            writeFile(honest.f.root + "/" + name, text);
            return honest.f.root + "/" + name;
        };

        const std::string alex = file("alex.key", base::Crypto::toBase64(honest.alex.pair.secretKey));
        const std::string script = file("script", Shell::append("cli", honest.log));

        const auto push = [&](std::vector<std::string> args)
        {
            args.insert(args.begin(), { "fleet", "push" });
            args.insert(args.end(),
            {
                "--machine", honest.me, "--key", alex, "--dry-run", "--server", honest.url(), "--token-file",
                ::updraft::test::tokenFile("admin")
            });
            return ctl(args, honest, &honest.f.fleet);
        };

        const auto refuses = [&](std::vector<std::string> args, const std::string& part)
        {
            const auto r = push(std::move(args));

            REQUIRE_MESSAGE((r.first != 0 && base::Text::contains(r.second, part)), r.second);
        };

        refuses({ "--action", "message", "--text", "no title" }, "title");
        refuses({ "--action", "message", "--title", std::string(81, 'x'), "--text", "long" }, "80");

        const std::vector<std::string> run
        {
            "--action", "run-script", "--interpreter", Shell::kName, "--script", script
        };

        const auto timed = [&](std::vector<std::string> extra)
        {
            extra.insert(extra.begin(), run.begin(), run.end());
            return extra;
        };

        refuses(timed({ "--at", "03:00", "--every", "60" }), "one of --at, --every and --when");
        refuses(timed({ "--every", "60" }), "--until DATE is needed");
        refuses(timed({ "--every", "60", "--until", "2027-01-31", "--on", "mon" }), "goes with --at");

        const std::string soon =
            fleet::RuleTimes::writeDay(fleet::RuleTimes::dayOf(base::Time::now()) + std::chrono::days(60));

        refuses(timed({ "--when", "every weekday at 09:00" }), "--until DATE is needed");
        refuses(timed({ "--when", "every weekday", "--name", "Reports", "--until", soon }), "at what time");
        refuses(timed({ "--when", "every weekday at 09:00", "--on", "mon", "--until", soon }), "--on goes with --at");
        refuses(timed({ "--every", "60", "--from", soon, "--until", soon }), "--from goes with --when");

        const std::vector<std::string> words =
            timed({ "--when", "every weekday at 09:00 and 5pm", "--until", soon, "--name", "Reports" });

        refuses(words, "next runs, by each machine's own clock:\n");
        refuses(words, " 17:00\n");
        refuses(words, "needs two approvals"); // and only that

        const auto none = ctl(
        {
            "fleet", "runs", "--command", "cmd-nope", "--server", honest.url(), "--token-file",
            ::updraft::test::tokenFile("admin")
        },
                              honest, &honest.f.fleet);

        REQUIRE_MESSAGE(none.first != 0, none.second);
    }

    // Whatever carries a command out is told who signed it, as verified, before it starts; nothing unverified gets that
    // far.
    void handlersAreToldWhoApproved()
    {
        struct Target : CommandTarget
        {
            std::string by;
            std::vector<std::string> seen;

            void beginSigned(const fleet::ApprovedBy& b) override { by = b.describe(); }

            void checkNow() override { seen.push_back("check-now for " + by); }

            void setPaused(bool) override {}

            std::string deferralReason() const override { return {}; }

            std::vector<std::string> productNames() const override { return {}; }

            void acceptLicense(const std::string&, const std::string&) override {}

            bool install(const std::string&, const std::string&) override { return false; }

            bool rollback(const std::string&, const std::string&) override { return false; }
        } target;

        const Operator kim
        {
            "Kim",
            { "check-now" }
        };

        const Operator lee
        {
            "",
            { "check-now" }
        };

        Command command = Operators::script(1, "00112233aabbccdd");
        command.action = CommandAction::CheckNow;
        command.script = {};

        const fleet::CommandContext ctx
        {
            "00112233aabbccdd",
            {},
            base::Time::now(),
            {},
            {}
        };

        const Trust trust = Operators::trust({ &kim, &lee });
        const auto both = fleet::CommandVerifier::verify(Operators::envelope(command, { &lee, &kim }), trust, ctx);

        UPDRAFT_COMPARE(CommandExecutor(target).run(both).outcome, std::string("applied"));

        const auto single = fleet::CommandVerifier::verify(Operators::sign(command, kim), trust, ctx);

        UPDRAFT_COMPARE(CommandExecutor(target).run(single).outcome, std::string("applied"));

        const auto refused = fleet::CommandVerifier::verify(Operators::envelope(command, { &kim }), trust, ctx);

        UPDRAFT_COMPARE(CommandExecutor(target).run(refused).code, std::string("unverified"));
        REQUIRE((target.seen == std::vector<std::string>{ "check-now for Kim and " + lee.id(), "check-now for Kim" }));
    }

    // Damaged state lets nothing in, for either kind.
    void anUnreadableSerialStopsEverything()
    {
        Liar liar;

        REQUIRE(liar.init());
        liar.start(); // makes the database

        const std::string path = liar.cfg.stateDir + "/updraft.db";

        liar.engine.reset();

        for (const char* setting : { "command.serials", "command.serials.cosigned" })
        {
            {
                StateDb db;

                REQUIRE(db.open(path));
                REQUIRE(db.setSetting(setting, "12x"));
            }

            liar.start();
            liar.send({ Operators::envelope(liar.script(10, "x"), { &liar.alex, &liar.sam }) });
            liar.poll(500);
            UPDRAFT_COMPARE(liar.ran(), std::string());
            liar.engine.reset();

            StateDb db;

            REQUIRE(db.open(path));
            REQUIRE(db.setSetting(setting, ""));
        }
    }
};

UPDRAFT_CASE(TstTwoPeople, aNewKeyApprovesInPlaceOfTheOld)
UPDRAFT_CASE(TstTwoPeople, aCommandRunsOnlyOnceTwoPeopleApprovedIt)
UPDRAFT_CASE(TstTwoPeople, theSecondSignatureWakesTheMachine)
UPDRAFT_CASE(TstTwoPeople, laterSingleCommandsDoNotBlockAWaitingOne)
UPDRAFT_CASE(TstTwoPeople, approvingOutOfOrderNeverRunsTheOlderOne)
UPDRAFT_CASE(TstTwoPeople, theServerKeepsJunkOutOfTheSecondPlace)
UPDRAFT_CASE(TstTwoPeople, denyingTakesItOffTheList)
UPDRAFT_CASE(TstTwoPeople, expiryDuringTheWaitEndsIt)
UPDRAFT_CASE(TstTwoPeople, refusalsReachTheHistoryOnce)
UPDRAFT_CASE(TstTwoPeople, withoutAPersonOnlyWhereItsOwnerSaysSo)
UPDRAFT_CASE(TstTwoPeople, aLyingServerCannotMakeAnythingRun)
UPDRAFT_CASE(TstTwoPeople, whatOnePersonApprovedDoesNotComeBack)
UPDRAFT_CASE(TstTwoPeople, aCommandMadeForTwoNeedsBothEverywhere)
UPDRAFT_CASE(TstTwoPeople, aScriptWithTimesRunsByItselfAndAMessageWaits)
UPDRAFT_CASE(TstTwoPeople, refusalsNeverBecomeALoop)
UPDRAFT_CASE(TstTwoPeople, theCommandLineSendsMessagesAndSchedules)
UPDRAFT_CASE(TstTwoPeople, theCommandLineApprovesFirstShowsAndApprovesSecond)
UPDRAFT_CASE(TstTwoPeople, aHugeSerialOnTheServerDoesNotJamLaterPushes)
UPDRAFT_CASE(TstTwoPeople, handlersAreToldWhoApproved)
UPDRAFT_CASE(TstTwoPeople, anUnreadableSerialStopsEverything)
