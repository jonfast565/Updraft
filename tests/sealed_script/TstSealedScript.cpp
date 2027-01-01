// Encrypted scripts: who can read what, what a hostile fleet server can and cannot do, and the whole way from
// updraftctl over the server to the agent and back.
#include "../agent/Fixture.h"
#include "../agent/TestEngine.h"
#include "Lab.h"
#include "Machine.h"
#include "support/Answered.h"
#include "support/Fetch.h"
#include "support/FleetServerTest.h"
#include "support/Joined.h"
#include "support/MarkedCommand.h"
#include "support/Process.h"
#include "support/RootText.h"
#include "support/SealedScripts.h"
#include "support/Test.h"
#include "support/TestAdmin.h"
#include "support/TestLoop.h"
#include "support/TestUtil.h"
#include "support/Wait.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_run/ScriptSecrecy.h"
#include "updraft/base/Fs.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/CommandReview.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/Rights.h"
#include "updraft/fleet/SentCommand.h"
#include "updraft/model/SealedOutput.h"
#include "updraft/results/Collector.h"
#include "updraft/sealed_script/PageReader.h"
#include "updraft/sealed_script/Recipients.h"
#include "updraft/sealed_script/ScriptSealer.h"

using namespace updraft;
using namespace updraft::sealed_script;
using namespace agenttest;
using base::Crypto;
using base::Json;
using certs::EnrolledMachine;
using Standing = EnrolledMachine::Standing;

namespace
{

Json page(std::vector<Json> chunks, bool final = true, const std::string& outcome = "applied")
{
    Json list = Json::Array{};

    for (Json& c : chunks)
    {
        list.push(std::move(c));
    }

    Json json = Json().set("chunks", std::move(list)).set("final", final).set("more", false).set("truncated", false);

    return final ? json.set("outcome", outcome) : json;
}

std::string textOf(const Json& page)
{
    std::string text;

    for (const Json& c : page["chunks"].array())
    {
        text += c["stream"].asString() + ":" + c["data"].asString() + ";";
    }

    return text;
}

const std::string kPath = "/admin/commands/cmd-1/output?machine=aaaa000011112222&after=";
const std::string kEnd = R"({"outcome":"applied"})";

}

class TstSealedScript
{
public:
    void onlyTheMachinesAndTheApproverReadIt()
    {
        Lab lab;
        const fleet::Command sent = lab.sealed();
        const std::string wire = fleet::CommandCodec::encode(sent);

        for (const char* word : { "the-secret-word", "interpreter", "one" })
        {
            REQUIRE_MESSAGE(!base::Text::contains(wire, word), word);
        }

        REQUIRE(!base::Text::contains(sent.sealedScript, lab.a.key.publicKey)); // nor whose keys it is for

        std::string why;
        const auto decoded = fleet::CommandCodec::decode(wire, &why);

        REQUIRE_MESSAGE(decoded, why);
        REQUIRE((!decoded->allMachines && decoded->machines.size() == 2 && decoded->script.body.empty() &&
                 !decoded->inClear()));

        for (const std::string& key : { lab.a.key.secretKey, lab.b.key.secretKey, lab.me.secretKey })
        {
            const auto opened = ScriptSealer::open(*decoded, key, &why);

            REQUIRE_MESSAGE(opened, why);
            UPDRAFT_COMPARE(opened->body, Lab::kSecret);
            UPDRAFT_COMPARE(opened->args, std::vector<std::string>{ "one" });
        }

        REQUIRE(!ScriptSealer::open(*decoded, lab.stranger.secretKey, &why));
        UPDRAFT_COMPARE(why, std::string("it is sealed to other keys"));

        // the same bytes in another command, or under another account, do not open
        fleet::Command moved = *decoded;
        moved.id = "cmd-2";

        REQUIRE(!ScriptSealer::open(moved, lab.a.key.secretKey, &why));
        REQUIRE(base::Text::contains(why, "does not belong to this command"));
        moved = *decoded;
        moved.account = "sam";
        REQUIRE(!ScriptSealer::open(moved, lab.a.key.secretKey, &why));
    }

    // Whoever signs second reads what they sign, and nobody else does.
    void theSecondPersonReadsIt()
    {
        Lab lab;
        test::TestFleet testFleet;

        testFleet.enter("alex", Account::Kind::Person, { "command:run-script" }, "", lab.me);
        testFleet.enter("sam", Account::Kind::Person, { "command:run-script" }, "", lab.second);
        testFleet.enter("jo", Account::Kind::Person, { "command:check-now" }, "", lab.stranger);
        testFleet.service("berlin", { "policy" });
        testFleet.automation("bot", { "command:run-script" },
                             { lab.a.id }); // its key is on the server: it reads no script of a person

        const auto people = ScriptSealer::approvers(testFleet.trust(), base::Time::now());

        UPDRAFT_COMPARE(people, (std::vector<std::string>{ lab.me.publicKey, lab.second.publicKey }));
        UPDRAFT_COMPARE(
            ScriptSealer::approvers(testFleet.trust(), base::Time::now() + std::chrono::hours(24 * 200)).size(),
            std::size_t(0)); // ended

        fleet::Command command = lab.sealed(people);

        UPDRAFT_COMPARE(SealedLetter::readers(command.sealedScript),
                        std::size_t(4)); // two machines, two people: the signer once
        command.needsTwo = true;
        REQUIRE(fleet::CommandCodec::decode(fleet::CommandCodec::encode(command)));
        UPDRAFT_COMPARE(ScriptSealer::open(command, lab.second.secretKey, nullptr)->body, Lab::kSecret);
        REQUIRE(!ScriptSealer::open(command, lab.stranger.secretKey, nullptr));
        REQUIRE(!ScriptSealer::open(lab.sealed(), lab.second.secretKey, nullptr)); // not when it needs only one
    }

