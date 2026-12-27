// Who signed a command, and commands two people sign: rights, the envelope, every way of tampering with it, and what the second person
// is shown.
#include "updraft/base/Text.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandReview.h"
#include "updraft/fleet/Approvers.h"
#include "updraft/fleet/ApprovalMode.h"

#include "Operators.h"
#include "Test.h"

#include <algorithm>
#include <functional>
#include <map>

using namespace updraft;
using namespace updraft::fleet;
using base::Json;
using test::Operator;
using test::Operators;

namespace
{

const std::string kMe = "00112233aabbccdd";

struct People
{
    Operator alex{ "Alex from IT", { "run-script", "install", "job" } }, sam{ "Sam", { "run-script", "install" } },
        kim{ "Kim", { "check-now" } }, lee{ "", { "run-script" } }, stranger{ "Stranger", { "run-script" } };
    Trust trust = Operators::trust({ &alex, &sam, &kim, &lee }, { "run-script" });
    CommandContext ctx
    {
        kMe,
        {
            "lab"
        },
        base::Time::now(),
        {},
        {}
    };

    VerifiedCommand verify(const std::string& envelope) const { return CommandVerifier::verify(envelope, trust, ctx); }

    std::string code(const std::string& envelope) const
    {
        const auto v = verify(envelope);
        return v.command ? "accepted" : v.code.empty() ? v.error : v.code;
    }
};

bool has(const std::string& text, const std::string& part)
{
    return base::Text::contains(text, part);
}

} // namespace

class TstApprovers
{
public:
    // An action that is missing here could not be signed by anybody: whoever adds one has to say who may.
    void everyActionHasARight()
    {
        for (int i = 0; i < 64; ++i)
        {
            const auto a = CommandAction(i);
            const std::string name = CommandCodec::actionName(a);

            if (name.empty())
            {
                continue;
            }

            const Rights::Entry* e = Rights::find(a);
            CHECK_MESSAGE(e, name);
            UPDRAFT_COMPARE(Rights::of(a), "command:" + name);

            // what a stolen server must never be able to do
            for (const char* own :
                 { "run-script", "terminal", "desktop", "macro", "collect", "fetch", "vm", "netboot" })
            {
                if (name == own)
                {
                    REQUIRE((e->person && !e->service));
                }
            }

            for (const char* never :
            {
                "terminal", "desktop", "manage", "macro", "collect", "fetch", "vm", "netboot", "local-account", "pause",
                "uninstall"
            })
            {
                if (name == never)
                {
                    REQUIRE(!e->automation);
                }
            }

            UPDRAFT_COMPARE(e->automation,
                            Right::automatic(Rights::of(a))); // what a trust file may say, and what counts
        }

        REQUIRE(Rights::table().size() >= 17);
    }

    // How much needs a person: what changes, and that going back and forth leaves nothing behind.
    void aModeIsAStartingPointForRights()
    {
        using fleet::ApprovalMode;
        test::TestFleet f;
        f.person("alex", { "command:desktop", "command:run-script", "command:terminal", "release" });
        f.service("berlin", { "policy", "settings", "software" });
        f.service("builds", { "release" });
        f.automation("bot", { "command:check-now" }, { "0011223344556677" });
        const auto to = [&](ApprovalMode::Kind k)
        {
            const auto c = ApprovalMode::change(k, f.file);

            for (const auto& [id, may] : c.may)
            {
                f.account(id).may = may;
            }

            f.file.twoPersonActions = c.needsTwo;
            UPDRAFT_COMPARE(f.file.problem(), std::string()); // one that agents would take
            const auto again = ApprovalMode::change(k, f.file);
            REQUIRE((again.may.empty() && again.needsTwo == f.file.twoPersonActions));
        };

        to(ApprovalMode::Kind::Central);
        REQUIRE((f.account("alex").allows("command:terminal") && f.file.twoPersonActions.empty()));
        to(ApprovalMode::Kind::TwoPeople);
        REQUIRE((f.file.needsTwo("run-script") && f.file.needsTwo("macro") && !f.file.needsTwo("install")));
        REQUIRE((!f.account("alex").allows("command:terminal") && !f.account("alex").allows("command:desktop") &&
                 f.account("alex").allows("release")));
        to(ApprovalMode::Kind::People);
        REQUIRE((f.account("berlin").may.empty() && f.account("builds").allows("release") &&
                 f.file.twoPersonActions.empty()));
        to(ApprovalMode::Kind::Central);
        UPDRAFT_COMPARE(f.account("berlin").may, (std::vector<std::string>{ "policy", "settings", "software" }));
        REQUIRE(!f.account("alex").allows("command:terminal")); // what was taken away is not given back by itself

        for (const auto k : { ApprovalMode::Kind::Central, ApprovalMode::Kind::TwoPeople, ApprovalMode::Kind::People })
        {
            REQUIRE(ApprovalMode::parse(ApprovalMode::name(k)) == k);
        }

        REQUIRE(!ApprovalMode::parse("everybody"));
    }

