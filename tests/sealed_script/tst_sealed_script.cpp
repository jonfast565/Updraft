// Encrypted scripts: who can read what, what a hostile fleet server can and cannot do, and the whole way from updraftctl over
// the server to the agent and back.
#include "RootText.h"
#include "../agent/AgentFixture.h"
#include "../support/Answered.h"
#include "../support/Fetch.h"
#include "../support/FleetServerTest.h"
#include "../support/Joined.h"
#include "../support/MarkedCommand.h"
#include "../support/SealedScripts.h"
#include "ChildProcess.h"
#include "updraft/agent/ScriptSecrecy.h"
#include "updraft/base/Fs.h"
#include "updraft/fleet/CommandReview.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/model/SealedOutput.h"
#include "updraft/results/Collector.h"
#include "updraft/sealed_script/PageReader.h"
#include "updraft/sealed_script/Recipients.h"
#include "updraft/sealed_script/ScriptSealer.h"

#include "Test.h"
#include "TestLoop.h"
#include "TestUtil.h"

using namespace updraft;
using namespace updraft::sealed_script;
using namespace agenttest;
using base::Crypto;
using base::Json;
using certs::EnrolledMachine;
using Standing = EnrolledMachine::Standing;

namespace
{

const std::string kSecret = "echo the-secret-word";

// A machine with a key of its own.
struct Machine
{
    std::string id;
    Crypto::KeyPair key = Crypto::generateKeyPair();

    explicit Machine(std::string name)
        : id(std::move(name))
    {}

    Json entry(std::vector<std::string> groups = {}) const
    {
        Json g = Json::Array{};

        for (const std::string& x : groups)
        {
            g.push(x);
        }

        return Json().set("id", id).set("label", "pc-" + id).set("host_groups", g);
    }

    EnrolledMachine joined(Standing s = Standing::Vouched) const
    {
        EnrolledMachine e;
        e.machine = id;
        e.key = key.publicKey;
        e.access = "open";
        e.standing = s;

        if (e.believed())
        {
            e.keys = { key.publicKey };
        }

        if (s == Standing::Vouched)
        {
            e.name = "pc-" + id;
        }

        return e;
    }
};

struct Lab
{
    Machine a{ "aaaa000011112222" }, b{ "bbbb000011112222" };
    Crypto::KeyPair me = Crypto::generateKeyPair(), second = Crypto::generateKeyPair(),
                    stranger = Crypto::generateKeyPair();
    std::map<std::string, std::vector<std::string>> vouched; // machine -> its keys

    Json machines() const
    {
        Json l = Json::Array{};
        l.push(a.entry({ "web" }));
        l.push(b.entry());
        return l;
    }

    std::vector<EnrolledMachine> enrolled() const { return { a.joined(), b.joined(Standing::Fits) }; }

    fleet::Command plain() const
    {
        fleet::Command c;
        c.id = "cmd-1";
        c.account = "alex";
        c.serial = 7;
        c.action = fleet::CommandAction::RunScript;
        c.allMachines = true;
        c.issued = base::Time::now();
        c.expires = c.issued + std::chrono::hours(1);
        c.script.interpreter = "sh";
        c.script.body = kSecret;
        c.script.args = { "one" };
        return c;
    }

    fleet::CommandTarget all() const
    {
        fleet::CommandTarget t;
        t.all = true;
        return t;
    }

    std::vector<ScriptSealer::Machine> to() const { return Recipients::of(machines(), all(), enrolled()).keys(); }

    fleet::Command sealed(const std::vector<std::string>& people = {}) const
    {
        return test::SealedScripts::of(plain(), to(), me.secretKey, people);
    }

    PageReader reader(bool withKey = true)
    {
        PageReader r(
            [this](const std::string& m)
            {
                return vouched[m];
            });

        if (withKey)
        {
            REQUIRE(r.addKey(me.secretKey));
        }

        return r;
    }

    void vouch() { vouched = { { a.id, { a.key.publicKey } }, { b.id, { b.key.publicKey } } }; }