    void whatCannotBeSealed()
    {
        Lab lab;
        const auto to = lab.to();

        const auto sealed = [&](const fleet::Command& c, const std::vector<ScriptSealer::Machine>& m,
                                const std::vector<std::string>& people = {})
        {
            return ScriptSealer::seal(c, m, people, lab.me.secretKey);
        };

        fleet::Command command = lab.plain();
        command.action = fleet::CommandAction::CheckNow;

        REQUIRE(!sealed(command, to).command);
        REQUIRE(!ScriptSealer::seal(lab.plain(), to, {}, "short").command);
        REQUIRE(!sealed(lab.plain(), {}).command);
        REQUIRE(!sealed(lab.plain(), { { lab.a.id, "short" } }).command);
        REQUIRE(!sealed(lab.plain(), { { lab.a.id, std::string(32, '\0') } }).command); // no key at all
        REQUIRE(base::Text::contains(
            sealed(lab.plain(), std::vector<ScriptSealer::Machine>(ScriptSealer::kMaxMachines + 1, to[0])).error,
            "at most 256"));
        REQUIRE(!sealed(lab.plain(), to, std::vector<std::string>(ScriptSealer::kMaxPeople + 1, lab.second.publicKey))
                     .command);
        command = lab.plain();
        command.script.body = std::string(48 * 1024, 'x'); // the longest there is
        REQUIRE(sealed(command, to).command);
        command = lab.sealed();
        command.allMachines = true;
        REQUIRE(!fleet::CommandCodec::decode(fleet::CommandCodec::encode(command)));
        command = lab.sealed();
        command.sealedScript.resize(20);
        REQUIRE(!fleet::CommandCodec::decode(fleet::CommandCodec::encode(command)));
    }

    // Without random numbers the seed comes from the key and the text: the same again only for the same thing.
    void lettersWithoutRandomNumbers()
    {
        Lab lab;
        const std::string seed = SealedLetter::seedFor(lab.a.key.secretKey, "place", "text");

        UPDRAFT_COMPARE(seed.size(), SealedLetter::kSeedBytes);
        UPDRAFT_COMPARE(seed, SealedLetter::seedFor(lab.a.key.secretKey, "place", "text"));

        for (const std::string& other :
        {
            SealedLetter::seedFor(lab.b.key.secretKey, "place", "text"),
            SealedLetter::seedFor(lab.a.key.secretKey, "place", "texT"),
            SealedLetter::seedFor(lab.a.key.secretKey, "placE", "text"),
            SealedLetter::seedFor(lab.a.key.secretKey, "placet", "ext")
        })
        {
            REQUIRE(other != seed);
        }

        const std::string letter = SealedLetter::seal({ lab.me.publicKey }, "place", "text", seed);

        REQUIRE(SealedLetter::open(lab.me.secretKey, "place", letter).text == "text");

        const auto elsewhere = SealedLetter::open(lab.me.secretKey, "another", letter);

        REQUIRE((elsewhere.mine && !elsewhere.text));

        const auto notMine = SealedLetter::open(lab.stranger.secretKey, "place", letter);

        REQUIRE((!notMine.mine && !notMine.text));
        UPDRAFT_COMPARE(letter.size(), SealedLetter::overhead(1) + 4);
        REQUIRE(SealedLetter::seal({ lab.me.publicKey }, "place", "text", "short").empty());
        REQUIRE(SealedLetter::seal({}, "place", "text", seed).empty());
    }