    void aRightIsForOneAction()
    {
        const People p;
        const auto may = [&](const Operator& o, CommandAction a)
        {
            return Rights::may(*p.trust.file()->find(o.id()), a);
        };

        REQUIRE((may(p.alex, CommandAction::Job) && !may(p.sam, CommandAction::Job)));
        REQUIRE((Rights::needsTwo(p.trust, CommandAction::RunScript) &&
                 !Rights::needsTwo(p.trust, CommandAction::Install)));
        const auto problem = [&](const Operator& o, CommandAction a, bool needsTwo)
        {
            return Rights::approvalProblem(p.trust, a, o.fingerprint(), needsTwo);
        };

        UPDRAFT_COMPARE(problem(p.alex, CommandAction::Install, false), std::string());
        UPDRAFT_COMPARE(problem(p.alex, CommandAction::RunScript, true), std::string());
        REQUIRE(has(problem(p.alex, CommandAction::RunScript, false), "needs two approvals"));
        REQUIRE(has(problem(p.sam, CommandAction::Job, false), "Sam may not approve job"));
        REQUIRE(has(problem(p.alex, CommandAction::Job, true), "Nobody else"));
        REQUIRE(has(problem(p.stranger, CommandAction::Install, false), "no account"));
        REQUIRE(has(Rights::approvalProblem(Trust(), CommandAction::Install, p.alex.fingerprint(), false),
                    "no trust file"));
    }

    void labelsMustBeWhatTheyLookLike()
    {
        REQUIRE(ApproverLabel::valid("Alex from IT"));
        REQUIRE(ApproverLabel::valid("Zo\u00eb"));
        REQUIRE(ApproverLabel::valid("\u5c71\u7530 \u592a\u90ce"));
        REQUIRE(ApproverLabel::valid(std::string(60, 'a')));

        const std::vector<std::string> bad =
        {
            "",
            std::string(61, 'a'),
            " Alex",
            "Alex ",
            "Al\nex",
            "Al\tex",
            std::string("Al\0ex", 5),
            "Al\x7f"
            "ex",
            "Al\u0085ex",
            "Alex\u202etI morf",
            "Al\u200bex",
            "Al\u200dex",
            "Al\u2066ex",
            "Al\u061cex",
            "Al\u2028ex",
            "Al\ufeffex",
            "Al\u00adex",
            "Al\u2800ex",
            "Al\u3164ex",
            "Al\ufe0fex",
            "Al\U000E0041ex",
            "Al\xff"
            "ex",
            "Al\ufffdex",
            "\u00a0Alex"
        };

        for (const std::string& b : bad)
        {
            CHECK_MESSAGE(!ApproverLabel::valid(b), ApproverLabel::revealed(b));
        }

        const auto clash = [](const std::string& a, const std::string& b)
        {
            return ApproverLabel::folded(a) == ApproverLabel::folded(b);
        };

        for (const char* same :
             { "alex from it", "ALEX FROM IT", "Alex\u00a0from IT", "Alex  from IT", "Alex\u2003from\u3000IT" })
        {
            CHECK_MESSAGE(clash("Alex from IT", same), same);
        }

        REQUIRE((clash("Zo\u00eb", "Zoe\u0308") && !clash("Alex from IT", "Alexfrom IT")));
        UPDRAFT_COMPARE(ApproverLabel::revealed("rm\u202e x\r\n\ty\u200b"),
                        std::string("rm<U+202E> x<U+000D>\n\ty<U+200B>"));
    }