    Json chunk(const Machine& from, std::int64_t seq, const std::string& stream, const std::string& text,
               const std::string& command = "cmd-1") const
    {
        const auto sign = [&](std::string_view t)
        {
            return Signature::make(DocumentKind::Output, t, from.key.secretKey)->signature;
        };

        return Json()
            .set("seq", seq)
            .set("stream", "sealed")
            .set("data", SealedOutput::seal({ command, from.id, seq }, stream, text, { me.publicKey }, sign,
                                            SealedLetter::random()));
    }
};

Json page(std::vector<Json> chunks, bool final = true, const std::string& outcome = "applied")
{
    Json list = Json::Array{};

    for (Json& c : chunks)
    {
        list.push(std::move(c));
    }

    Json p = Json().set("chunks", std::move(list)).set("final", final).set("more", false).set("truncated", false);
    return final ? p.set("outcome", outcome) : p;
}

std::string textOf(const Json& page)
{
    std::string s;

    for (const Json& c : page["chunks"].array())
    {
        s += c["stream"].asString() + ":" + c["data"].asString() + ";";
    }

    return s;
}

const std::string kPath = "/admin/commands/cmd-1/output?machine=aaaa000011112222&after=";
const std::string kEnd = R"({"outcome":"applied"})";

} // namespace

class TstSealedScript
{
public:
    void onlyTheMachinesAndTheApproverReadIt()
    {
        Lab l;
        const fleet::Command sent = l.sealed();
        const std::string wire = fleet::CommandCodec::encode(sent);

        for (const char* word : { "the-secret-word", "interpreter", "one" })
        {
            REQUIRE_MESSAGE(!base::Text::contains(wire, word), word);
        }

        REQUIRE(!base::Text::contains(sent.sealedScript, l.a.key.publicKey)); // nor whose keys it is for
        std::string why;
        const auto c = fleet::CommandCodec::decode(wire, &why);
        REQUIRE_MESSAGE(c, why);
        REQUIRE((!c->allMachines && c->machines.size() == 2 && c->script.body.empty() && !c->inClear()));

        for (const std::string& key : { l.a.key.secretKey, l.b.key.secretKey, l.me.secretKey })
        {
            const auto s = ScriptSealer::open(*c, key, &why);
            REQUIRE_MESSAGE(s, why);
            UPDRAFT_COMPARE(s->body, kSecret);
            UPDRAFT_COMPARE(s->args, std::vector<std::string>{ "one" });
        }

        REQUIRE(!ScriptSealer::open(*c, l.stranger.secretKey, &why));
        UPDRAFT_COMPARE(why, std::string("it is sealed to other keys"));
        // the same bytes in another command, or under another account, do not open
        fleet::Command moved = *c;
        moved.id = "cmd-2";
        REQUIRE(!ScriptSealer::open(moved, l.a.key.secretKey, &why));
        REQUIRE(base::Text::contains(why, "does not belong to this command"));
        moved = *c;
        moved.account = "sam";
        REQUIRE(!ScriptSealer::open(moved, l.a.key.secretKey, &why));
    }

    // Whoever signs second reads what they sign, and nobody else does.
    void theSecondPersonReadsIt()
    {
        Lab l;
        test::TestFleet f;
        f.enter("alex", Account::Kind::Person, { "command:run-script" }, "", l.me);
        f.enter("sam", Account::Kind::Person, { "command:run-script" }, "", l.second);
        f.enter("jo", Account::Kind::Person, { "command:check-now" }, "", l.stranger);
        f.service("berlin", { "policy" });
        f.automation("bot", { "command:run-script" },
                     { l.a.id }); // its key is on the server: it reads no script of a person
        const auto people = ScriptSealer::approvers(f.trust(), base::Time::now());
        UPDRAFT_COMPARE(people, (std::vector<std::string>{ l.me.publicKey, l.second.publicKey }));
        UPDRAFT_COMPARE(ScriptSealer::approvers(f.trust(), base::Time::now() + std::chrono::hours(24 * 200)).size(),
                        std::size_t(0)); // ended
        fleet::Command c = l.sealed(people);
        UPDRAFT_COMPARE(SealedLetter::readers(c.sealedScript),
                        std::size_t(4)); // two machines, two people: the signer once
        c.needsTwo = true;
        REQUIRE(fleet::CommandCodec::decode(fleet::CommandCodec::encode(c)));
        UPDRAFT_COMPARE(ScriptSealer::open(c, l.second.secretKey, nullptr)->body, kSecret);
        REQUIRE(!ScriptSealer::open(c, l.stranger.secretKey, nullptr));
        REQUIRE(!ScriptSealer::open(l.sealed(), l.second.secretKey, nullptr)); // not when it needs only one
    }