    void whoGetsIt()
    {
        Lab lab;
        Json machines = lab.machines();
        auto recipients = Recipients::of(machines, lab.all(), lab.enrolled());

        UPDRAFT_COMPARE(recipients.problem(), std::string());
        REQUIRE((recipients.ready.size() == 2 && recipients.left() == 0));

        fleet::CommandTarget target;
        target.groups = { "web" };

        recipients = Recipients::of(machines, target, lab.enrolled());
        REQUIRE((recipients.ready.size() == 1 && recipients.ready[0].id == lab.a.id));
        target = {};
        target.machines = { lab.b.id, "0123456789abcdef" };
        recipients = Recipients::of(machines, target, { lab.a.joined(), lab.b.joined() });
        UPDRAFT_COMPARE(recipients.out, std::vector<std::string>{ "Machine 01234567" });
        UPDRAFT_COMPARE(recipients.problem(), std::string("Not in the fleet: Machine 01234567."));
        UPDRAFT_COMPARE(recipients.problem(true), std::string());

        // The server swaps the names of two machines somebody vouched for: whoever chose one by its name would get the
        // other.
        const auto both = std::vector{ lab.a.joined(), lab.b.joined() };
        Json swapped = Json::Array{};

        swapped.push(lab.a.entry({ "web" }).set("label", "pc-" + lab.b.id));
        swapped.push(lab.b.entry().set("label", "pc-" + lab.a.id));
        target = {};
        target.machines = { lab.a.id };
        REQUIRE(Recipients::of(machines, target, both).problem().empty());
        recipients = Recipients::of(swapped, target, both);
        UPDRAFT_COMPARE(recipients.problem(), std::string("Nobody has vouched for the name of: pc-bbbb000011112222."));
        REQUIRE((recipients.ready.empty() && recipients.left() == 1 && !recipients.problem(true).empty()));
        REQUIRE(Recipients::of(swapped, lab.all(), both).ready.size() == 2); // nobody chose by name
        target.machines = { lab.b.id };
        UPDRAFT_COMPARE(Recipients::of(machines, target, lab.enrolled()).renamed.size(),
                        std::size_t(1)); // joined with one's own code: that is its key, not its name
        swapped = Json::Array{ Json().set("id", lab.b.id) };
        REQUIRE(Recipients::of(swapped, target, both).ready.size() == 1); // it tells no name: it goes by its id

        // joined, and not heard of yet
        recipients = Recipients::of(Json(Json::Array{}), lab.all(), lab.enrolled());
        REQUIRE((recipients.problem().empty() && recipients.ready.size() == 2 &&
                 recipients.ready[0].name == "Machine aaaa0000"));

        // nobody vouched for b's key: the server may have made it up, so nothing is sealed to it unasked
        recipients = Recipients::of(machines, lab.all(), { lab.a.joined(), lab.b.joined(Standing::Open) });
        UPDRAFT_COMPARE(recipients.problem(), std::string("Nobody has vouched for: pc-bbbb000011112222."));
        REQUIRE((recipients.problem(true).empty() && recipients.keys().size() == 1 &&
                 recipients.keys()[0].key == lab.a.key.publicKey));

        // another key than the one vouched for
        recipients = Recipients::of(machines, lab.all(), { lab.a.joined(), lab.b.joined(Standing::Broken) });
        REQUIRE((recipients.broken.size() == 1 && recipients.keys().size() == 1));
        REQUIRE(base::Text::contains(recipients.problem(), "Not the key that was vouched for: pc-bbbb000011112222"));

        // shut out, or not in the list at all
        EnrolledMachine shut = lab.b.joined();
        shut.access = "shut";

        UPDRAFT_COMPARE(Recipients::of(machines, lab.all(), { lab.a.joined(), shut }).out.size(), std::size_t(1));
        UPDRAFT_COMPARE(Recipients::of(machines, lab.all(), {}).out.size(), std::size_t(2));
        UPDRAFT_COMPARE(Recipients::of(machines, lab.all(), {}).problem(true),
                        std::string("No machine that can be sent something encrypted."));
    }

    void theMachinesSide()
    {
        Lab lab;
        test::TempDir dir;
        const auto me = test::Joined::in(dir.path() + "/a", lab.a.id, lab.a.key);
        const agent::ScriptSecrecy side(*me, lab.a.id);
        std::string why;

        const auto code = [&](fleet::Command c, const agent::ScriptSecrecy& s)
        {
            return s.open(&c, &why);
        };

        fleet::Command command = lab.sealed();

        UPDRAFT_COMPARE(side.open(&command, &why), std::string());
        UPDRAFT_COMPARE(command.script.body, Lab::kSecret);
        UPDRAFT_COMPARE(code(lab.plain(), side), std::string("clear-text"));

        fleet::Command check = lab.plain();
        check.action = fleet::CommandAction::CheckNow;

        UPDRAFT_COMPARE(code(check, side), std::string()); // it has no script to hide

        const auto other = test::Joined::in(dir.path() + "/x", lab.a.id, lab.stranger);

        UPDRAFT_COMPARE(code(lab.sealed(), agent::ScriptSecrecy(*other, lab.a.id)), std::string("sealed-key"));

        // renewed while the script was on its way: the key before still opens it, for a month
        const auto renewed = test::Joined::in(dir.path() + "/n", lab.a.id, lab.stranger, lab.a.key.secretKey);

        UPDRAFT_COMPARE(code(lab.sealed(), agent::ScriptSecrecy(*renewed, lab.a.id)), std::string());

        const auto longAgo = test::Joined::in(dir.path() + "/o", lab.a.id, lab.stranger, lab.a.key.secretKey,
                                              base::Time::now() - MachineKey::kOpensFor - std::chrono::hours(1));

        UPDRAFT_COMPARE(code(lab.sealed(), agent::ScriptSecrecy(*longAgo, lab.a.id)), std::string("sealed-key"));

        // its output goes to those who signed, and only while that script runs
        agent::ScriptSecrecy running(*me, lab.a.id);

        REQUIRE(!running.seals("cmd-1"));
        running.begin(
            command,
            fleet::ApprovedBy
            {
                {
                    { "alex", "Alex", KeyFingerprint::of(lab.me.publicKey), lab.me.publicKey },
                    { "sam", "Sam", KeyFingerprint::of(lab.second.publicKey), lab.second.publicKey }
                }
            });
        REQUIRE((running.seals("cmd-1") && !running.seals("cmd-2")));

        const std::string out = running.seal(1, "out", "words");

        for (const std::string& key : { lab.me.secretKey, lab.second.secretKey })
        {
            const auto piece = SealedOutput::open({ "cmd-1", lab.a.id, 1 }, out, key);

            REQUIRE((piece && piece->data == "words" && piece->from({ lab.a.key.publicKey }) &&
                     !piece->from({ lab.b.key.publicKey })));
        }

        REQUIRE(!SealedOutput::open({ "cmd-1", lab.a.id, 1 }, out, lab.stranger.secretKey));
        running.end();
        REQUIRE(!running.seals("cmd-1"));
    }