    void approversAreDescribedInWords()
    {
        const std::string fp(64, 'a');
        const Approver alex{ "alex", "Alex from IT", fp }, sam{ "sam", "", fp },
            bare{ "", "", "0123456789abcdef" + std::string(48, 'f') };
        UPDRAFT_COMPARE((ApprovedBy{ { alex } }.describe()), std::string("Alex from IT"));
        UPDRAFT_COMPARE((ApprovedBy{ { alex, sam } }.describe()), std::string("Alex from IT and sam"));
        UPDRAFT_COMPARE((ApprovedBy{ { alex, sam, bare } }.describe()),
                        std::string("Alex from IT, sam and unknown key 0123456789abcdef"));
        UPDRAFT_COMPARE(ApprovedBy{}.describe(), std::string("an unknown approver"));
    }

    void whoApprovedIsPartOfTheResult()
    {
        const People p;
        const auto two = p.verify(Operators::envelope(Operators::script(5, kMe), { &p.sam, &p.alex }));
        REQUIRE_MESSAGE(two.command, two.error);
        UPDRAFT_COMPARE(two.approvedBy.describe(),
                        std::string("Alex from IT and Sam")); // the trust file's order, not the envelope's
        UPDRAFT_COMPARE(two.approvedBy.approvers[0].fingerprint, p.alex.fingerprint());

        Command one = Operators::script(6, kMe);
        one.action = CommandAction::CheckNow;
        const auto single = p.verify(Operators::sign(one, p.kim));
        REQUIRE_MESSAGE(single.command, single.error);
        UPDRAFT_COMPARE(single.approvedBy.describe(), std::string("Kim"));
        UPDRAFT_COMPARE(single.command->account, p.kim.id());
    }

    void everyTamperedEnvelopeIsRefused()
    {
        const People p;
        Command c = Operators::script(5, kMe);
        c.account = p.alex.id();
        const std::string good = Operators::envelope(c, { &p.alex, &p.sam });
        UPDRAFT_COMPARE(p.code(good), std::string("accepted"));
        UPDRAFT_COMPARE(p.code(Operators::envelope(c, { &p.sam, &p.alex })),
                        std::string("accepted")); // order means nothing
        const auto edit = [&](const std::function<void(CommandEnvelope&)>& change)
        {
            CommandEnvelope e = *CommandEnvelope::parse(good);
            change(e);
            return p.code(e.dump());
        };

        // stripped to one signature, hers or his
        UPDRAFT_COMPARE(edit(
                            [](CommandEnvelope& e)
                            {
                                e.signatures.pop_back();
                            }),
                        std::string("cosign-missing"));
        UPDRAFT_COMPARE(p.code(Operators::stripped(good, 0)), std::string("cosign-missing"));
        UPDRAFT_COMPARE(p.code(Operators::stripped(good, 1)),
                        std::string("bad-signature")); // it is Alex's command, and Alex's signature is gone
        // one key twice: the same signature copied, under its own or the other's name
        UPDRAFT_COMPARE(edit(
                            [](CommandEnvelope& e)
                            {
                                e.signatures[1] = e.signatures[0];
                            }),
                        std::string("malformed command envelope"));
        UPDRAFT_COMPARE(edit(
                            [](CommandEnvelope& e)
                            {
                                e.signatures[1].signature = e.signatures[0].signature;
                            }),
                        std::string("cosign-missing"));
        // swapped: each signature under the other's name
        UPDRAFT_COMPARE(edit(
                            [](CommandEnvelope& e)
                            {
                                std::swap(e.signatures[0].signature, e.signatures[1].signature);
                            }),
                        std::string("bad-signature"));
        // keys that are not in the list, or may not sign this
        UPDRAFT_COMPARE(p.code(Operators::envelope(c, { &p.alex, &p.stranger })), std::string("cosign-missing"));
        UPDRAFT_COMPARE(p.code(Operators::envelope(c, { &p.stranger })), std::string("unknown-key"));
        UPDRAFT_COMPARE(p.code(Operators::envelope(c, { &p.alex, &p.kim })), std::string("not-allowed"));
        UPDRAFT_COMPARE(p.code(Operators::envelope(Operators::script(5, kMe), { &p.kim, &p.sam })),
                        std::string("not-allowed"));
        UPDRAFT_COMPARE(p.code(Operators::envelope(c, { &p.sam, &p.lee })),
                        std::string("bad-signature")); // in the name of somebody who did not sign
        // junk beside two good signatures changes nothing
        UPDRAFT_COMPARE(p.code(Operators::envelope(c, { &p.stranger, &p.alex, &p.kim, &p.sam })),
                        std::string("accepted"));
        // a changed payload: both signatures fail, and nothing in it is believed
        const auto changed = [&]
        {
            CommandEnvelope e = *CommandEnvelope::parse(good);
            e.payload.replace(e.payload.find("echo hi"), 7, "echo no");
            return p.verify(e.dump());
        }();
        UPDRAFT_COMPARE(changed.code, std::string("bad-signature"));
        UPDRAFT_COMPARE(changed.refusedId, std::string());
        // the second person signed something else
        CommandEnvelope other = *CommandEnvelope::parse(good);
        other.signatures[1] =
            CommandEnvelope::parse(Operators::envelope(Operators::script(5, kMe, "echo bye\n"), { &p.sam }))
                ->signatures[0];
        UPDRAFT_COMPARE(p.code(other.dump()), std::string("cosign-missing"));
        // two signatures put around a command made for one
        UPDRAFT_COMPARE(p.code(Operators::envelopeOf(CommandCodec::encode(c), { &p.alex, &p.sam })),
                        std::string("cosign-missing"));
        UPDRAFT_COMPARE(p.code(Operators::sign(c, p.alex)), std::string("cosign-missing"));
    }

