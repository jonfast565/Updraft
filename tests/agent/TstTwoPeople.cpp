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
    test::Process p;
    base::Environment env = base::Environment::system();

    if (known)
    {
        known->tell(of.f.root + "/cli", &env); // whose fleet it is
    }
    else
    {
        env.insert("UPDRAFT_ROOT", of.f.root + "/none.pem");
    }

    p.setProcessEnvironment(env);

    if (yes)
    {
        const test::Answered::Call c = test::Answered::yes(UPDRAFTCTL_EXE, args);
        p.start(c.program, c.args);
    }
#ifdef _WIN32
    else
    {
        p.start(UPDRAFTCTL_EXE, args);
    }
#else // nothing to read, whatever runs the suite: a question gets no answer
    else
    {
        std::vector<std::string> all{ "-c", "exec \"$0\" \"$@\" </dev/null", UPDRAFTCTL_EXE };
        all.insert(all.end(), args.begin(), args.end());
        p.start("/bin/sh", all);
    }
#endif

    if (!p.waitForStarted(5000))
    {
        return { -1, {} };
    }

    test::DeadlineTimer limit(60000);
    while (p.state() != test::Process::NotRunning && !limit.hasExpired())
    {
        test::Wait::wait(20);
    }

    return { p.exitCode(), std::string(p.readAllStandardOutput() + p.readAllStandardError()) };
}

}

class TstTwoPeople
{
public:
    void aCommandRunsOnlyOnceTwoPeopleApprovedIt()
    {
        Honest m;
        REQUIRE(m.init());
        m.start();
        const Command c = m.script(10, "both");
        const auto pushed = m.pushFirst(c, m.alex);
        REQUIRE_MESSAGE(pushed.status == 200, pushed.body.dump());
        m.poll(1000);
        UPDRAFT_COMPARE(m.ran(), std::string()); // waiting: no agent is sent it
        UPDRAFT_COMPARE(m.waiting(), std::size_t(1));
        const auto ok = m.approve(c.id, m.sam);
        REQUIRE_MESSAGE(ok.status == 200, ok.body.dump());
        UPDRAFT_COMPARE(m.waiting(), std::size_t(0));
        const auto done = [&]
        {
            return m.result(c.id)["final"].asBool();
        };

        REQUIRE(m.until(done));
        const Json r = m.result(c.id);
        UPDRAFT_COMPARE(r["outcome"].asString(), std::string("applied"));
        UPDRAFT_COMPARE(r["signers"].size(), std::size_t(2)); // kept from the first result to the last
        UPDRAFT_COMPARE(r["signers"][0].asString(), m.alex.fingerprint());
        UPDRAFT_COMPARE(r["signers"][1].asString(), m.sam.fingerprint());
        UPDRAFT_COMPARE(m.call("GET", "/admin/jobs").body["jobs"][0]["signers"].size(), std::size_t(2));
        const std::string sent = FleetServerTest::bodies(*m.server);
        REQUIRE(!base::Text::contains(sent, "Alex from IT")); // names stay on the machine
        REQUIRE(!base::Text::contains(sent, base::Crypto::toBase64(m.alex.pair.publicKey)));
        m.poll(600);
        m.start();
        m.poll(600);
        UPDRAFT_COMPARE(m.ran(), std::string("both\n")); // once, also across a restart
    }

    // Alex has a new key. The trust file comes in the same answer as the command that needs it, and the two keys are
    // still one person.
    void aNewKeyApprovesInPlaceOfTheOld()
    {
        Liar m;
        REQUIRE(m.init());
        m.start();
        const Operator next = Operator::everything(); // the new key; the account stays
        const auto by = [&](std::int64_t serial, const std::string& word, const std::vector<const Operator*>& who)
        {
            Command c = m.script(serial, word);
            c.account = m.alex.id();
            return Operators::envelope(c, who);
        };

        m.send({ by(9, "alone", { &m.alex, &next }), by(10, "both", { &next, &m.sam }) });
        m.poll(600);
        UPDRAFT_COMPARE(m.ran(), std::string()); // nobody has said whose key that is
        m.start();                               // refusals are remembered until then
        m.f.fleet.certify(m.alex.id(), 90 * test::TestFleet::kDay, next.pair);
        ++m.f.fleet.file.serial;
        m.handOver();
        const auto done = [&]
        {
            return !m.ran().empty();
        };

        REQUIRE(m.until(done));
        m.poll(300);
        UPDRAFT_COMPARE(m.ran(), std::string("both\n"));

        auto& certificates = m.f.fleet.account(m.alex.id()).certificates;
        certificates.erase(certificates.begin());
        ++m.f.fleet.file.serial;
        m.handOver();
        m.send({ by(11, "old", { &m.alex, &m.sam }) });
        m.poll(800);
        UPDRAFT_COMPARE(m.ran(), std::string("both\n"));
        m.send({ by(12, "new", { &next, &m.sam }) });
        const auto ranBoth = [&]
        {
            return m.ran() == "both\nnew\n";
        };

        REQUIRE(m.until(ranBoth));
    }