    void theOutputOpens()
    {
        Lab lab;
        const Json whole = page(
        {
            lab.chunk(lab.a, 1, "out", "hello\n"), lab.chunk(lab.a, 2, "err", "oops\n"),
            lab.chunk(lab.a, 3, "end", kEnd)
        });
        PageReader reader = lab.reader();
        Json got = reader.read(kPath + "0", whole);

        UPDRAFT_COMPARE(textOf(got), std::string("out:hello\n;err:oops\n;"));
        UPDRAFT_COMPARE(got["sealed"].asString(), std::string("unchecked")); // nobody vouched for the machine
        lab.vouch();
        reader.again();
        UPDRAFT_COMPARE(reader.read(kPath + "0", whole)["sealed"].asString(), std::string("opened"));
        lab.vouched[lab.a.id] = { lab.stranger.publicKey, lab.a.key.publicKey }; // it has renewed its key since
        reader.again();
        UPDRAFT_COMPARE(reader.read(kPath + "0", whole)["sealed"].asString(), std::string("opened"));

        // two views of the same output, each at its own place
        UPDRAFT_COMPARE(reader.read(kPath + "3", page({}))["sealed"].asString(), std::string("opened"));

        PageReader blind = lab.reader(false);

        got = blind.read(kPath + "0", whole);
        UPDRAFT_COMPARE(got["sealed"].asString(), std::string("no-key"));
        UPDRAFT_COMPARE(textOf(got), std::string());
        REQUIRE(blind.addKey(lab.me.secretKey));
        UPDRAFT_COMPARE(blind.read(kPath + "0", whole)["sealed"].asString(), std::string("opened"));

        const Json clear =
            page({ Json().set("seq", 1).set("stream", "out").set("data", "x") }).set("action", "vm-start");

        got = reader.read("/admin/commands/cmd-9/output?machine=m&after=0",
                          clear); // not a script, as the server says: shown, and marked
        UPDRAFT_COMPARE(textOf(got), std::string("out:x;"));
        UPDRAFT_COMPARE(got["sealed"].asString(), std::string("unproven"));

        for (const char* mark : { "opened", "server", "unchecked" })
        {
            // the mark is this reader's to give: the server's own is dropped
            UPDRAFT_COMPARE(
                reader.read("/admin/commands/cmd-9/output?machine=m&after=0", Json(clear).set("sealed", mark))["sealed"]
                    .asString(),
                std::string("unproven"));
            UPDRAFT_COMPARE(reader
                                .read("/admin/commands/cmd-8/output?machine=m&after=0",
                                      page({}).set("action", "vm-start").set("sealed", mark))["sealed"]
                                .asString(),
                            std::string());
        }

        REQUIRE(reader.read("/admin/machines", clear) == clear);
    }

    void whatAHostileServerTries()
    {
        Lab lab;

        lab.vouch();

        const auto note = [&](std::vector<Json> chunks, const std::string& outcome = "applied", bool expected = false,
                              bool named = false)
        {
            PageReader reader = lab.reader();

            if (expected)
            {
                reader.expect("cmd-1");
            }

            Json json = page(std::move(chunks), true, outcome);

            if (named)
            {
                json.set("action", "run-script");
            }

            const Json got = reader.read(kPath + "0", json);

            REQUIRE(!base::Text::contains(textOf(got), "evil"));
            return got["sealed"].asString();
        };

        const Json one = lab.chunk(lab.a, 1, "out", "1");
        const Json two = lab.chunk(lab.a, 2, "out", "2");
        const Json end = lab.chunk(lab.a, 3, "end", kEnd);

        UPDRAFT_COMPARE(note({ one, two, end }), std::string("opened"));
        UPDRAFT_COMPARE(note({ one, two }), std::string("missing"));               // the tail
        UPDRAFT_COMPARE(note({ one, end }), std::string("missing"));               // the middle
        UPDRAFT_COMPARE(note({ two, end }), std::string("missing"));               // the start
        UPDRAFT_COMPARE(note({ one, two, end }, "failed"), std::string("forged")); // another outcome than the machine's

        const Json clear = Json().set("seq", 2).set("stream", "out").set("data", "evil");

        UPDRAFT_COMPARE(note({ one, clear, end }), std::string("forged"));
        UPDRAFT_COMPARE(note({ lab.chunk(lab.b, 1, "out", "evil"), two, end }),
                        std::string("forged")); // another machine
        UPDRAFT_COMPARE(note({ lab.chunk(Machine(lab.a.id), 1, "out", "evil"), two, end }),
                        std::string("forged")); // a key of its own
        UPDRAFT_COMPARE(note({ Json(two).set("seq", 1), Json(one).set("seq", 2), end }),
                        std::string("forged")); // another order
        UPDRAFT_COMPARE(note({ lab.chunk(lab.a, 1, "out", "evil", "cmd-0"), two, end }),
                        std::string("forged")); // from an older command

        // sent encrypted from here: clear text or nothing is not the machine's answer
        UPDRAFT_COMPARE(note({ Json(clear).set("seq", 1) }, "applied", true), std::string("forged"));
        UPDRAFT_COMPARE(note({ Json(clear).set("seq", 1) }, "applied", false, true),
                        std::string("forged")); // machines send no script's output in clear
        UPDRAFT_COMPARE(note({}, "applied", true), std::string("missing"));
        UPDRAFT_COMPARE(note({}, "refused", true), std::string()); // it never ran
    }