    // Two keys of one account are one person.
    void oneAccountIsNeverTwoPeople()
    {
        const People p;
        test::TestFleet f = Operators::fleet({ &p.alex, &p.sam }, { "run-script" });
        Operator second("", {});
        f.certify(p.alex.id(), 90 * test::TestFleet::kDay, second.pair);
        const Trust trust = f.trust();
        Command c = Operators::script(5, kMe);
        c.account = p.alex.id();
        const auto code = [&](const std::vector<const Operator*>& by)
        {
            const auto v = CommandVerifier::verify(Operators::envelope(c, by), trust, p.ctx);
            return v.command ? "accepted" : v.code;
        };

        UPDRAFT_COMPARE(code({ &p.alex, &second }), std::string("cosign-missing"));
        UPDRAFT_COMPARE(code({ &second, &p.sam }), std::string("accepted"));
        UPDRAFT_COMPARE(code({ &p.alex, &p.sam }), std::string("accepted"));
        REQUIRE(CommandSigner::sign(
                    [&]
                    {
                        Command two = c;
                        two.needsTwo = true;
                        return two;
                    }(),
                    p.alex.pair.secretKey)
                    .empty());
        REQUIRE(!CommandVerifier::verify(Operators::envelope(c, { &p.alex, &p.sam }), Trust(), p.ctx)
                     .command); // without a trust file: nobody
    }

    // A service account is not a person, whatever the file's rights look like, and one that covers other machines signs nothing here.
    void kindAndScopeCount()
    {
        const People p;
        test::TestFleet f = Operators::fleet({ &p.alex, &p.sam });
        f.account(p.sam.id()).allMachines = false;
        f.account(p.sam.id()).machines = { "ffffffffffffffff" };
        Command c = Operators::script(5, kMe);
        UPDRAFT_COMPARE(CommandVerifier::verify(Operators::sign(c, p.sam), f.trust(), p.ctx).code,
                        std::string("not-allowed"));
        REQUIRE(CommandVerifier::verify(Operators::sign(c, p.alex), f.trust(), p.ctx).command);
        Account server = *p.trust.file()->find(p.alex.id());
        server.kind = Account::Kind::Service;
        REQUIRE(!Rights::may(server, CommandAction::RunScript));
    }

    // Commands without a person: only their own, only alone, only here when the machine's owner said so.
    void automationApprovesAloneAndLittle()
    {
        People p;
        test::TestFleet f = Operators::fleet({ &p.alex, &p.sam });
        const std::string bot = f.automation("bot", { "command:run-script", "command:install" }, { kMe });
        const auto verify = [&](Command c, const char* account = "bot")
        {
            c.account = account;
            return CommandVerifier::verify(CommandSigner::sign(c, bot), f.trust(), p.ctx);
        };

        const Command script = Operators::script(5, kMe);
        UPDRAFT_COMPARE(verify(script).code, std::string("automation-off"));
        REQUIRE((verify(script).spent && !verify(script).command));
        REQUIRE(CommandVerifier::verify(Operators::sign(script, p.alex), f.trust(), p.ctx)
                    .command); // people are not asked about it
        p.ctx.automation = true;
        const auto good = verify(script);
        REQUIRE_MESSAGE(good.command, good.error);
        UPDRAFT_COMPARE(good.approvedBy.approvers.size(), std::size_t(1));

        Command c = script;
        c.schedule = TaskSchedule{};
        const auto& a = *f.file.find("bot");
        REQUIRE((!Rights::may(a, c) && Rights::may(a, script))); // nothing that goes on running
        c = script;
        c.needsTwo = true;
        REQUIRE(!Rights::may(a, c));
        c = script;
        c.action = CommandAction::Restart;
        c.script = {};
        UPDRAFT_COMPARE(verify(c).code, std::string("not-allowed")); // no right of its own
        REQUIRE(!verify(c).spent);
        f.account("bot").machines = { "ffffffffffffffff" };
        UPDRAFT_COMPARE(verify(script).code, std::string("not-allowed"));
        REQUIRE(verify(script).error.find("for this machine") != std::string::npos);
    }