    // With report.live the second signature is what the machine hears of.
    void theSecondSignatureWakesTheMachine()
    {
        Honest m;
        REQUIRE(m.init());
        m.cfg.report.live = true;
        m.start();
        m.poll(500);
        const Command c = m.script(10, "both");
        UPDRAFT_COMPARE(m.pushFirst(c, m.alex).status, 200);
        test::Wait::wait(500);
        UPDRAFT_COMPARE(m.ran(), std::string());
        UPDRAFT_COMPARE(m.approve(c.id, m.sam).status, 200);
        UPDRAFT_TRY_COMPARE(m.ran(), std::string("both\n"), 10000); // without another check
    }

    // Commands one person signs go on during the wait; they neither block the waiting one nor are blocked by it.
    void laterSingleCommandsDoNotBlockAWaitingOne()
    {
        Honest m;
        REQUIRE(m.init());
        m.start();
        REQUIRE(m.pushFirst(m.script(10, "waited"), m.alex).status == 200);
        Command pause = m.script(11, "");
        pause.action = CommandAction::Pause;
        pause.script = {};
        pause.sealedScript.clear();
        REQUIRE(m.call("POST", "/admin/commands", Operators::sign(pause, m.alex)).status == 200);
        const auto done = [&]
        {
            return m.result("cmd-11")["outcome"].asString() == "applied";
        };

        REQUIRE(m.until(done));
        REQUIRE(m.approve("cmd-10", m.sam).status == 200);
        const auto ranWaited = [&]
        {
            return m.ran() == "waited\n";
        };

        REQUIRE(m.until(ranWaited));
        // the other lane still only goes up
        Command resume = pause;
        resume.action = CommandAction::Resume;
        resume.serial = 9;
        resume.id = "cmd-9";
        REQUIRE(m.call("POST", "/admin/commands", Operators::sign(resume, m.alex)).status == 200);
        m.poll(600);
        REQUIRE(m.result("cmd-9").isNull());
        // a serial that is waiting is taken for both kinds, so nothing is in the way when the second signature comes
        REQUIRE(m.pushFirst(m.script(20, "x"), m.alex).status == 200);
        pause.serial = 20;
        REQUIRE(m.call("POST", "/admin/commands", Operators::sign(pause, m.alex)).status == 400);
    }

    // Among commands of one account that two people sign, the newer retires the older on the same machine: never out of
    // order.
    void approvingOutOfOrderNeverRunsTheOlderOne()
    {
        Honest m;
        REQUIRE(m.init());
        m.start();
        REQUIRE(m.pushFirst(m.script(10, "older"), m.alex).status == 200);
        REQUIRE(m.pushFirst(m.script(12, "newer"), m.alex).status == 200);
        REQUIRE(m.approve("cmd-12", m.sam).status == 200);
        const auto done = [&]
        {
            return m.ran() == "newer\n";
        };

        REQUIRE(m.until(done));
        REQUIRE(m.approve("cmd-10", m.lee).status == 200);
        m.poll(800);
        UPDRAFT_COMPARE(m.ran(), std::string("newer\n"));
    }