    void theApproversOwnCopy()
    {
        Lab lab;
        const Json answer = Json().set("account", "alex").set("sealed", Crypto::toBase64(lab.sealed().sealedScript));

        UPDRAFT_COMPARE(lab.reader().read("/admin/commands/cmd-1/script", answer)["script"]["body"].asString(),
                        Lab::kSecret);
        REQUIRE(lab.reader(false).read("/admin/commands/cmd-1/script", answer)["script"].isNull());
        REQUIRE(lab.reader().read("/admin/commands/cmd-2/script", answer)["script"].isNull());
        REQUIRE(
            lab.reader().read("/admin/commands/cmd-1/script", Json(answer).set("account", "sam"))["script"].isNull());
    }

    // Nobody signs a script they could not read.
    void theSecondPersonsReview()
    {
        Lab lab;
        test::Operator alex("Alex", { "run-script" });
        test::Operator sam("Sam", { "run-script" });
        const Trust trust = test::Operators::trust({ &alex, &sam }, { "run-script" });
        fleet::Command command = lab.plain();
        command.account = alex.id();
        const std::string waiting = test::Operators::envelope(
            test::SealedScripts::of(command, lab.to(), alex.pair.secretKey, { sam.pair.publicKey }), { &alex });
        std::string why;
        auto review = fleet::CommandReview::open(waiting, trust, base::Time::now(), &why);

        REQUIRE_MESSAGE(review, why);
        REQUIRE(review->scriptUnread());

        const auto blind = review->approve(sam.pair.secretKey, base::Time::now());

        REQUIRE_MESSAGE((blind.body.empty() && base::Text::contains(blind.error, "Read what it does")), blind.error);

        const auto script = ScriptSealer::open(review->command(), sam.pair.secretKey, &why);

        REQUIRE_MESSAGE(script, why);
        review->setScript(*script);
        REQUIRE(!review->scriptUnread());

        const auto both = review->approve(sam.pair.secretKey, base::Time::now());

        REQUIRE_MESSAGE(!both.body.empty(), both.error);
    }

    // What a signed command shows: whose it is and whether it is a script. A server can't make more of it than was
    // signed.
    void whatWasSignedDecides()
    {
        using Kind = fleet::SentCommand::Kind;
        test::MarkedCommand command;

        const auto kind = [&](const std::string& envelope, const Trust& trust)
        {
            return fleet::SentCommand::kind(envelope, command.kId, trust);
        };

        const auto now = [&](const std::string& envelope)
        {
            return kind(envelope, command.fleet.trust());
        };

        REQUIRE(now(command.byAutomation()) == Kind::AutomaticScript);
        REQUIRE(now(command.byPerson()) == Kind::Script);
        REQUIRE(now(command.noScriptByPerson()) == Kind::Other);
        REQUIRE(now(command.byAutomation("cmd-2")) == Kind::Unknown); // another one of its scripts

        for (const char* none : { "", "null", "{}" })
        {
            REQUIRE(now(none) == Kind::Unknown);
        }

        // The server has automation's key: neither a second signature nor one in place of the person's makes the script
        // automation's.
        auto envelope = *fleet::CommandEnvelope::parse(command.byPerson());
        const auto bots = *fleet::CommandSigner::signPayload(envelope.payload, command.bot);

        envelope.signatures.push_back(bots);
        REQUIRE(now(envelope.dump()) == Kind::Script);
        envelope.signatures = { bots };
        REQUIRE(now(envelope.dump()) == Kind::Unknown);

        // Nor does it make a person's script something else, whose output would be believed in clear.
        fleet::Command other = command.script("bot");
        other.action = fleet::CommandAction::CheckNow;
        other.script = {};

        REQUIRE(now(fleet::CommandSigner::sign(other, command.bot)) == Kind::Unknown);
        other.account = "alex";
        REQUIRE(now(fleet::CommandSigner::sign(other, command.bot)) == Kind::Unknown);

        // A certificate that has ended since still shows it; one that wasn't good on the day of the command, or that
        // nobody lists, doesn't.
        test::MarkedCommand old(base::Time::now() - std::chrono::hours(24 * 60));

        REQUIRE(kind(old.byAutomation(), old.fleet.trust()) == Kind::AutomaticScript);

        fleet::Command late = old.script("bot");
        late.issued += std::chrono::hours(24 * 40);
        late.expires += std::chrono::hours(24 * 40);

        REQUIRE(kind(old.sign(late, old.bot), old.fleet.trust()) == Kind::Unknown);
        REQUIRE(kind(old.byAutomation(), command.fleet.trust()) == Kind::Unknown);
        REQUIRE(now(old.byAutomation()) == Kind::Unknown);
        REQUIRE(kind(command.byAutomation(), Trust()) == Kind::Unknown);
    }