    // It is nobody's second signature, neither asked for nor added by whoever holds the server.
    void automationIsNotAPerson()
    {
        People p;
        p.ctx.automation = true;

        Operator bot
        {
            "",
            { "run-script" }
        };

        test::TestFleet f = Operators::fleet({ &p.alex }, { "run-script" });
        Account a;
        a.id = bot.id();
        a.kind = Account::Kind::Automation;
        a.may = bot.rights();
        a.allMachines = false;
        a.machines = { kMe };
        f.file.accounts.push_back(a);
        f.certify(a.id, Account::lasts(a.kind), bot.pair);
        UPDRAFT_COMPARE(f.file.problem(), std::string());
        const Command c = Operators::script(5, kMe);
        const std::string two = Operators::envelope(c, { &p.alex, &bot });
        UPDRAFT_COMPARE(CommandVerifier::verify(two, f.trust(), p.ctx).code, std::string("cosign-missing"));
        UPDRAFT_COMPARE(
            CommandVerifier::verify(Operators::envelope(c, { &bot, &p.alex }), f.trust(), p.ctx).command.has_value(),
            false);
        Command alone = c;
        alone.account = bot.id();
        UPDRAFT_COMPARE(CommandVerifier::verify(CommandSigner::sign(alone, bot.pair.secretKey), f.trust(), p.ctx).code,
                        std::string("cosign-missing"));

        f.file.twoPersonActions.clear();
        Command mine = c;
        mine.account = p.alex.id();
        const auto v = CommandVerifier::verify(Operators::envelopeOf(CommandCodec::encode(mine), { &p.alex, &bot }),
                                               f.trust(), p.ctx);
        REQUIRE_MESSAGE(v.command, v.error);
        UPDRAFT_COMPARE(v.approvedBy.approvers.size(), std::size_t(1)); // whoever is named here can read the answer
        UPDRAFT_COMPARE(v.approvedBy.approvers[0].fingerprint, p.alex.fingerprint());
        REQUIRE(has(Rights::approvalProblem(f.trust(), CommandAction::RunScript, bot.fingerprint(), true),
                    "approves alone"));
        REQUIRE(!Rights::approvalProblem(f.trust(), CommandAction::RunScript, p.alex.fingerprint(), true)
                     .empty()); // there is no other person
        UPDRAFT_COMPARE(Rights::possible(Account::Kind::Automation).size(), std::size_t(7));
    }

    void anEnvelopeHasOneForm()
    {
        const People p;
        const Json good = *Json::parse(Operators::envelope(Operators::script(5, kMe), { &p.alex, &p.sam }));
        const auto parses = [](const Json& j)
        {
            return CommandEnvelope::parse(j.dump()).has_value();
        };

        REQUIRE(parses(good));
        UPDRAFT_COMPARE(CommandEnvelope::parse(good.dump())->dump(), good.dump());
        const Json sig = good["signatures"][0];
        REQUIRE(!parses(Json(good).set("signature", sig["signature"])));
        REQUIRE(!parses(Json(good).set("extra", 1)));

        for (const Json& bad :
             {
                 Json(), Json("x"), Json(Json::Array{}), Json(Json::Array{ sig, sig }),
                 Json(Json::Array{ sig, Json(sig).set("note", "x") }), Json(Json::Array{ Json(sig).set("key", "abc") }),
                 Json(Json::Array{ Json(sig).set("signature", "abc") }), Json(Json::Array{ Json(sig["signature"]) })
             })
        {
            REQUIRE(!parses(Json(good).set("signatures", bad)));
        }
    }