    void whatCannotBeSealed()
    {
        Lab l;
        const auto to = l.to();
        const auto sealed = [&](const fleet::Command& c, const std::vector<ScriptSealer::Machine>& m,
                                const std::vector<std::string>& people = {})
        {
            return ScriptSealer::seal(c, m, people, l.me.secretKey);
        };

        fleet::Command c = l.plain();
        c.action = fleet::CommandAction::CheckNow;
        REQUIRE(!sealed(c, to).command);
        REQUIRE(!ScriptSealer::seal(l.plain(), to, {}, "short").command);
        REQUIRE(!sealed(l.plain(), {}).command);
        REQUIRE(!sealed(l.plain(), { { l.a.id, "short" } }).command);
        REQUIRE(!sealed(l.plain(), { { l.a.id, std::string(32, '\0') } }).command); // no key at all
        REQUIRE(base::Text::contains(
            sealed(l.plain(), std::vector<ScriptSealer::Machine>(ScriptSealer::kMaxMachines + 1, to[0])).error,
            "at most 256"));
        REQUIRE(
            !sealed(l.plain(), to, std::vector<std::string>(ScriptSealer::kMaxPeople + 1, l.second.publicKey)).command);
        c = l.plain();
        c.script.body = std::string(48 * 1024, 'x'); // the longest there is
        REQUIRE(sealed(c, to).command);
        c = l.sealed();
        c.allMachines = true;
        REQUIRE(!fleet::CommandCodec::decode(fleet::CommandCodec::encode(c)));
        c = l.sealed();
        c.sealedScript.resize(20);
        REQUIRE(!fleet::CommandCodec::decode(fleet::CommandCodec::encode(c)));
    }

    // Without random numbers the seed comes from the key and the text: the same again only for the same thing.
    void lettersWithoutRandomNumbers()
    {
        Lab l;
        const std::string seed = SealedLetter::seedFor(l.a.key.secretKey, "place", "text");
        UPDRAFT_COMPARE(seed.size(), SealedLetter::kSeedBytes);
        UPDRAFT_COMPARE(seed, SealedLetter::seedFor(l.a.key.secretKey, "place", "text"));

        for (const std::string& other :
        {
            SealedLetter::seedFor(l.b.key.secretKey, "place", "text"),
            SealedLetter::seedFor(l.a.key.secretKey, "place", "texT"),
            SealedLetter::seedFor(l.a.key.secretKey, "placE", "text"),
            SealedLetter::seedFor(l.a.key.secretKey, "placet", "ext")
        })
        {
            REQUIRE(other != seed);
        }

        const std::string letter = SealedLetter::seal({ l.me.publicKey }, "place", "text", seed);
        REQUIRE(SealedLetter::open(l.me.secretKey, "place", letter).text == "text");
        const auto elsewhere = SealedLetter::open(l.me.secretKey, "another", letter);
        REQUIRE((elsewhere.mine && !elsewhere.text));
        const auto notMine = SealedLetter::open(l.stranger.secretKey, "place", letter);
        REQUIRE((!notMine.mine && !notMine.text));
        UPDRAFT_COMPARE(letter.size(), SealedLetter::overhead(1) + 4);
        REQUIRE(SealedLetter::seal({ l.me.publicKey }, "place", "text", "short").empty());
        REQUIRE(SealedLetter::seal({}, "place", "text", seed).empty());
    }