    // Results as every client collects them, from a server that lies about whose command it was and what it was.
    void resultsLookWhoApprovedIt()
    {
        using Text = results::Row::Text;
        test::MarkedCommand command;
        Trust trust = command.fleet.trust();

        const auto machineKeys = [](const std::string&)
        {
            return std::vector<std::string>();
        };

        PageReader reader(machineKeys);

        const auto collect = [&](bool expected = false)
        {
            const auto noNames = [](const std::string&)
            {
                return std::vector<std::string>();
            };

            reader = PageReader(noNames);

            const auto trustNow = [&trust]
            {
                return trust;
            };

            reader.setTrust(trustNow);

            if (expected)
            {
                reader.expect(command.kId);
            }

            command.asked.clear();

            const auto answerFromServer = [&](const std::string& path, results::Collector::Reply done)
            {
                const Json answer = command.answer(path);

                done(answer.isNull() ? 404 : 200, reader.read(path, answer));
            };

            const auto readAutomatic = [&](const std::string& c, const Json& e)
            {
                return reader.automatic(c, e);
            };

            return std::make_unique<results::Collector>(
                answerFromServer, results::Collector::Request
                {
                    { command.kId },
                    std::nullopt,
                    true
                }, readAutomatic);
        };

        const auto after = [](results::Collector& c)
        {
            c.poll();
            REQUIRE(c.report().rows.size() == 1);
            return c.report().rows[0];
        };

        const auto text = [](const results::Collector& c)
        {
            return c.texts()->text(c.report().rows[0].out, 1000);
        };

        const std::string envelope = PageReader::envelopePath(command.kId);

        const std::string runs = PageReader::outputPath(command.kId, true);
        for (const std::string& lie : { command.byPerson(), command.byAutomation("cmd-2"), std::string() })
        {
            for (const bool ordinary : { false, true })
            {
                command.envelope = lie;
                command.ordinary = ordinary;

                const auto collected = collect();
                const results::Row row = after(*collected);

                REQUIRE((text(*collected).empty() && row.text == (ordinary ? Text::Forged : Text::Sealed)));
                UPDRAFT_COMPARE(command.asked[envelope], 1);
                UPDRAFT_COMPARE(command.asked[runs], 0);
            }
        }

        // Automation's own: read, and always as what the server says.
        command.ordinary = false;
        command.envelope = command.byAutomation();

        auto collected = collect();

        REQUIRE((after(*collected).text == Text::ServerOpened &&
                 text(*collected) == std::string(command.kInvented) + "\n"));
        collected->poll();
        UPDRAFT_COMPARE(command.asked[envelope], 1);
        command.sealed = "missing";
        REQUIRE(after(*collect()).text == Text::ServerPart);
        command.sealed = "opened";
        REQUIRE(after(*collect(true)).text == Text::Sealed); // sent from here, so it is a person's

        // Without a trust file nothing shows it; once there is one, it is looked at again.
        trust = Trust();
        collected = collect();
        REQUIRE(after(*collected).text == Text::Sealed);
        trust = command.fleet.trust();
        collected->openAgain();
        REQUIRE(after(*collected).text == Text::ServerOpened);

        // Unmarked clear text of something that is no script, as the server says.
        command.marked = false;
        command.ordinary = true;
        command.action = "packages";
        command.envelope = command.noScriptByPerson();
        collected = collect();
        REQUIRE(
            (after(*collected).text == Text::Complete && text(*collected) == std::string(command.kInvented) + "\n"));
        command.envelope = command.byPerson();
        collected = collect();
        REQUIRE((after(*collected).text == Text::Forged && text(*collected).empty()));
        command.envelope.clear(); // it can't be told: shown, and said
        collected = collect();
        REQUIRE((after(*collected).text == Text::Unproven && after(*collected).hasText() &&
                 !collected->report().rows[0].textNote().empty()));
        UPDRAFT_COMPARE(command.asked[envelope], 1);
        command.removed = true; // that some of it is gone doesn't take the mark off
        collected = collect();
        REQUIRE((after(*collected).text == Text::Unproven &&
                 base::Text::contains(collected->report().rows[0].textNote(), "Not all of it")));
        command.envelope = command.byPerson();
        REQUIRE(after(*collect()).text == Text::Forged);
        command.removed = false;
        command.envelope = command.byAutomation(); // not marked, and automation's all the same: on every machine
        command.machines = { command.kMachine, "bbbb000011112222" };
        collected = collect();
        collected->poll();
        REQUIRE(collected->report().rows.size() == 2);

        for (const results::Row& r : collected->report().rows)
        {
            REQUIRE(r.text == Text::ServerOpened);
        }
    }

    // The server's page is not passed on by whoever asks for it without having looked.
    void theServersPageNeedsAReason()
    {
        test::MarkedCommand command;

        const auto machineKeys = [](const std::string&)
        {
            return std::vector<std::string>();
        };

        PageReader reader(machineKeys);

        const auto trust = [&]
        {
            return command.fleet.trust();
        };

        reader.setTrust(trust);

        const std::string path =
            PageReader::outputPath(command.kId, true) + "?machine=" + command.kMachine + "&after=0";

        const auto read = [&]
        {
            return reader.read(path, command.answer(path));
        };

        REQUIRE((read()["chunks"].size() == 0 && read()["sealed"].asString() == "forged"));
        REQUIRE(reader.automatic(command.kId, Json().set("envelope", *Json::parse(command.byAutomation()))));
        REQUIRE((read()["chunks"].size() == 1 && read()["sealed"].asString() == "server"));
        command.sealed = ""; // it doesn't get to leave the note out
        UPDRAFT_COMPARE(read()["sealed"].asString(), std::string("server"));
        reader.expect(command.kId);
        REQUIRE((read()["chunks"].size() == 0 &&
                 !reader.automatic(command.kId, Json().set("envelope", *Json::parse(command.byAutomation())))));
    }