    void theServerKeepsJunkOutOfTheSecondPlace()
    {
        Honest m;
        REQUIRE(m.init());
        const Command c = m.script(10, "x");
        const std::string good = Honest::first(c, m.alex);
        const Json body = *Json::parse(good);

        for (const Operator* no : { &m.stranger, &m.kim })
        {
            REQUIRE(m.pushFirst(c, *no).status == 400); // no account, and not for this
        }

        REQUIRE(m.call("POST", "/admin/pending",
                       Json(body).set("envelope", *Json::parse(Operators::envelope(c, { &m.alex, &m.sam }))).dump())
                    .status == 400);
        REQUIRE(m.call("POST", "/admin/pending",
                       Json(body)
                           .set("envelope",
                                *Json::parse(Operators::envelopeOf(fleet::CommandCodec::encode(c), { &m.alex })))
                           .dump())
                    .status == 400);
        REQUIRE(m.call("POST", "/admin/pending", "junk").status == 400);
        REQUIRE(m.call("POST", "/admin/pending", good).status == 200);
        REQUIRE(m.call("POST", "/admin/pending", good).status == 400);
        // nor does either form of a command made for two get in by the other door
        const std::string envelope = body["envelope"].dump();
        REQUIRE(m.call("POST", "/admin/commands", envelope).status == 400);
        REQUIRE(m.call("POST", "/admin/commands", Operators::stripped(envelope)).status == 400);
        REQUIRE(m.call("POST", "/admin/commands", Operators::envelope(m.script(11, "y"), { &m.alex, &m.sam })).status ==
                400);
        const std::string at = "/admin/pending/cmd-10/cosign";
        const auto second = [&](const Operator& by, const std::string& payload)
        {
            const auto s = fleet::CommandSigner::signPayload(payload, by.pair.secretKey);
            return Json().set("key", s->key).set("signature", base::Crypto::toBase64(s->signature));
        };

        const std::string payload = fleet::CommandEnvelope::parse(envelope)->payload;
        REQUIRE(m.call("POST", at, second(m.alex, payload).dump()).status == 400);      // the same key again
        REQUIRE(m.call("POST", at, second(m.sam, payload + " ").dump()).status == 400); // other bytes
        REQUIRE(m.call("POST", at, second(m.sam, payload).set("key", m.lee.fingerprint()).dump()).status ==
                400); // under another name
        REQUIRE(m.call("POST", at, second(m.alex, payload).set("key", m.sam.fingerprint()).dump()).status == 400);

        for (const Operator* no : { &m.stranger, &m.kim })
        {
            REQUIRE(m.call("POST", at, second(*no, payload).dump()).status == 400);
        }

        REQUIRE(m.call("POST", at, "{}").status == 400);
        REQUIRE(m.call("GET", at).status == 405);
        REQUIRE(test::Fetch::run("GET", m.url() + "/admin/pending", "agents").status == 401);
        UPDRAFT_COMPARE(m.waiting(), std::size_t(1)); // none of that took its place
        REQUIRE(m.call("POST", at, second(m.sam, payload).dump()).status == 200);
        REQUIRE(m.call("POST", at, second(m.lee, payload).dump()).status == 400); // no longer waiting
    }

    void denyingTakesItOffTheList()
    {
        Honest m;
        REQUIRE(m.init());
        m.start();
        REQUIRE(m.pushFirst(m.script(10, "no"), m.alex).status == 200);
        REQUIRE(m.call("POST", "/admin/pending/cmd-10/decline").status == 200);
        REQUIRE(m.call("POST", "/admin/pending/cmd-10/decline").status == 404);
        UPDRAFT_COMPARE(m.waiting(), std::size_t(0));
        REQUIRE(m.approve("cmd-10", m.sam).status == 0);
        m.poll(500);
        UPDRAFT_COMPARE(m.ran(), std::string());
    }

    void expiryDuringTheWaitEndsIt()
    {
        Honest m;
        REQUIRE(m.init());
        Command c = m.script(10, "late");
        c.expires = base::Time::now() + std::chrono::milliseconds(2500);
        REQUIRE(m.pushFirst(c, m.alex).status == 200);
        auto review = fleet::CommandReview::openAll(m.call("GET", "/admin/pending").body, m.f.fleet.trust(),
                                                    base::Time::now(), nullptr);
        REQUIRE(review.size() == 1);
        review[0].setScript(*sealed_script::ScriptSealer::open(review[0].command(), m.sam.pair.secretKey, nullptr));
        const std::string body =
            review[0].approve(m.sam.pair.secretKey, base::Time::now()).body; // signed in time, sent late
        REQUIRE(!body.empty());
        test::Wait::wait(2700);
        REQUIRE(m.call("POST", "/admin/pending/cmd-10/cosign", body).status == 400);
        UPDRAFT_COMPARE(m.waiting(), std::size_t(0));
        // and an agent that is sent it anyway refuses it
        Liar l;
        REQUIRE(l.init());
        l.start();
        Command late = l.script(10, "late");
        late.expires = base::Time::now() - std::chrono::seconds(1);
        l.send({ Operators::envelope(late, { &l.alex, &l.sam }) });
        l.poll(700);
        UPDRAFT_COMPARE(l.ran(), std::string());
    }