    void whoGetsIt()
    {
        Lab l;
        Json machines = l.machines();
        auto r = Recipients::of(machines, l.all(), l.enrolled());
        UPDRAFT_COMPARE(r.problem(), std::string());
        REQUIRE((r.ready.size() == 2 && r.left() == 0));
        fleet::CommandTarget t;
        t.groups = { "web" };
        r = Recipients::of(machines, t, l.enrolled());
        REQUIRE((r.ready.size() == 1 && r.ready[0].id == l.a.id));
        t = {};
        t.machines = { l.b.id, "0123456789abcdef" };
        r = Recipients::of(machines, t, { l.a.joined(), l.b.joined() });
        UPDRAFT_COMPARE(r.out, std::vector<std::string>{ "Machine 01234567" });
        UPDRAFT_COMPARE(r.problem(), std::string("Not in the fleet: Machine 01234567."));
        UPDRAFT_COMPARE(r.problem(true), std::string());

        // The server swaps the names of two machines somebody vouched for: whoever chose one by its name would get the other.
        const auto both = std::vector{ l.a.joined(), l.b.joined() };
        Json swapped = Json::Array{};
        swapped.push(l.a.entry({ "web" }).set("label", "pc-" + l.b.id));
        swapped.push(l.b.entry().set("label", "pc-" + l.a.id));
        t = {};
        t.machines = { l.a.id };
        REQUIRE(Recipients::of(machines, t, both).problem().empty());
        r = Recipients::of(swapped, t, both);
        UPDRAFT_COMPARE(r.problem(), std::string("Nobody has vouched for the name of: pc-bbbb000011112222."));
        REQUIRE((r.ready.empty() && r.left() == 1 && !r.problem(true).empty()));
        REQUIRE(Recipients::of(swapped, l.all(), both).ready.size() == 2); // nobody chose by name
        t.machines = { l.b.id };
        UPDRAFT_COMPARE(Recipients::of(machines, t, l.enrolled()).renamed.size(),
                        std::size_t(1)); // joined with one's own code: that is its key, not its name
        swapped = Json::Array{ Json().set("id", l.b.id) };
        REQUIRE(Recipients::of(swapped, t, both).ready.size() == 1); // it tells no name: it goes by its id

        // joined, and not heard of yet
        r = Recipients::of(Json(Json::Array{}), l.all(), l.enrolled());
        REQUIRE((r.problem().empty() && r.ready.size() == 2 && r.ready[0].name == "Machine aaaa0000"));

        // nobody vouched for b's key: the server may have made it up, so nothing is sealed to it unasked
        r = Recipients::of(machines, l.all(), { l.a.joined(), l.b.joined(Standing::Open) });
        UPDRAFT_COMPARE(r.problem(), std::string("Nobody has vouched for: pc-bbbb000011112222."));
        REQUIRE((r.problem(true).empty() && r.keys().size() == 1 && r.keys()[0].key == l.a.key.publicKey));
        // another key than the one vouched for
        r = Recipients::of(machines, l.all(), { l.a.joined(), l.b.joined(Standing::Broken) });
        REQUIRE((r.broken.size() == 1 && r.keys().size() == 1));
        REQUIRE(base::Text::contains(r.problem(), "Not the key that was vouched for: pc-bbbb000011112222"));
        // shut out, or not in the list at all
        EnrolledMachine shut = l.b.joined();
        shut.access = "shut";
        UPDRAFT_COMPARE(Recipients::of(machines, l.all(), { l.a.joined(), shut }).out.size(), std::size_t(1));
        UPDRAFT_COMPARE(Recipients::of(machines, l.all(), {}).out.size(), std::size_t(2));
        UPDRAFT_COMPARE(Recipients::of(machines, l.all(), {}).problem(true),
                        std::string("No machine that can be sent a script."));
    }

    void theMachinesSide()
    {
        Lab l;
        test::TempDir dir;
        const auto me = test::Joined::in(dir.path() + "/a", l.a.id, l.a.key);
        const agent::ScriptSecrecy side(*me, l.a.id);
        std::string why;
        const auto code = [&](fleet::Command c, const agent::ScriptSecrecy& s)
        {
            return s.open(&c, &why);
        };

        fleet::Command c = l.sealed();
        UPDRAFT_COMPARE(side.open(&c, &why), std::string());
        UPDRAFT_COMPARE(c.script.body, kSecret);
        UPDRAFT_COMPARE(code(l.plain(), side), std::string("clear-text"));
        fleet::Command check = l.plain();
        check.action = fleet::CommandAction::CheckNow;
        UPDRAFT_COMPARE(code(check, side), std::string()); // it has no script to hide
        const auto other = test::Joined::in(dir.path() + "/x", l.a.id, l.stranger);
        UPDRAFT_COMPARE(code(l.sealed(), agent::ScriptSecrecy(*other, l.a.id)), std::string("sealed-key"));

        // renewed while the script was on its way: the key before still opens it, for a month
        const auto renewed = test::Joined::in(dir.path() + "/n", l.a.id, l.stranger, l.a.key.secretKey);
        UPDRAFT_COMPARE(code(l.sealed(), agent::ScriptSecrecy(*renewed, l.a.id)), std::string());
        const auto longAgo = test::Joined::in(dir.path() + "/o", l.a.id, l.stranger, l.a.key.secretKey,
                                              base::Time::now() - MachineKey::kOpensFor - std::chrono::hours(1));
        UPDRAFT_COMPARE(code(l.sealed(), agent::ScriptSecrecy(*longAgo, l.a.id)), std::string("sealed-key"));

        // its output goes to those who signed, and only while that script runs
        agent::ScriptSecrecy running(*me, l.a.id);
        REQUIRE(!running.seals("cmd-1"));
        running.begin(
            c, fleet::ApprovedBy
            {
                {
                    { "alex", "Alex", KeyFingerprint::of(l.me.publicKey), l.me.publicKey },
                    { "sam", "Sam", KeyFingerprint::of(l.second.publicKey), l.second.publicKey }
                }
            });
        REQUIRE((running.seals("cmd-1") && !running.seals("cmd-2")));
        const std::string out = running.seal(1, "out", "words");

        for (const std::string& key : { l.me.secretKey, l.second.secretKey })
        {
            const auto piece = SealedOutput::open({ "cmd-1", l.a.id, 1 }, out, key);
            REQUIRE((piece && piece->data == "words" && piece->from({ l.a.key.publicKey }) &&
                     !piece->from({ l.b.key.publicKey })));
        }

        REQUIRE(!SealedOutput::open({ "cmd-1", l.a.id, 1 }, out, l.stranger.secretKey));
        running.end();
        REQUIRE(!running.seals("cmd-1"));
    }