    // Serials are counted for each account, and apart for commands two people sign, each strictly upwards.
    void serialsAreCountedApart()
    {
        People p;
        Command both = Operators::script(5, kMe), single = Operators::script(9, kMe);
        both.account = p.alex.id();
        const std::string waiting = Operators::envelope(both, { &p.alex, &p.sam });
        single.action = CommandAction::Install;
        single.product = "acme";
        single.version = "1.0.0";
        const std::string later = Operators::sign(single, p.alex);
        p.ctx.serials[p.alex.id()] = 100; // later single commands ran during the wait
        UPDRAFT_COMPARE(p.code(waiting), std::string("accepted"));
        UPDRAFT_COMPARE(p.code(later), std::string("command serial already seen"));
        UPDRAFT_COMPARE(p.code(Operators::sign(single, p.sam)), std::string("accepted")); // Sam's are Sam's own
        p.ctx.serials.clear();
        p.ctx.serialsOfTwo[p.alex.id()] = 5;
        UPDRAFT_COMPARE(p.code(waiting), std::string("command serial already seen"));
        UPDRAFT_COMPARE(p.code(Operators::envelope(both, { &p.alex, &p.lee })),
                        std::string("command serial already seen")); // another pair, same command
        UPDRAFT_COMPARE(p.code(later), std::string("accepted"));
        // one key cannot use up the serials
        Command far = Operators::script(std::int64_t(1) << 53, kMe);
        far.action = CommandAction::CheckNow;
        UPDRAFT_COMPARE(p.code(Operators::sign(far, p.kim)), std::string("serial-ahead"));
    }

    void expiryAndTargetStillHold()
    {
        People p;
        const std::string both = Operators::envelope(Operators::script(5, kMe), { &p.alex, &p.sam });
        p.ctx.now += std::chrono::hours(2);
        UPDRAFT_COMPARE(p.code(both), std::string("command expired"));
        p.ctx.now = base::Time::now();
        p.ctx.machineId = "ffffffffffffffff";
        const auto v = p.verify(both);
        REQUIRE((v.notForThisMachine && !v.command && v.code.empty()));
        REQUIRE(p.verify(Operators::envelope(Operators::script(5, kMe), { &p.alex }))
                    .notForThisMachine); // someone else's refusal is not ours to report
    }

    // ---- the second person ------------------------------------------------------------------------------------------

    void theReviewShowsWhatIsApproved()
    {
        const People p;
        Command c = Operators::script(5, kMe, "rm -rf /tmp/x\necho \u202edone\n");
        c.script.args = { "--force" };

        c.script.checks =
        {
            {
                "gone",
                ScriptCheck::Kind::Program,
                "/bin/test",
                { "!", "-e", "/tmp/x" }
            }
        };

        c.hostGroups = { "lab" };
        std::string why;
        const auto r = CommandReview::open(Operators::envelope(c, { &p.alex }), p.trust, base::Time::now(), &why);
        REQUIRE_MESSAGE(r, why);
        REQUIRE((r->first() == CommandReview::First::Verified));
        UPDRAFT_COMPARE(r->firstText(), std::string("Alex from IT"));
        std::map<std::string, std::string> facts;

        for (const auto& f : r->facts())
        {
            facts[f.name] = f.value;
        }

        UPDRAFT_COMPARE(facts["Action"], std::string("run-script"));
        UPDRAFT_COMPARE(facts["Targets"], "Group lab; Machine " + kMe);
        UPDRAFT_COMPARE(facts["Valid until"], base::Time::toIso(c.expires));
        UPDRAFT_COMPARE(facts["script.args[0]"], std::string("--force"));
        UPDRAFT_COMPARE(facts["script.checks[0].value"], std::string("/bin/test"));
        UPDRAFT_COMPARE(facts["script.checks[0].args[2]"], std::string("/tmp/x"));
        UPDRAFT_COMPARE(r->texts().size(), std::size_t(1));
        UPDRAFT_COMPARE(r->texts()[0].value, std::string("rm -rf /tmp/x\necho <U+202E>done\n"));
        UPDRAFT_COMPARE(r->problem(base::Time::now()), std::string());
    }