    // The server says that a person's script was automatic, and what it printed: updraftctl looks who signed it.
    void updraftctlLooksWhoApprovedIt()
    {
        test::MarkedCommand server;
        const std::string base = server.serve();
        test::TempDir dir;
        base::Environment env = base::Environment::system();

        env.remove("UPDRAFT_APPROVAL_KEY");
        server.fleet.tell(dir.path(), &env);

        const auto ctl = [&](std::vector<std::string> args)
        {
            args.insert(args.begin(), "fleet");
            args.insert(args.end(), { "--server", base });

            base::Process::Options options;
            options.environment = env;
            const auto result = base::Process::run(UPDRAFTCTL_EXE, args, options);

            return result.output + result.errorOutput;
        };

        const std::vector<std::vector<std::string>> asks
        {
            {
                "output", "--command", server.kId, "--machine", server.kMachine
            },
            { "results", server.kId },
            { "results", server.kId, "--format", "csv" }
        };

        const auto say = [&](const std::string& envelope, bool ordinary = false)
        {
            const std::lock_guard lock(server.mutex());

            server.envelope = envelope;
            server.ordinary = ordinary;
        };

        for (const bool ordinary : { false, true })
        {
            for (const auto& ask : asks)
            {
                say(server.byPerson(), ordinary);

                const std::string said = ctl(ask);

                REQUIRE_MESSAGE(!base::Text::contains(said, server.kInvented), said);
            }
        }

        say(server.byAutomation());

        for (const auto& ask : asks)
        {
            const std::string said = ctl(ask);

            REQUIRE_MESSAGE(
                (base::Text::contains(said, server.kInvented) &&
                 base::Text::contains(said, ask.size() > 2 && ask[0] == "results" ? "opened-by-server"
                                                                                  : "Opened by the fleet server")),
                said);
            REQUIRE_MESSAGE(!base::Text::contains(said, "with your key"), said);
        }

        // Without a mark: it calls the script a job for packages, whose output is clear text.
        {
            const std::lock_guard lock(server.mutex());

            server.marked = false;
            server.action = "packages";
        }

        say(server.byPerson(), true);

        for (const auto& ask : asks)
        {
            const std::string said = ctl(ask);

            REQUIRE_MESSAGE(!base::Text::contains(said, server.kInvented), said);
        }

        say(server.noScriptByPerson(), true);

        for (const auto& ask : asks)
        {
            const std::string said = ctl(ask);

            REQUIRE_MESSAGE((base::Text::contains(said, server.kInvented) && !base::Text::contains(said, "unproven") &&
                             !base::Text::contains(said, "can't be checked")),
                            said);
        }

        say({}, true);

        for (const bool removed : { false, true })
        {
            for (const auto& ask : asks)
            {
                {
                    const std::lock_guard lock(server.mutex());

                    server.removed = removed;
                }

                const std::string said = ctl(ask);

                REQUIRE_MESSAGE(
                    (base::Text::contains(said, server.kInvented) &&
                     (base::Text::contains(said, "unproven") || base::Text::contains(said, "can't be checked"))),
                    said);
            }
        }
    }

    // updraftctl -> server -> agent -> server -> updraftctl. The server never sees a word of it.
    void allTheWayAndBack()
    {
#ifdef _WIN32
        const std::string shell = "cmd";
        const std::string body = "@echo off\r\necho the-secret-word %1\r\necho a-problem 1>&2\r\n";
#else
        const std::string shell = "sh";
        const std::string body = "echo the-secret-word $1\necho a-problem >&2\n";
#endif
        Fixture f;

        f.fleet.account(f.publisher.id()).may.push_back(Right::kEnroll);
        REQUIRE(f.init());

        std::string why;
        std::string err;

        f.publish("1.0.0", f.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
        f.setPolicy(1, "1.0.0");

        FleetServer::Options so;
        so.keepBodies = true;
        so.http.maxRequest = 4 * 1024 * 1024;
        FleetServer server(so);

        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), err);

        const std::string base = "http://127.0.0.1:" + std::to_string(server.port());
        const std::string keyFile = f.root + "/pub.key";
        const std::string script = f.root + "/s.txt";

        REQUIRE(writeFile(script, body));
        REQUIRE(writeFile(keyFile, Crypto::toBase64(f.keys.secretKey)));

        AgentConfig cfg = f.config();
        cfg.report.url = base + "/v1/report";

        ::updraft::test::TestMachines::letIn(server, cfg.stateDir);
        cfg.report.commands = true;
        cfg.scripts.enabled = true;
        cfg.scripts.interpreters = { shell };

        const std::string me = agenttest::Fixture::machineHash(cfg);

        const auto ctl = [&](std::vector<std::string> a, bool key = true)
        {
            test::Process process;
            base::Environment env = base::Environment::system();

            env.remove("UPDRAFT_APPROVAL_KEY");
            f.fleet.tell(f.root, &env);
            process.setProcessEnvironment(env);
            a.insert(a.begin(), "fleet");

            for (const char* x : { "--server", base.c_str() })
            {
                a.push_back(x);
            }

            if (key)
            {
                a.push_back("--key");
                a.push_back(keyFile);
            }

            const test::Answered::Call call = test::Answered::yes(UPDRAFTCTL_EXE, a);

            process.start(call.program, call.args);

            const auto done = [&]
            {
                return process.state() == test::Process::NotRunning;
            };

            test::Wait::waitFor(done, 30000);
            return std::pair<int, std::string>(
                process.exitCode(), std::string(process.readAllStandardOutput() + process.readAllStandardError()));
        };