    void theOutputOpens()
    {
        Lab l;
        const Json whole =
            page({ l.chunk(l.a, 1, "out", "hello\n"), l.chunk(l.a, 2, "err", "oops\n"), l.chunk(l.a, 3, "end", kEnd) });
        PageReader r = l.reader();
        Json got = r.read(kPath + "0", whole);
        UPDRAFT_COMPARE(textOf(got), std::string("out:hello\n;err:oops\n;"));
        UPDRAFT_COMPARE(got["sealed"].asString(), std::string("unchecked")); // nobody vouched for the machine
        l.vouch();
        r.again();
        UPDRAFT_COMPARE(r.read(kPath + "0", whole)["sealed"].asString(), std::string("opened"));
        l.vouched[l.a.id] = { l.stranger.publicKey, l.a.key.publicKey }; // it has renewed its key since
        r.again();
        UPDRAFT_COMPARE(r.read(kPath + "0", whole)["sealed"].asString(), std::string("opened"));
        // two views of the same output, each at its own place
        UPDRAFT_COMPARE(r.read(kPath + "3", page({}))["sealed"].asString(), std::string("opened"));
        PageReader blind = l.reader(false);
        got = blind.read(kPath + "0", whole);
        UPDRAFT_COMPARE(got["sealed"].asString(), std::string("no-key"));
        UPDRAFT_COMPARE(textOf(got), std::string());
        REQUIRE(blind.addKey(l.me.secretKey));
        UPDRAFT_COMPARE(blind.read(kPath + "0", whole)["sealed"].asString(), std::string("opened"));
        const Json clear =
            page({ Json().set("seq", 1).set("stream", "out").set("data", "x") }).set("action", "vm-start");
        got = r.read("/admin/commands/cmd-9/output?machine=m&after=0",
                     clear); // not a script, as the server says: shown, and marked
        UPDRAFT_COMPARE(textOf(got), std::string("out:x;"));
        UPDRAFT_COMPARE(got["sealed"].asString(), std::string("unproven"));

        for (const char* mark : { "opened", "server", "unchecked" })
        { // the mark is this reader's to give: the server's own is dropped
            UPDRAFT_COMPARE(
                r.read("/admin/commands/cmd-9/output?machine=m&after=0", Json(clear).set("sealed", mark))["sealed"]
                    .asString(),
                std::string("unproven"));
            UPDRAFT_COMPARE(r.read("/admin/commands/cmd-8/output?machine=m&after=0",
                                   page({}).set("action", "vm-start").set("sealed", mark))["sealed"]
                                .asString(),
                            std::string());
        }

        REQUIRE(r.read("/admin/machines", clear) == clear);
    }