    void approvingApprovesTheSameBytes()
    {
        const People p;
        const auto now = base::Time::now();
        const std::string first = Operators::envelope(Operators::script(5, kMe), { &p.alex });
        const auto r = CommandReview::open(first, p.trust, now, nullptr);
        const auto ok = r->approve(p.sam.pair.secretKey, now);
        REQUIRE_MESSAGE(!ok.body.empty(), ok.error);
        const Json body = *Json::parse(ok.body);
        CommandEnvelope e = *CommandEnvelope::parse(first);
        e.signatures.push_back({ body["key"].asString(), *base::Crypto::fromBase64(body["signature"].asString(), 64) });
        UPDRAFT_COMPARE(p.code(e.dump()), std::string("accepted"));
        REQUIRE(has(r->approve(p.alex.pair.secretKey, now).error, "approved it first"));
        REQUIRE(has(r->approve(p.kim.pair.secretKey, now).error, "Kim may not approve run-script"));
        REQUIRE(has(r->approve(p.stranger.pair.secretKey, now).error, "no account"));
        REQUIRE(has(r->approve("short", now).error, "Couldn't approve"));
        REQUIRE(has(r->approve(p.sam.pair.secretKey, now + std::chrono::hours(2)).error, "expired"));
    }

    void whatCannotBeCheckedCannotBeApproved()
    {
        const People p;
        const auto now = base::Time::now();
        const Command c = Operators::script(5, kMe);
        const auto problem = [&](const std::string& env)
        {
            const auto r = CommandReview::open(env, p.trust, now, nullptr);
            return r ? r->problem(now) : "unreadable";
        };

        const auto unknown = CommandReview::open(Operators::envelope(c, { &p.stranger }), p.trust, now, nullptr);
        REQUIRE(unknown->firstText().starts_with("unknown key " + p.stranger.fingerprint().substr(0, 16)));
        REQUIRE(has(unknown->problem(now), "Nobody in the trust file"));
        REQUIRE(unknown->approve(p.sam.pair.secretKey, now).body.empty());
        CommandEnvelope forged = *CommandEnvelope::parse(Operators::envelope(c, { &p.stranger }));
        forged.signatures[0].key = p.alex.fingerprint();
        REQUIRE(has(problem(forged.dump()), "not genuine"));
        REQUIRE(has(problem(Operators::envelope(c, { &p.kim })), "may not approve"));
        // a field the codec reads past must not slip by the second person
        Command two = c;
        two.needsTwo = true;
        two.account = p.alex.id();
        const std::string hidden = Json::parse(CommandCodec::encode(two))->set("note", "x").dump();
        REQUIRE(has(problem(Operators::envelopeOf(hidden, { &p.alex })), "cannot show"));
        UPDRAFT_COMPARE(problem(Operators::sign(c, p.alex)), std::string("unreadable"));
        UPDRAFT_COMPARE(problem(Operators::envelopeOf(CommandCodec::encode(
                                                          [&]
                                                          {
                                                              Command one = c;
                                                              one.account = p.alex.id();
                                                              return one;
                                                          }()),
                                                      { &p.alex })),
                        std::string("unreadable"));
    }

    void approvingTheNewerOfTwoIsPointedOut()
    {
        const People p;
        Json list = Json::Array{};
        Command other = Operators::script(6, "ffffffffffffffff"), group = Operators::script(8, kMe);
        group.machines.clear();
        group.hostGroups = { "lab" };

        for (const Command& c : { group, Operators::script(5, kMe), other, Operators::script(7, kMe) })
        {
            list.push(Json().set("envelope", *Json::parse(Operators::envelope(c, { &p.alex }))));
        }

        list.push(Json().set("envelope", "junk"));
        int unreadable = 0;
        const auto all =
            CommandReview::openAll(Json().set("pending", std::move(list)), p.trust, base::Time::now(), &unreadable);
        UPDRAFT_COMPARE(all.size(), std::size_t(4));
        UPDRAFT_COMPARE(unreadable, 1);
        UPDRAFT_COMPARE(all[0].command().id, std::string("cmd-5")); // oldest first
        REQUIRE(all[0].overtakes(all).empty());
        REQUIRE(all[1].overtakes(all).empty()); // another machine
        REQUIRE((all[2].overtakes(all) == std::vector<std::string>{ "cmd-5" }));
        REQUIRE((all[3].overtakes(all) == std::vector<std::string>{ "cmd-5", "cmd-6", "cmd-7" }));
    }