    // What the operators learn when an agent will not take a command, and that asking again does not go on for ever.
    void refusalsReachTheHistoryOnce()
    {
        Honest m;
        REQUIRE(m.init(false)); // a server without the trust file passes on what it can't check
        m.start();
        const auto push = [&](const Command& c, const Operator& by)
        {
            return m.call("POST", "/admin/commands", Operators::sign(c, by)).status;
        };

        REQUIRE(push(m.script(10, "a"), m.stranger) == 200);
        REQUIRE(push(m.script(11, "b"), m.alex) == 200);
        Command check = m.script(12, "");
        check.action = CommandAction::CheckNow;
        check.script = {};
        check.sealedScript.clear();
        REQUIRE(push(check, m.alex) == 200);
        check.id = "cmd-13";
        check.serial = 9'000'000'000'000;
        REQUIRE(push(check, m.kim) == 200);
        REQUIRE(push(m.script(14, "c"), m.f.publisher) == 200); // it may publish, and nothing else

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
                return !m.result(id).isNull();
            };

            REQUIRE(m.until(done));
            UPDRAFT_COMPARE(m.result(id)["outcome"].asString(), std::string("refused"));
            UPDRAFT_COMPARE(m.result(id)["code"].asString(), code);
        }

        UPDRAFT_COMPARE(m.result("cmd-11")["signers"][0].asString(), m.alex.fingerprint());
        UPDRAFT_COMPARE(m.result("cmd-10")["signers"][0].asString(), m.stranger.fingerprint()); // the key it names
        UPDRAFT_COMPARE(m.ran(), std::string());
        m.server->clearReceivedBodies();
        test::Wait::wait(800); // nobody polls: nothing should be going back and forth
        CHECK(FleetServerTest::count(*m.server) <= 3);
        m.poll(500);
        REQUIRE(!base::Text::contains(FleetServerTest::bodies(*m.server), "\"outcome\":\"refused\""));
        REQUIRE(base::Text::contains(FleetServerTest::bodies(*m.server), "\"refused\":["));
        // refused commands do not use up serials: a good one below them still runs
        m.tellServer();
        REQUIRE(m.pushFirst(m.script(9, "ok"), m.alex).status == 200);
        REQUIRE(m.approve("cmd-9", m.sam).status == 200);
        const auto ranOk = [&]
        {
            return m.ran() == "ok\n";
        };

        REQUIRE(m.until(ranOk));
    }

    // Every way a server can rearrange what it was given; none of it runs, and the genuine command then runs once.
    // A command that no person signed runs where the machine's owner allows that. A refused one is not taken later.
    void withoutAPersonOnlyWhereItsOwnerSaysSo()
    {
        Honest m;
        m.TwoPeopleMachine::needsTwo.clear();
        REQUIRE(m.init());
        const std::string bot = m.f.fleet.automation("bot", { "command:run-script" }, { m.me });
        ++m.f.fleet.file.serial;
        m.f.publishTrust();
        m.tellServer();
        const auto push = [&](std::int64_t serial, const std::string& word)
        {
            Command c = Operators::script(serial, m.me, Shell::append(word, m.log), Shell::kName);
            c.account = "bot";
            c = test::SealedScripts::of(c, { { m.me, m.key.publicKey } }, bot, {});
            const auto a = m.call("POST", "/admin/commands", fleet::CommandSigner::sign(c, bot));
            REQUIRE_MESSAGE(a.status == 200, a.body.dump());
            const auto done = [&]
            {
                const Json r = m.result(c.id);
                return !r.isNull() && (r["outcome"].asString() == "refused" || r["outcome"].asString() == "applied" ||
                                       r["outcome"].asString() == "failed");
            };

            REQUIRE(m.until(done));
            return m.result(c.id);
        };

        m.start();
        const Json refused = push(10, "a");
        UPDRAFT_COMPARE(refused["code"].asString(), std::string("automation-off"));
        UPDRAFT_COMPARE(m.ran(), std::string());
        m.cfg.automationEnabled = true;
        m.start();
        REQUIRE(runUntilIdle(*m.engine)); // its first install
        const Json ran = push(11, "b");
        REQUIRE_MESSAGE(ran["outcome"].asString() == "applied", ran.dump());
        const auto ranSecond = [&]
        {
            return base::Text::trimmed(m.ran()) == "b";
        };

        REQUIRE(m.until(ranSecond)); // "applied" says it was started
    }

    void aLyingServerCannotMakeAnythingRun()
    {
        Liar m;
        REQUIRE(m.init());
        m.start();
        const Command c = m.script(10, "good");
        Command inTheNameOfLee = c;
        inTheNameOfLee.account = m.lee.id();
        const std::string good = Operators::envelope(c, { &m.alex, &m.sam });
        const auto edit = [&](const std::function<void(fleet::CommandEnvelope&)>& change)
        {
            auto e = *fleet::CommandEnvelope::parse(good);
            change(e);
            return e.dump();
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
            e.payload.replace(e.payload.find(m.alex.id()), m.alex.id().size(), m.lee.id());
        };

        const std::vector<std::string> attacks =
        {
            edit(field), // stripped
            edit(dropFirstSignature),
            Operators::stripped(good, 0), // stripped to the old form
            Operators::stripped(good, 1),
            Json(raw).set("signature", raw["signatures"][0]["signature"]).dump(), // both forms at once
            edit(copyFirstSignature),                                                             // one key twice
            edit(repeatFirstSignature),
            edit(copySignatureBytes), // under the other's name
            edit(swapSignatureBytes), // swapped
            edit(changeId), // changed payload
            edit(changeFormat),
            Operators::envelope(c, { &m.alex, &m.kim }), // a key not allowed this action
            Operators::envelope(c, { &m.alex, &m.stranger }),
            Operators::envelope(c, { &m.stranger }),
            edit(changeAccount), // in another's name
            Operators::envelope(inTheNameOfLee, { &m.alex, &m.sam }),
            Operators::sign(c, m.alex), // made for one
            m.f.sign(c),                // the publisher
            Operators::envelopeOf(fleet::CommandCodec::encode(c), { &m.alex, &m.sam }),
            R"({"payload":"","signatures":[]})",
            "{}",
            "[]",
            "null",
            "7",
        };

        for (const std::string& a : attacks)
        {
            m.send({ a });
            m.poll(250);
            CAPTURE(a);
            REQUIRE(m.ran().empty());
        }

        m.send(attacks);
        m.poll(500);
        REQUIRE(m.ran().empty());
        std::vector<std::string> mixed = attacks;
        const auto swapSignatures = [](auto& e)
        {
            std::swap(e.signatures[0], e.signatures[1]);
        };

        mixed.push_back(edit(swapSignatures)); // reordered: the same command
        mixed.push_back(good);
        m.send(mixed);
        const auto done = [&]
        {
            return m.ran() == "good\n";
        };

        REQUIRE(m.until(done));
        m.poll(600);
        m.send(
        {
            good, Operators::envelope(c, { &m.alex, &m.lee }),
            Operators::envelope(m.script(9, "older"), { &m.alex, &m.sam })
        }); // replays
        m.poll(600);
        m.start();
        m.poll(600);
        UPDRAFT_COMPARE(m.ran(), std::string("good\n"));
    }

    void whatOnePersonApprovedDoesNotComeBack()
    {
        Liar m;
        m.needsTwo = {};
        REQUIRE(m.init());
        m.start();
        const std::string old = Operators::sign(m.script(10, "old"), m.alex);
        m.send({ old });
        const auto done = [&]
        {
            return m.ran() == "old\n";
        };

        REQUIRE(m.until(done));
        // now two people are wanted: the old command stays used, and one signature is not enough for a new one
        m.needsTwo = { "run-script" };
        m.publishTrust();
        m.start();
        REQUIRE(runUntilIdle(*m.engine));
        m.send({ old, Operators::sign(m.script(11, "one"), m.alex) });
        m.poll(700);
        UPDRAFT_COMPARE(m.ran(), std::string("old\n"));
        m.send({ Operators::envelope(m.script(12, "two"), { &m.alex, &m.sam }) });
        const auto ranBoth = [&]
        {
            return m.ran() == "old\ntwo\n";
        };

        REQUIRE(m.until(ranBoth));
    }

    // The first person asked for a second one: that holds also where the fleet would be content with one.
    void aCommandMadeForTwoNeedsBothEverywhere()
    {
        Liar m;
        m.needsTwo = {};
        REQUIRE(m.init());
        m.start();
        const std::string both = Operators::envelope(m.script(10, "both"), { &m.alex, &m.sam });
        m.send(
        {
            Operators::stripped(both, 0), Operators::stripped(both, 1),
            Operators::envelope(m.script(10, "no"), { &m.alex })
        });
        m.poll(800);
        UPDRAFT_COMPARE(m.ran(), std::string());
        m.send({ both });
        const auto done = [&]
        {
            return m.ran() == "both\n";
        };

        REQUIRE(m.until(done));
    }

    // The whole way: signed and encrypted, planned by the machine, run at its time under an id of its own, and read on
    // the server.
    void aScriptWithTimesRunsByItselfAndAMessageWaits()
    {
        Honest m;
        m.TwoPeopleMachine::needsTwo = {};
        m.alex.actions = { "run-script", "message", "job" };
        REQUIRE(m.init());
        base::TimePoint now = base::Time::now();
        m.cfg.scripts.enabled = true;
        std::string err;
        m.engine = std::make_unique<TestEngine>(m.cfg);
        const auto clock = [&now]
        {
            return now;
        };

        m.engine->setClock(clock);
        REQUIRE_MESSAGE(m.engine->start(&err), err);
        fleet::Command c = Operators::script(10, m.me, Shell::append("tick", m.log), Shell::kName);
        c.schedule.emplace();
        c.schedule->name = "Clean up";
        c.schedule->kind = fleet::TaskSchedule::Kind::Every;
        c.schedule->everyMinutes = 60;
        c.schedule->until = c.issued + std::chrono::hours(3);
        c.account = m.alex.id();
        const fleet::Command sealed =
            test::SealedScripts::of(c, { { m.me, m.key.publicKey } }, m.alex.pair.secretKey, { m.alex.pair.publicKey });
        const auto push = [&](const fleet::Command& cmd)
        {
            return m.call("POST", "/admin/commands", Operators::sign(cmd, m.alex));
        };

        const auto sent = push(sealed);
        REQUIRE_MESSAGE(sent.status == 200, sent.body.dump());
        const auto done = [&]
        {
            return m.result("cmd-10")["code"].asString() == "scheduled";
        };

        REQUIRE(m.until(done));
        UPDRAFT_COMPARE(m.ran(), std::string());
        const Json coming = m.engine->schedules(); // for the window: which, and when next
        UPDRAFT_COMPARE(coming.size(), std::size_t(1));
        UPDRAFT_COMPARE(coming[0].size(), std::size_t(3));
        UPDRAFT_COMPARE(coming[0]["name"].asString(), std::string("Clean up"));
        UPDRAFT_COMPARE(coming[0]["next"].asString(), base::Time::toIso(c.issued + std::chrono::minutes(60)));
        now += std::chrono::minutes(60);
        m.engine->tasks()->look();
        const auto ranTick = [&]
        {
            return m.ran() == "tick\n";
        };

        REQUIRE(m.until(ranTick));
        const auto runs = [&]
        {
            return m.call("GET", "/admin/commands/cmd-10/runs").body;
        };

        const auto isRunFinal = [&]
        {
            return runs()["runs"][0]["final"].asBool();
        };

        REQUIRE(m.until(isRunFinal));
        const Json run = runs();
        UPDRAFT_COMPARE(run["name"].asString(), std::string("Clean up"));
        UPDRAFT_COMPARE(run["runs"].size(), std::size_t(1));
        const std::string id = run["runs"][0]["command"].asString();
        UPDRAFT_COMPARE(fleet::TaskRun::taskOf(id), std::string("cmd-10"));
        UPDRAFT_COMPARE(run["runs"][0]["exit_code"].asInt(-1), std::int64_t(0));
        UPDRAFT_COMPARE(m.call("GET", "/admin/commands/" + id + "/output?machine=" + m.me).body["action"].asString(),
                        std::string("run-script"));
        UPDRAFT_COMPARE(m.result("cmd-10")["code"].asString(), std::string("scheduled")); // the task itself goes on
        UPDRAFT_COMPARE(m.call("GET", "/admin/commands/cmd-10/runs?machine=nonsense").status, 400);

        fleet::Command said = Operators::script(11, m.me);
        said.action = fleet::CommandAction::Message;
        said.script = {};
        said.message = { "Printer", "It moved", false };
        said.account = m.alex.id();
        now = base::Time::now() + std::chrono::minutes(59); // the server's clock is the real one
        said.issued = base::Time::now() - std::chrono::seconds(30);
        said.expires = said.issued + std::chrono::hours(4);
        const auto told = push(said);
        REQUIRE_MESSAGE(told.status == 200, told.body.dump());
        const auto isQueued = [&]
        {
            return m.result("cmd-11")["code"].asString() == "queued";
        };

        REQUIRE(m.until(isQueued));
        REQUIRE(m.engine->messages()->shown("cmd-11"));
        const auto isShown = [&]
        {
            return m.result("cmd-11")["code"].asString() == "shown";
        };

        REQUIRE(m.until(isShown));
    }

    // A server that answers every request with the same or ever new junk gets a bounded number of answers.
    void refusalsNeverBecomeALoop()
    {
        Liar m;
        REQUIRE(m.init());
        m.start();
        std::vector<std::string> junk;

        for (int i = 0; i < 60; ++i)
        {
            junk.push_back(Operators::envelope(m.script(100 + i, "x"), { &m.stranger }));
        }

        m.send(junk);
        m.engine->checkNow();
        test::Wait::wait(1500);
        CHECK(m.count() < 12);
        const std::string all = m.all();
        std::size_t refusals = 0;

        for (std::size_t at = all.find("\"code\":\"unknown-key\""); at != std::string::npos;
             at = all.find("\"code\":\"unknown-key\"", at + 1))
        {
            ++refusals;
        }

        UPDRAFT_COMPARE(refusals, fleet::CommandDoor::kMaxRefusals);
        REQUIRE(m.ran().empty());
    }

    void theCommandLineApprovesFirstShowsAndApprovesSecond()
    {
        Honest m;
        REQUIRE(m.init());
        m.start();
        const auto file = [&](const std::string& name, const std::string& text)
        {
            writeFile(m.f.root + "/" + name, text);
            return m.f.root + "/" + name;
        };

        const std::string alex = file("alex.key", base::Crypto::toBase64(m.alex.pair.secretKey));
        const std::string sam = file("sam.key", base::Crypto::toBase64(m.sam.pair.secretKey));
        const std::string kim = file("kim.key", base::Crypto::toBase64(m.kim.pair.secretKey));
        const std::string stranger = file("x.key", base::Crypto::toBase64(m.stranger.pair.secretKey));
        const std::string script = file("script", Shell::append("cli", m.log) + "# \u202e\n");
        const auto fleetAs = [&](std::vector<std::string> args, const test::TestFleet* known)
        {
            args.insert(args.begin(), "fleet");
            args.insert(args.end(), { "--server", m.url(), "--token-file", ::updraft::test::tokenFile("admin") });
            return ctl(args, m, known);
        };

        const auto fleet = [&](std::vector<std::string> args)
        {
            return fleetAs(std::move(args), &m.f.fleet);
        };

        const auto has = [](const std::string& text, const std::string& part)
        {
            return base::Text::contains(text, part);
        };

        const std::vector<std::string> push
        {
            "push", "--action", "run-script", "--interpreter", Shell::kName, "--script", script, "--machine", m.me
        };

        const auto with = [&](std::vector<std::string> extra)
        {
            auto a = push;
            a.insert(a.end(), extra.begin(), extra.end());
            return fleet(a);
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
        auto without = m.f.fleet; // somebody whose trust file does not have Alex
        const auto hasId = [&](const Account& a)
        {
            return a.id == m.alex.id();
        };

        std::erase_if(without.file.accounts, hasId);
        const auto blind = fleetAs({ "pending" }, &without);
        REQUIRE_MESSAGE(has(blind.second, "approved first by unknown key " + m.alex.fingerprint().substr(0, 16)),
                        blind.second);
        REQUIRE(fleetAs({ "approve", id, "--key", sam, "--yes" }, &without).first !=
                0); // what can't be checked is not signed
        REQUIRE(has(fleetAs({ "approve", id, "--key", sam, "--yes" }, nullptr).second, "root certificate"));
        REQUIRE(has(fleet({ "approve", id, "--key", alex, "--yes" }).second, "approved it first"));
        REQUIRE(has(fleet({ "approve", "cmd-nope", "--key", sam, "--yes" }).second, "is waiting"));
        const auto unsure = fleet({ "approve", id, "--key", sam }); // nobody answers the question
        REQUIRE_MESSAGE((unsure.first == 1 && has(unsure.second, "not approved")), unsure.second);
        UPDRAFT_COMPARE(m.waiting(), std::size_t(1));
        const auto done = fleet({ "approve", id, "--key", sam, "--yes" });
        REQUIRE_MESSAGE(done.first == 0, done.second);
        REQUIRE_MESSAGE((has(done.second, "  | " + Shell::append("cli", m.log).substr(0, 24)) &&
                         has(done.second, "<U+202E>") && has(done.second, "Targets: Machine " + m.me)),
                        done.second);
        const auto ranCli = [&]
        {
            return m.ran() == "cli\n";
        };

        REQUIRE(m.until(ranCli));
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
        Honest m;
        REQUIRE(m.init());
        m.alex.actions.push_back("check-now");
        m.publishTrust();
        m.tellServer();
        m.start();
        Command huge = m.script(9'000'000'000'000, "");
        huge.action = CommandAction::CheckNow;
        huge.script = {};
        huge.sealedScript.clear();
        REQUIRE(m.call("POST", "/admin/commands", Operators::sign(huge, m.kim)).status == 200);
        REQUIRE(m.pushFirst(m.script(9'000'000'000'001, "x"), m.alex).status ==
                400); // the waiting list does not take one at all
        // the highest one machines do accept uses up Kim's own numbers only
        huge.serial = fleet::CommandVerifier::highestAllowedSerial(base::Time::now()) - 60;
        huge.id = "cmd-high";
        REQUIRE(m.call("POST", "/admin/commands", Operators::sign(huge, m.kim)).status == 200);
        const auto isHighApplied = [&]
        {
            return m.result("cmd-high")["outcome"].asString() == "applied";
        };

        REQUIRE(m.until(isHighApplied));
        const auto file = [&](const std::string& name, const std::string& text)
        {
            writeFile(m.f.root + "/" + name, text);
            return m.f.root + "/" + name;
        };

        const std::string alex = file("alex.key", base::Crypto::toBase64(m.alex.pair.secretKey));
        const std::string sam = file("sam.key", base::Crypto::toBase64(m.sam.pair.secretKey));
        const std::string script = file("script", Shell::append("after", m.log));
        const std::vector<std::string> at{ "--server", m.url(), "--token-file", ::updraft::test::tokenFile("admin") };
        const auto fleet = [&](std::vector<std::string> args, bool yes = false)
        {
            args.insert(args.begin(), "fleet");
            args.insert(args.end(), at.begin(), at.end());
            return ctl(args, m, &m.f.fleet, yes);
        };

        const auto idIn = [](const std::string& text)
        {
            const auto i = text.find("cmd-");
            return i == std::string::npos ? text : text.substr(i, 20);
        };

        const auto one = fleet({ "push", "--action", "check-now", "--all", "--key", alex });
        REQUIRE_MESSAGE(one.first == 0, one.second);
        const auto isSecondApplied = [&]
        {
            return m.result(idIn(one.second))["outcome"].asString() == "applied";
        };

        REQUIRE(m.until(isSecondApplied));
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
            return m.ran() == "after\n";
        };

        REQUIRE(m.until(ranAfter));
    }

    // A message and a schedule from the command line: what is wrong with one is said before anything is signed.
    void theCommandLineSendsMessagesAndSchedules()
    {
        Honest m;
        REQUIRE(m.init());
        m.start();
        const auto file = [&](const std::string& name, const std::string& text)
        {
            writeFile(m.f.root + "/" + name, text);
            return m.f.root + "/" + name;
        };

        const std::string alex = file("alex.key", base::Crypto::toBase64(m.alex.pair.secretKey));
        const std::string script = file("script", Shell::append("cli", m.log));
        const auto push = [&](std::vector<std::string> args)
        {
            args.insert(args.begin(), { "fleet", "push" });
            args.insert(args.end(),
            {
                "--machine", m.me, "--key", alex, "--dry-run", "--server", m.url(), "--token-file",
                ::updraft::test::tokenFile("admin")
            });
            return ctl(args, m, &m.f.fleet);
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
            "fleet", "runs", "--command", "cmd-nope", "--server", m.url(), "--token-file",
            ::updraft::test::tokenFile("admin")
        },
                              m, &m.f.fleet);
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

        Command c = Operators::script(1, "00112233aabbccdd");
        c.action = CommandAction::CheckNow;
        c.script = {};

        const fleet::CommandContext ctx
        {
            "00112233aabbccdd",
            {},
            base::Time::now(),
            {},
            {}
        };

        const Trust trust = Operators::trust({ &kim, &lee });
        const auto both = fleet::CommandVerifier::verify(Operators::envelope(c, { &lee, &kim }), trust, ctx);
        UPDRAFT_COMPARE(CommandExecutor(target).run(both).outcome, std::string("applied"));
        const auto single = fleet::CommandVerifier::verify(Operators::sign(c, kim), trust, ctx);
        UPDRAFT_COMPARE(CommandExecutor(target).run(single).outcome, std::string("applied"));
        const auto refused = fleet::CommandVerifier::verify(Operators::envelope(c, { &kim }), trust, ctx);
        UPDRAFT_COMPARE(CommandExecutor(target).run(refused).code, std::string("unverified"));
        REQUIRE((target.seen == std::vector<std::string>{ "check-now for Kim and " + lee.id(), "check-now for Kim" }));
    }

    // Damaged state lets nothing in, for either kind.
    void anUnreadableSerialStopsEverything()
    {
        Liar m;
        REQUIRE(m.init());
        m.start(); // makes the database
        const std::string path = m.cfg.stateDir + "/updraft.db";
        m.engine.reset();

        for (const char* setting : { "command.serials", "command.serials.cosigned" })
        {
            {
                StateDb db;
                REQUIRE(db.open(path));
                REQUIRE(db.setSetting(setting, "12x"));
            }

            m.start();
            m.send({ Operators::envelope(m.script(10, "x"), { &m.alex, &m.sam }) });
            m.poll(500);
            UPDRAFT_COMPARE(m.ran(), std::string());
            m.engine.reset();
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