        const auto get = [&](const std::string& path)
        {
            return Json::parse(test::Fetch::run("GET", base + path, ::updraft::test::TestAdmin::kToken, {}).body)
                .value_or(Json());
        };

        TestEngine engine(cfg);

        REQUIRE_MESSAGE(engine.start(&err), err);
        engine.checkNow();
        UPDRAFT_TRY(!test::TestMachines::keyOf(server, me).empty() && get("/admin/machines")["machines"].size() == 1,
                    30000);

        const std::vector<std::string> push
        {
            "push", "--action", "run-script", "--script", script, "--interpreter", shell, "--arg", "an-argument",
            "--all"
        };

        const auto unknown = ctl(push); // nobody can tell yet whether that key is the machine's

        REQUIRE_MESSAGE((unknown.first != 0 && base::Text::contains(unknown.second, "Nobody has vouched for")),
                        unknown.second);

        std::vector<std::string> without = push;

        without.push_back("--leave-out");
        REQUIRE_MESSAGE(base::Text::contains(ctl(without).second, "No machine that can be sent something encrypted"),
                        "left out");
        UPDRAFT_COMPARE(get("/admin/commands")["commands"].size(), std::size_t(0));

        const auto vouched =
            ctl({ "vouch", me, "--fingerprint", KeyFingerprint::of(test::TestMachines::keyOf(server, me)) });

        REQUIRE_MESSAGE(vouched.first == 0, vouched.second);

        const auto first = ctl(push);

        REQUIRE_MESSAGE(first.first == 0, first.second);

        const std::string id = get("/admin/commands")["commands"][0]["id"].asString();

        const auto result = [&](const std::string& c)
        {
            return get("/admin/commands/" + c + "/machines")["machines"][0];
        };

        engine.checkNow();
        UPDRAFT_TRY(result(id)["final"].asBool(), 30000);
        UPDRAFT_COMPARE(result(id)["outcome"].asString(), std::string("applied"));

        const std::string stored = get("/admin/commands/" + id + "/output?machine=" + me + "&after=0").dump() +
                                   get("/admin/commands/" + id + "/script").dump();
        for (const std::string& text : { FleetServerTest::bodies(server), stored })
        {
            for (const char* word : { "the-secret-word", "an-argument", "a-problem" })
            {
                REQUIRE_MESSAGE(!base::Text::contains(text, word), word);
            }
        }

        const auto shown = ctl({ "output", "--command", id, "--machine", me });

        REQUIRE_MESSAGE(shown.first == 0, shown.second);

        for (const char* word : { "the-secret-word an-argument", "a-problem", "Opened with your key" })
        {
            REQUIRE_MESSAGE(base::Text::contains(shown.second, word), shown.second);
        }

        const auto results = ctl({ "results", id });

        REQUIRE_MESSAGE((results.first == 0 && base::Text::contains(results.second, "the-secret-word an-argument")),
                        results.second);

        for (const auto& blind :
             { ctl({ "output", "--command", id, "--machine", me }, false), ctl({ "results", id }, false) })
        {
            REQUIRE_MESSAGE(base::Text::contains(blind.second, "Only whoever approved the script"), blind.second);
            REQUIRE_MESSAGE(!base::Text::contains(blind.second, "the-secret-word"), blind.second);
        }

        // nobody gets a script in clear past the server, and a machine would not run it either
        fleet::Command clear = test::Operators::script(99, me, body, shell);
        const auto sent =
            test::Fetch::run("POST", base + "/admin/commands", ::updraft::test::TestAdmin::kToken, f.sign(clear));

        UPDRAFT_COMPARE(sent.status, 400);
        REQUIRE_MESSAGE(base::Text::contains(sent.body, "encrypted for its machines"), sent.body);
    }
};

UPDRAFT_CASE(TstSealedScript, onlyTheMachinesAndTheApproverReadIt)
UPDRAFT_CASE(TstSealedScript, theSecondPersonReadsIt)
UPDRAFT_CASE(TstSealedScript, whatCannotBeSealed)
UPDRAFT_CASE(TstSealedScript, lettersWithoutRandomNumbers)
UPDRAFT_CASE(TstSealedScript, whoGetsIt)
UPDRAFT_CASE(TstSealedScript, theMachinesSide)
UPDRAFT_CASE(TstSealedScript, theOutputOpens)
UPDRAFT_CASE(TstSealedScript, whatAHostileServerTries)
UPDRAFT_CASE(TstSealedScript, theApproversOwnCopy)
UPDRAFT_CASE(TstSealedScript, theSecondPersonsReview)
UPDRAFT_CASE(TstSealedScript, whatWasSignedDecides)
UPDRAFT_CASE(TstSealedScript, resultsLookWhoApprovedIt)
UPDRAFT_CASE(TstSealedScript, theServersPageNeedsAReason)
UPDRAFT_CASE(TstSealedScript, updraftctlLooksWhoApprovedIt)
UPDRAFT_CASE(TstSealedScript, allTheWayAndBack)