    void theBuilderMakesCommandsForTwo()
    {
        CommandTarget everyone;
        everyone.all = true;
        auto b = CommandBuilder::byTwoPeople(
            CommandBuilder::build(CommandAction::CheckNow, "", "", everyone, false, base::Time::now(), 0));
        REQUIRE_MESSAGE(b.command, b.error);
        b.command->account = "alex";
        REQUIRE(b.command->needsTwo);
        REQUIRE(has(CommandCodec::encode(*b.command), "\"v\":2"));
        REQUIRE(CommandCodec::decode(CommandCodec::encode(*b.command))->needsTwo);
        REQUIRE(!CommandBuilder::byTwoPeople(
                     CommandBuilder::build(CommandAction::Install, "", "", everyone, false, base::Time::now(), 0))
                     .command);
    }

    // More than the usual time needs a right of its own, and it is the machine that looks: whatever console or server sent it.
    void unusuallyLongNeedsItsOwnRight()
    {
        const Operator usual{ "Usual", { "terminal", "desktop", "manage", "local-account" } },
            admin{ "Admin", usual.actions };
        test::TestFleet f = Operators::fleet({ &usual, &admin });
        f.account(admin.id()).may.push_back(Right::kUnlimitedTime);
        UPDRAFT_COMPARE(f.file.problem(), std::string());
        const Trust trust = f.trust();

        const CommandContext ctx
        {
            kMe,
            {},
            base::Time::now(),
            {},
            {}
        };

        std::int64_t serial = 20;
        const auto code = [&](Command c, const Operator& by)
        {
            const auto v = CommandVerifier::verify(Operators::sign(std::move(c), by), trust, ctx);
            return v.command ? std::string("accepted") : v.code;
        };

        const auto account = [&](std::optional<int> minutes)
        {
            Command c = Operators::script(++serial, kMe);
            c.script = {};
            c.action = CommandAction::LocalAccount;
            c.localAccount = { AccountChange::Op::Admin, "anna", minutes };
            return c;
        };

        UPDRAFT_COMPARE(code(account(AccountChange::kUsualMinutes), usual), std::string("accepted"));

        for (const int m : { 0, AccountChange::kUsualMinutes + 1, 60 * 24 * 60 })
        {
            UPDRAFT_COMPARE(code(account(m), usual), std::string("not-allowed"));
            UPDRAFT_COMPARE(code(account(m), admin), std::string("accepted"));
        }

        REQUIRE(!Rights::approvalProblem(trust, CommandAction::LocalAccount, usual.fingerprint(), false, true).empty());
        REQUIRE(Rights::approvalProblem(trust, CommandAction::LocalAccount, admin.fingerprint(), false, true).empty());
    }
};

UPDRAFT_CASE(TstApprovers, everyActionHasARight)
UPDRAFT_CASE(TstApprovers, aRightIsForOneAction)
UPDRAFT_CASE(TstApprovers, aModeIsAStartingPointForRights)
UPDRAFT_CASE(TstApprovers, oneAccountIsNeverTwoPeople)
UPDRAFT_CASE(TstApprovers, kindAndScopeCount)
UPDRAFT_CASE(TstApprovers, automationApprovesAloneAndLittle)
UPDRAFT_CASE(TstApprovers, automationIsNotAPerson)
UPDRAFT_CASE(TstApprovers, labelsMustBeWhatTheyLookLike)
UPDRAFT_CASE(TstApprovers, approversAreDescribedInWords)
UPDRAFT_CASE(TstApprovers, whoApprovedIsPartOfTheResult)
UPDRAFT_CASE(TstApprovers, everyTamperedEnvelopeIsRefused)
UPDRAFT_CASE(TstApprovers, anEnvelopeHasOneForm)
UPDRAFT_CASE(TstApprovers, serialsAreCountedApart)
UPDRAFT_CASE(TstApprovers, expiryAndTargetStillHold)
UPDRAFT_CASE(TstApprovers, theReviewShowsWhatIsApproved)
UPDRAFT_CASE(TstApprovers, approvingApprovesTheSameBytes)
UPDRAFT_CASE(TstApprovers, whatCannotBeCheckedCannotBeApproved)
UPDRAFT_CASE(TstApprovers, approvingTheNewerOfTwoIsPointedOut)
UPDRAFT_CASE(TstApprovers, theBuilderMakesCommandsForTwo)
UPDRAFT_CASE(TstApprovers, unusuallyLongNeedsItsOwnRight)