    void whatAHostileServerTries()
    {
        Lab l;
        l.vouch();
        const auto note = [&](std::vector<Json> chunks, const std::string& outcome = "applied", bool expected = false,
                              bool named = false)
        {
            PageReader r = l.reader();

            if (expected)
            {
                r.expect("cmd-1");
            }

            Json p = page(std::move(chunks), true, outcome);

            if (named)
            {
                p.set("action", "run-script");
            }

            const Json got = r.read(kPath + "0", p);
            REQUIRE(!base::Text::contains(textOf(got), "evil"));
            return got["sealed"].asString();
        };

        const Json one = l.chunk(l.a, 1, "out", "1"), two = l.chunk(l.a, 2, "out", "2"),
                   end = l.chunk(l.a, 3, "end", kEnd);
        UPDRAFT_COMPARE(note({ one, two, end }), std::string("opened"));
        UPDRAFT_COMPARE(note({ one, two }), std::string("missing"));               // the tail
        UPDRAFT_COMPARE(note({ one, end }), std::string("missing"));               // the middle
        UPDRAFT_COMPARE(note({ two, end }), std::string("missing"));               // the start
        UPDRAFT_COMPARE(note({ one, two, end }, "failed"), std::string("forged")); // another outcome than the machine's
        const Json clear = Json().set("seq", 2).set("stream", "out").set("data", "evil");
        UPDRAFT_COMPARE(note({ one, clear, end }), std::string("forged"));
        UPDRAFT_COMPARE(note({ l.chunk(l.b, 1, "out", "evil"), two, end }), std::string("forged")); // another machine
        UPDRAFT_COMPARE(note({ l.chunk(Machine(l.a.id), 1, "out", "evil"), two, end }),
                        std::string("forged")); // a key of its own
        UPDRAFT_COMPARE(note({ Json(two).set("seq", 1), Json(one).set("seq", 2), end }),
                        std::string("forged")); // another order
        UPDRAFT_COMPARE(note({ l.chunk(l.a, 1, "out", "evil", "cmd-0"), two, end }),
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
        Lab l;
        const Json answer = Json().set("account", "alex").set("sealed", Crypto::toBase64(l.sealed().sealedScript));
        UPDRAFT_COMPARE(l.reader().read("/admin/commands/cmd-1/script", answer)["script"]["body"].asString(), kSecret);
        REQUIRE(l.reader(false).read("/admin/commands/cmd-1/script", answer)["script"].isNull());
        REQUIRE(l.reader().read("/admin/commands/cmd-2/script", answer)["script"].isNull());
        REQUIRE(l.reader().read("/admin/commands/cmd-1/script", Json(answer).set("account", "sam"))["script"].isNull());
    }

    // Nobody signs a script they could not read.
    void theSecondPersonsReview()
    {
        Lab l;
        test::Operator alex("Alex", { "run-script" }), sam("Sam", { "run-script" });
        const Trust trust = test::Operators::trust({ &alex, &sam }, { "run-script" });
        fleet::Command c = l.plain();
        c.account = alex.id();
        const std::string waiting = test::Operators::envelope(
            test::SealedScripts::of(c, l.to(), alex.pair.secretKey, { sam.pair.publicKey }), { &alex });
        std::string why;
        auto review = fleet::CommandReview::open(waiting, trust, base::Time::now(), &why);
        REQUIRE_MESSAGE(review, why);
        REQUIRE(review->scriptUnread());
        const auto blind = review->approve(sam.pair.secretKey, base::Time::now());
        REQUIRE_MESSAGE((blind.body.empty() && base::Text::contains(blind.error, "script")), blind.error);
        const auto script = ScriptSealer::open(review->command(), sam.pair.secretKey, &why);
        REQUIRE_MESSAGE(script, why);
        review->setScript(*script);
        REQUIRE(!review->scriptUnread());
        const auto both = review->approve(sam.pair.secretKey, base::Time::now());
        REQUIRE_MESSAGE(!both.body.empty(), both.error);
    }

    // What a signed command shows: whose it is and whether it is a script. A server can't make more of it than was signed.
    void whatWasSignedDecides()
    {
        using Kind = fleet::SentCommand::Kind;
        test::MarkedCommand s;
        const auto kind = [&](const std::string& envelope, const Trust& trust)
        {
            return fleet::SentCommand::kind(envelope, s.kId, trust);
        };

        const auto now = [&](const std::string& envelope)
        {
            return kind(envelope, s.fleet.trust());
        };

        REQUIRE(now(s.byAutomation()) == Kind::AutomaticScript);
        REQUIRE(now(s.byPerson()) == Kind::Script);
        REQUIRE(now(s.noScriptByPerson()) == Kind::Other);
        REQUIRE(now(s.byAutomation("cmd-2")) == Kind::Unknown); // another one of its scripts

        for (const char* none : { "", "null", "{}" })
        {
            REQUIRE(now(none) == Kind::Unknown);
        }

        // The server has automation's key: neither a second signature nor one in place of the person's makes the script automation's.
        auto e = *fleet::CommandEnvelope::parse(s.byPerson());
        const auto bots = *fleet::CommandSigner::signPayload(e.payload, s.bot);
        e.signatures.push_back(bots);
        REQUIRE(now(e.dump()) == Kind::Script);
        e.signatures = { bots };
        REQUIRE(now(e.dump()) == Kind::Unknown);
        // Nor does it make a person's script something else, whose output would be believed in clear.
        fleet::Command other = s.script("bot");
        other.action = fleet::CommandAction::CheckNow;
        other.script = {};
        REQUIRE(now(fleet::CommandSigner::sign(other, s.bot)) == Kind::Unknown);
        other.account = "alex";
        REQUIRE(now(fleet::CommandSigner::sign(other, s.bot)) == Kind::Unknown);
        // A certificate that has ended since still shows it; one that wasn't good on the day of the command, or that nobody lists, doesn't.
        test::MarkedCommand old(base::Time::now() - std::chrono::hours(24 * 60));
        REQUIRE(kind(old.byAutomation(), old.fleet.trust()) == Kind::AutomaticScript);
        fleet::Command late = old.script("bot");
        late.issued += std::chrono::hours(24 * 40);
        late.expires += std::chrono::hours(24 * 40);
        REQUIRE(kind(old.sign(late, old.bot), old.fleet.trust()) == Kind::Unknown);
        REQUIRE(kind(old.byAutomation(), s.fleet.trust()) == Kind::Unknown);
        REQUIRE(now(old.byAutomation()) == Kind::Unknown);
        REQUIRE(kind(s.byAutomation(), Trust()) == Kind::Unknown);
    }

    // Results as every client collects them, from a server that lies about whose command it was and what it was.
    void resultsLookWhoApprovedIt()
    {
        using Text = results::Row::Text;
        test::MarkedCommand s;
        Trust trust = s.fleet.trust();
        PageReader reader(
            [](const std::string&)
            {
                return std::vector<std::string>();
            });
        const auto collect = [&](bool expected = false)
        {
            reader = PageReader(
                [](const std::string&)
                {
                    return std::vector<std::string>();
                });
            reader.setTrust(
                [&trust]
                {
                    return trust;
                });

            if (expected)
            {
                reader.expect(s.kId);
            }

            s.asked.clear();
            return std::make_unique<results::Collector>(
                [&](const std::string& path, results::Collector::Reply done)
                {
                    const Json a = s.answer(path);
                    done(a.isNull() ? 404 : 200, reader.read(path, a));
                },
                results::Collector::Request
                {
                    { s.kId },
                    std::nullopt,
                    true
                },
                [&](const std::string& c, const Json& e)
                {
                    return reader.automatic(c, e);
                });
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

        const std::string envelope = PageReader::envelopePath(s.kId), runs = PageReader::outputPath(s.kId, true);

        for (const std::string& lie : { s.byPerson(), s.byAutomation("cmd-2"), std::string() })
        {
            for (const bool ordinary : { false, true })
            {
                s.envelope = lie;
                s.ordinary = ordinary;
                const auto c = collect();
                const results::Row r = after(*c);
                REQUIRE((text(*c).empty() && r.text == (ordinary ? Text::Forged : Text::Sealed)));
                UPDRAFT_COMPARE(s.asked[envelope], 1);
                UPDRAFT_COMPARE(s.asked[runs], 0);
            }
        }

        // Automation's own: read, and always as what the server says.
        s.ordinary = false;
        s.envelope = s.byAutomation();
        auto c = collect();
        REQUIRE((after(*c).text == Text::ServerOpened && text(*c) == std::string(s.kInvented) + "\n"));
        c->poll();
        UPDRAFT_COMPARE(s.asked[envelope], 1);
        s.sealed = "missing";
        REQUIRE(after(*collect()).text == Text::ServerPart);
        s.sealed = "opened";
        REQUIRE(after(*collect(true)).text == Text::Sealed); // sent from here, so it is a person's
        // Without a trust file nothing shows it; once there is one, it is looked at again.
        trust = Trust();
        c = collect();
        REQUIRE(after(*c).text == Text::Sealed);
        trust = s.fleet.trust();
        c->openAgain();
        REQUIRE(after(*c).text == Text::ServerOpened);

        // Unmarked clear text of something that is no script, as the server says.
        s.marked = false;
        s.ordinary = true;
        s.action = "packages";
        s.envelope = s.noScriptByPerson();
        c = collect();
        REQUIRE((after(*c).text == Text::Complete && text(*c) == std::string(s.kInvented) + "\n"));
        s.envelope = s.byPerson();
        c = collect();
        REQUIRE((after(*c).text == Text::Forged && text(*c).empty()));
        s.envelope.clear(); // it can't be told: shown, and said
        c = collect();
        REQUIRE((after(*c).text == Text::Unproven && after(*c).hasText() && !c->report().rows[0].textNote().empty()));
        UPDRAFT_COMPARE(s.asked[envelope], 1);
        s.removed = true; // that some of it is gone doesn't take the mark off
        c = collect();
        REQUIRE((after(*c).text == Text::Unproven &&
                 base::Text::contains(c->report().rows[0].textNote(), "Not all of it")));
        s.envelope = s.byPerson();
        REQUIRE(after(*collect()).text == Text::Forged);
        s.removed = false;
        s.envelope = s.byAutomation(); // not marked, and automation's all the same: on every machine
        s.machines = { s.kMachine, "bbbb000011112222" };
        c = collect();
        c->poll();
        REQUIRE(c->report().rows.size() == 2);

        for (const results::Row& r : c->report().rows)
        {
            REQUIRE(r.text == Text::ServerOpened);
        }
    }

    // The server's page is not passed on by whoever asks for it without having looked.
    void theServersPageNeedsAReason()
    {
        test::MarkedCommand s;
        PageReader r(
            [](const std::string&)
            {
                return std::vector<std::string>();
            });
        r.setTrust(
            [&]
            {
                return s.fleet.trust();
            });
        const std::string path = PageReader::outputPath(s.kId, true) + "?machine=" + s.kMachine + "&after=0";
        const auto read = [&]
        {
            return r.read(path, s.answer(path));
        };

        REQUIRE((read()["chunks"].size() == 0 && read()["sealed"].asString() == "forged"));
        REQUIRE(r.automatic(s.kId, Json().set("envelope", *Json::parse(s.byAutomation()))));
        REQUIRE((read()["chunks"].size() == 1 && read()["sealed"].asString() == "server"));
        s.sealed = ""; // it doesn't get to leave the note out
        UPDRAFT_COMPARE(read()["sealed"].asString(), std::string("server"));
        r.expect(s.kId);
        REQUIRE((read()["chunks"].size() == 0 &&
                 !r.automatic(s.kId, Json().set("envelope", *Json::parse(s.byAutomation())))));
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
            args.insert(args.end(), { "--server", base, "--token-file", ::updraft::test::tokenFile("admin") });
            base::Process::Options o;
            o.environment = env;
            const auto r = base::Process::run(UPDRAFTCTL_EXE, args, o);
            return r.output + r.errorOutput;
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
        const std::string shell = "cmd", body = "@echo off\r\necho the-secret-word %1\r\necho a-problem 1>&2\r\n";
#else
        const std::string shell = "sh", body = "echo the-secret-word $1\necho a-problem >&2\n";
#endif
        Fixture f;
        f.fleet.account(f.publisher.id()).may.push_back(Right::kEnrol);
        REQUIRE(f.init());
        std::string why, err;
        f.publish("1.0.0", f.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
        f.setPolicy(1, "1.0.0");
        FleetServer::Options so;
        so.adminToken = "admin";
        so.keepBodies = true;
        so.http.maxRequest = 4 * 1024 * 1024;
        FleetServer server(so);
        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), err);
        const std::string base = "http://127.0.0.1:" + std::to_string(server.port()), keyFile = f.root + "/pub.key",
                          script = f.root + "/s.txt";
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
            test::Process p;
            base::Environment env = base::Environment::system();
            env.remove("UPDRAFT_APPROVAL_KEY");
            f.fleet.tell(f.root, &env);
            p.setProcessEnvironment(env);
            a.insert(a.begin(), "fleet");

            for (const char* x :
                 { "--server", base.c_str(), "--token-file", ::updraft::test::tokenFile("admin").c_str() })
            {
                a.push_back(x);
            }

            if (key)
            {
                a.push_back("--key");
                a.push_back(keyFile);
            }

            const test::Answered::Call c = test::Answered::yes(UPDRAFTCTL_EXE, a);
            p.start(c.program, c.args);
            test::Wait::waitFor(
                [&]
                {
                    return p.state() == test::Process::NotRunning;
                },
                30000);
            return std::pair<int, std::string>(p.exitCode(),
                                               std::string(p.readAllStandardOutput() + p.readAllStandardError()));
        };

        const auto get = [&](const std::string& path)
        {
            return Json::parse(test::Fetch::run("GET", base + path, "admin", {}).body).value_or(Json());
        };

        TestEngine e(cfg);
        REQUIRE_MESSAGE(e.start(&err), err);
        e.checkNow();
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
        REQUIRE_MESSAGE(base::Text::contains(ctl(without).second, "No machine that can be sent a script"), "left out");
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

        e.checkNow();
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
        const auto sent = test::Fetch::run("POST", base + "/admin/commands", "admin", f.sign(clear));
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
