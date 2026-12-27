// Who signed a command, and commands two people sign: rights, the envelope, every way of tampering with it, and what
// the second person is shown.
#include "People.h"
#include "support/Operator.h"
#include "support/Operators.h"
#include "support/Test.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/ApprovalMode.h"
#include "updraft/fleet/ApprovedBy.h"
#include "updraft/fleet/Approver.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/CommandReview.h"
#include "updraft/fleet/CommandTarget.h"
#include "updraft/fleet/Rights.h"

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

bool has(const std::string& text, const std::string& part)
{
    return base::Text::contains(text, part);
}

}

class TstApprovers
{
public:
    // An action that is missing here could not be signed by anybody: whoever adds one has to say who may.
    void everyActionHasARight()
    {
        for (int i = 0; i < 64; ++i)
        {
            const auto commandAction = CommandAction(i);
            const std::string name = CommandCodec::actionName(commandAction);

            if (name.empty())
            {
                continue;
            }

            const Rights::Entry* entry = Rights::find(commandAction);
            CHECK_MESSAGE(entry, name);
            UPDRAFT_COMPARE(Rights::of(commandAction), "command:" + name);

            // what a stolen server must never be able to do
            for (const char* own :
                 { "run-script", "terminal", "desktop", "macro", "collect", "fetch", "vm", "netboot" })
            {
                if (name == own)
                {
                    REQUIRE((entry->person && !entry->service));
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
                    REQUIRE(!entry->automation);
                }
            }

            UPDRAFT_COMPARE(entry->automation,
                            Right::automatic(Rights::of(commandAction))); // what a trust file may say, and what counts
        }

        REQUIRE(Rights::table().size() >= 17);
    }

    // How much needs a person: what changes, and that going back and forth leaves nothing behind.
    void aModeIsAStartingPointForRights()
    {
        using fleet::ApprovalMode;
        test::TestFleet testFleet;
        testFleet.person("alex", { "command:desktop", "command:run-script", "command:terminal", "release" });
        testFleet.service("berlin", { "policy", "settings", "software" });
        testFleet.service("builds", { "release" });
        testFleet.automation("bot", { "command:check-now" }, { "0011223344556677" });
        const auto to = [&](ApprovalMode::Kind k)
        {
            const auto result = ApprovalMode::change(k, testFleet.file);

            for (const auto& [id, may] : result.may)
            {
                testFleet.account(id).may = may;
            }

            testFleet.file.twoPersonActions = result.needsTwo;
            UPDRAFT_COMPARE(testFleet.file.problem(), std::string()); // one that agents would take
            const auto again = ApprovalMode::change(k, testFleet.file);
            REQUIRE((again.may.empty() && again.needsTwo == testFleet.file.twoPersonActions));
        };

        to(ApprovalMode::Kind::Central);
        REQUIRE((testFleet.account("alex").allows("command:terminal") && testFleet.file.twoPersonActions.empty()));
        to(ApprovalMode::Kind::TwoPeople);
        REQUIRE((testFleet.file.needsTwo("run-script") && testFleet.file.needsTwo("macro") &&
                 !testFleet.file.needsTwo("install")));
        REQUIRE((!testFleet.account("alex").allows("command:terminal") &&
                 !testFleet.account("alex").allows("command:desktop") && testFleet.account("alex").allows("release")));
        to(ApprovalMode::Kind::People);
        REQUIRE((testFleet.account("berlin").may.empty() && testFleet.account("builds").allows("release") &&
                 testFleet.file.twoPersonActions.empty()));
        to(ApprovalMode::Kind::Central);
        UPDRAFT_COMPARE(testFleet.account("berlin").may,
                        (std::vector<std::string>{ "policy", "settings", "software" }));
        REQUIRE(
            !testFleet.account("alex").allows("command:terminal")); // what was taken away is not given back by itself

        for (const auto k : { ApprovalMode::Kind::Central, ApprovalMode::Kind::TwoPeople, ApprovalMode::Kind::People })
        {
            REQUIRE(ApprovalMode::parse(ApprovalMode::name(k)) == k);
        }

        REQUIRE(!ApprovalMode::parse("everybody"));
    }

    void aRightIsForOneAction()
    {
        const People people;
        const auto may = [&](const Operator& o, CommandAction a)
        {
            return Rights::may(*people.trust.file()->find(o.id()), a);
        };

        REQUIRE((may(people.alex, CommandAction::Job) && !may(people.sam, CommandAction::Job)));
        REQUIRE((Rights::needsTwo(people.trust, CommandAction::RunScript) &&
                 !Rights::needsTwo(people.trust, CommandAction::Install)));
        const auto problem = [&](const Operator& o, CommandAction a, bool needsTwo)
        {
            return Rights::approvalProblem(people.trust, a, o.fingerprint(), needsTwo);
        };

        UPDRAFT_COMPARE(problem(people.alex, CommandAction::Install, false), std::string());
        UPDRAFT_COMPARE(problem(people.alex, CommandAction::RunScript, true), std::string());
        REQUIRE(has(problem(people.alex, CommandAction::RunScript, false), "needs two approvals"));
        REQUIRE(has(problem(people.sam, CommandAction::Job, false), "Sam may not approve job"));
        REQUIRE(has(problem(people.alex, CommandAction::Job, true), "Nobody else"));
        REQUIRE(has(problem(people.stranger, CommandAction::Install, false), "no account"));
        REQUIRE(has(Rights::approvalProblem(Trust(), CommandAction::Install, people.alex.fingerprint(), false),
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
        const Approver alex{ "alex", "Alex from IT", fp };
        const Approver sam{ "sam", "", fp };
        const Approver bare{ "", "", "0123456789abcdef" + std::string(48, 'f') };
        UPDRAFT_COMPARE((ApprovedBy{ { alex } }.describe()), std::string("Alex from IT"));
        UPDRAFT_COMPARE((ApprovedBy{ { alex, sam } }.describe()), std::string("Alex from IT and sam"));
        UPDRAFT_COMPARE((ApprovedBy{ { alex, sam, bare } }.describe()),
                        std::string("Alex from IT, sam and unknown key 0123456789abcdef"));
        UPDRAFT_COMPARE(ApprovedBy{}.describe(), std::string("an unknown approver"));
    }

    void whoApprovedIsPartOfTheResult()
    {
        const People people;
        const auto two =
            people.verify(Operators::envelope(Operators::script(5, People::kMe), { &people.sam, &people.alex }));
        REQUIRE_MESSAGE(two.command, two.error);
        UPDRAFT_COMPARE(two.approvedBy.describe(),
                        std::string("Alex from IT and Sam")); // the trust file's order, not the envelope's
        UPDRAFT_COMPARE(two.approvedBy.approvers[0].fingerprint, people.alex.fingerprint());

        Command one = Operators::script(6, People::kMe);
        one.action = CommandAction::CheckNow;
        const auto single = people.verify(Operators::sign(one, people.kim));
        REQUIRE_MESSAGE(single.command, single.error);
        UPDRAFT_COMPARE(single.approvedBy.describe(), std::string("Kim"));
        UPDRAFT_COMPARE(single.command->account, people.kim.id());
    }

    void everyTamperedEnvelopeIsRefused()
    {
        const People people;
        Command command = Operators::script(5, People::kMe);
        command.account = people.alex.id();
        const std::string good = Operators::envelope(command, { &people.alex, &people.sam });
        UPDRAFT_COMPARE(people.code(good), std::string("accepted"));
        UPDRAFT_COMPARE(people.code(Operators::envelope(command, { &people.sam, &people.alex })),
                        std::string("accepted")); // order means nothing
        const auto edit = [&](const std::function<void(CommandEnvelope&)>& change)
        {
            CommandEnvelope envelope = *CommandEnvelope::parse(good);
            change(envelope);
            return people.code(envelope.dump());
        };

        // stripped to one signature, hers or his
        const auto field = [](CommandEnvelope& e)
        {
            e.signatures.pop_back();
        };

        UPDRAFT_COMPARE(edit(field), std::string("cosign-missing"));
        UPDRAFT_COMPARE(people.code(Operators::stripped(good, 0)), std::string("cosign-missing"));
        UPDRAFT_COMPARE(people.code(Operators::stripped(good, 1)),
                        std::string("bad-signature")); // it is Alex's command, and Alex's signature is gone
        // one key twice: the same signature copied, under its own or the other's name
        const auto copyFirstSignature = [](CommandEnvelope& e)
        {
            e.signatures[1] = e.signatures[0];
        };

        UPDRAFT_COMPARE(edit(copyFirstSignature), std::string("malformed command envelope"));
        const auto copySignatureBytes = [](CommandEnvelope& e)
        {
            e.signatures[1].signature = e.signatures[0].signature;
        };

        UPDRAFT_COMPARE(edit(copySignatureBytes), std::string("cosign-missing"));
        // swapped: each signature under the other's name
        const auto swapSignatureBytes = [](CommandEnvelope& e)
        {
            std::swap(e.signatures[0].signature, e.signatures[1].signature);
        };

        UPDRAFT_COMPARE(edit(swapSignatureBytes), std::string("bad-signature"));
        // keys that are not in the list, or may not sign this
        UPDRAFT_COMPARE(people.code(Operators::envelope(command, { &people.alex, &people.stranger })),
                        std::string("cosign-missing"));
        UPDRAFT_COMPARE(people.code(Operators::envelope(command, { &people.stranger })), std::string("unknown-key"));
        UPDRAFT_COMPARE(people.code(Operators::envelope(command, { &people.alex, &people.kim })),
                        std::string("not-allowed"));
        UPDRAFT_COMPARE(
            people.code(Operators::envelope(Operators::script(5, People::kMe), { &people.kim, &people.sam })),
            std::string("not-allowed"));
        UPDRAFT_COMPARE(people.code(Operators::envelope(command, { &people.sam, &people.lee })),
                        std::string("bad-signature")); // in the name of somebody who did not sign
        // junk beside two good signatures changes nothing
        UPDRAFT_COMPARE(
            people.code(Operators::envelope(command, { &people.stranger, &people.alex, &people.kim, &people.sam })),
            std::string("accepted"));
        // a changed payload: both signatures fail, and nothing in it is believed
        const auto changed = [&]
        {
            CommandEnvelope envelope = *CommandEnvelope::parse(good);
            envelope.payload.replace(envelope.payload.find("echo hi"), 7, "echo no");
            return people.verify(envelope.dump());
        }();
        UPDRAFT_COMPARE(changed.code, std::string("bad-signature"));
        UPDRAFT_COMPARE(changed.refusedId, std::string());
        // the second person signed something else
        CommandEnvelope other = *CommandEnvelope::parse(good);
        other.signatures[1] = CommandEnvelope::parse(
                                  Operators::envelope(Operators::script(5, People::kMe, "echo bye\n"), { &people.sam }))
                                  ->signatures[0];
        UPDRAFT_COMPARE(people.code(other.dump()), std::string("cosign-missing"));
        // two signatures put around a command made for one
        UPDRAFT_COMPARE(
            people.code(Operators::envelopeOf(CommandCodec::encode(command), { &people.alex, &people.sam })),
            std::string("cosign-missing"));
        UPDRAFT_COMPARE(people.code(Operators::sign(command, people.alex)), std::string("cosign-missing"));
    }

    // Two keys of one account are one person.
    void oneAccountIsNeverTwoPeople()
    {
        const People people;
        test::TestFleet fleet = Operators::fleet({ &people.alex, &people.sam }, { "run-script" });
        Operator second("", {});
        fleet.certify(people.alex.id(), 90 * test::TestFleet::kDay, second.pair);
        const Trust trust = fleet.trust();
        Command command = Operators::script(5, People::kMe);
        command.account = people.alex.id();
        const auto code = [&](const std::vector<const Operator*>& by)
        {
            const auto verified = CommandVerifier::verify(Operators::envelope(command, by), trust, people.ctx);
            return verified.command ? "accepted" : verified.code;
        };

        UPDRAFT_COMPARE(code({ &people.alex, &second }), std::string("cosign-missing"));
        UPDRAFT_COMPARE(code({ &second, &people.sam }), std::string("accepted"));
        UPDRAFT_COMPARE(code({ &people.alex, &people.sam }), std::string("accepted"));
        REQUIRE(CommandSigner::sign(
                    [&]
                    {
                        Command two = command;
                        two.needsTwo = true;
                        return two;
                    }(),
                    people.alex.pair.secretKey)
                    .empty());
        REQUIRE(
            !CommandVerifier::verify(Operators::envelope(command, { &people.alex, &people.sam }), Trust(), people.ctx)
                 .command); // without a trust file: nobody
    }

    // A service account is not a person, whatever the file's rights look like, and one that covers other machines signs
    // nothing here.
    void kindAndScopeCount()
    {
        const People people;
        test::TestFleet fleet = Operators::fleet({ &people.alex, &people.sam });
        fleet.account(people.sam.id()).allMachines = false;
        fleet.account(people.sam.id()).machines = { "ffffffffffffffff" };
        Command command = Operators::script(5, People::kMe);
        UPDRAFT_COMPARE(CommandVerifier::verify(Operators::sign(command, people.sam), fleet.trust(), people.ctx).code,
                        std::string("not-allowed"));
        REQUIRE(CommandVerifier::verify(Operators::sign(command, people.alex), fleet.trust(), people.ctx).command);
        Account server = *people.trust.file()->find(people.alex.id());
        server.kind = Account::Kind::Service;
        REQUIRE(!Rights::may(server, CommandAction::RunScript));
    }

    // Commands without a person: only their own, only alone, only here when the machine's owner said so.
    void automationApprovesAloneAndLittle()
    {
        People people;
        test::TestFleet fleet = Operators::fleet({ &people.alex, &people.sam });
        const std::string bot = fleet.automation("bot", { "command:run-script", "command:install" }, { People::kMe });
        const auto verify = [&](Command c, const char* account = "bot")
        {
            c.account = account;
            return CommandVerifier::verify(CommandSigner::sign(c, bot), fleet.trust(), people.ctx);
        };

        const Command script = Operators::script(5, People::kMe);
        UPDRAFT_COMPARE(verify(script).code, std::string("automation-off"));
        REQUIRE((verify(script).spent && !verify(script).command));
        REQUIRE(CommandVerifier::verify(Operators::sign(script, people.alex), fleet.trust(), people.ctx)
                    .command); // people are not asked about it
        people.ctx.automation = true;
        const auto good = verify(script);
        REQUIRE_MESSAGE(good.command, good.error);
        UPDRAFT_COMPARE(good.approvedBy.approvers.size(), std::size_t(1));

        Command command = script;
        command.schedule = TaskSchedule{};
        const auto& found = *fleet.file.find("bot");
        REQUIRE((!Rights::may(found, command) && Rights::may(found, script))); // nothing that goes on running
        command = script;
        command.needsTwo = true;
        REQUIRE(!Rights::may(found, command));
        command = script;
        command.action = CommandAction::Restart;
        command.script = {};
        UPDRAFT_COMPARE(verify(command).code, std::string("not-allowed")); // no right of its own
        REQUIRE(!verify(command).spent);
        fleet.account("bot").machines = { "ffffffffffffffff" };
        UPDRAFT_COMPARE(verify(script).code, std::string("not-allowed"));
        REQUIRE(verify(script).error.find("for this machine") != std::string::npos);
    }

    // It is nobody's second signature, neither asked for nor added by whoever holds the server.
    void automationIsNotAPerson()
    {
        People people;
        people.ctx.automation = true;

        Operator bot
        {
            "",
            { "run-script" }
        };

        test::TestFleet fleet = Operators::fleet({ &people.alex }, { "run-script" });
        Account account;
        account.id = bot.id();
        account.kind = Account::Kind::Automation;
        account.may = bot.rights();
        account.allMachines = false;
        account.machines = { People::kMe };
        fleet.file.accounts.push_back(account);
        fleet.certify(account.id, Account::lasts(account.kind), bot.pair);
        UPDRAFT_COMPARE(fleet.file.problem(), std::string());
        const Command command = Operators::script(5, People::kMe);
        const std::string two = Operators::envelope(command, { &people.alex, &bot });
        UPDRAFT_COMPARE(CommandVerifier::verify(two, fleet.trust(), people.ctx).code, std::string("cosign-missing"));
        UPDRAFT_COMPARE(
            CommandVerifier::verify(Operators::envelope(command, { &bot, &people.alex }), fleet.trust(), people.ctx)
                .command.has_value(),
            false);
        Command alone = command;
        alone.account = bot.id();
        UPDRAFT_COMPARE(
            CommandVerifier::verify(CommandSigner::sign(alone, bot.pair.secretKey), fleet.trust(), people.ctx).code,
            std::string("cosign-missing"));

        fleet.file.twoPersonActions.clear();
        Command mine = command;
        mine.account = people.alex.id();
        const auto verified = CommandVerifier::verify(
            Operators::envelopeOf(CommandCodec::encode(mine), { &people.alex, &bot }), fleet.trust(), people.ctx);
        REQUIRE_MESSAGE(verified.command, verified.error);
        UPDRAFT_COMPARE(verified.approvedBy.approvers.size(),
                        std::size_t(1)); // whoever is named here can read the answer
        UPDRAFT_COMPARE(verified.approvedBy.approvers[0].fingerprint, people.alex.fingerprint());
        REQUIRE(has(Rights::approvalProblem(fleet.trust(), CommandAction::RunScript, bot.fingerprint(), true),
                    "approves alone"));
        REQUIRE(!Rights::approvalProblem(fleet.trust(), CommandAction::RunScript, people.alex.fingerprint(), true)
                     .empty()); // there is no other person
        UPDRAFT_COMPARE(Rights::possible(Account::Kind::Automation).size(), std::size_t(7));
    }

    void anEnvelopeHasOneForm()
    {
        const People people;
        const Json good =
            *Json::parse(Operators::envelope(Operators::script(5, People::kMe), { &people.alex, &people.sam }));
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
        People people;
        Command both = Operators::script(5, People::kMe);
        Command single = Operators::script(9, People::kMe);
        both.account = people.alex.id();
        const std::string waiting = Operators::envelope(both, { &people.alex, &people.sam });
        single.action = CommandAction::Install;
        single.product = "acme";
        single.version = "1.0.0";
        const std::string later = Operators::sign(single, people.alex);
        people.ctx.serials[people.alex.id()] = 100; // later single commands ran during the wait
        UPDRAFT_COMPARE(people.code(waiting), std::string("accepted"));
        UPDRAFT_COMPARE(people.code(later), std::string("command serial already seen"));
        UPDRAFT_COMPARE(people.code(Operators::sign(single, people.sam)),
                        std::string("accepted")); // Sam's are Sam's own
        people.ctx.serials.clear();
        people.ctx.serialsOfTwo[people.alex.id()] = 5;
        UPDRAFT_COMPARE(people.code(waiting), std::string("command serial already seen"));
        UPDRAFT_COMPARE(people.code(Operators::envelope(both, { &people.alex, &people.lee })),
                        std::string("command serial already seen")); // another pair, same command
        UPDRAFT_COMPARE(people.code(later), std::string("accepted"));
        // one key cannot use up the serials
        Command far = Operators::script(std::int64_t(1) << 53, People::kMe);
        far.action = CommandAction::CheckNow;
        UPDRAFT_COMPARE(people.code(Operators::sign(far, people.kim)), std::string("serial-ahead"));
    }

    void expiryAndTargetStillHold()
    {
        People people;
        const std::string both = Operators::envelope(Operators::script(5, People::kMe), { &people.alex, &people.sam });
        people.ctx.now += std::chrono::hours(2);
        UPDRAFT_COMPARE(people.code(both), std::string("command expired"));
        people.ctx.now = base::Time::now();
        people.ctx.machineId = "ffffffffffffffff";
        const auto verified = people.verify(both);
        REQUIRE((verified.notForThisMachine && !verified.command && verified.code.empty()));
        REQUIRE(people.verify(Operators::envelope(Operators::script(5, People::kMe), { &people.alex }))
                    .notForThisMachine); // someone else's refusal is not ours to report
    }

    void theReviewShowsWhatIsApproved()
    {
        const People people;
        Command command = Operators::script(5, People::kMe, "rm -rf /tmp/x\necho \u202edone\n");
        command.script.args = { "--force" };

        command.script.checks =
        {
            {
                "gone",
                ScriptCheck::Kind::Program,
                "/bin/test",
                { "!", "-e", "/tmp/x" }
            }
        };

        command.hostGroups = { "lab" };
        std::string why;
        const auto review =
            CommandReview::open(Operators::envelope(command, { &people.alex }), people.trust, base::Time::now(), &why);
        REQUIRE_MESSAGE(review, why);
        REQUIRE((review->first() == CommandReview::First::Verified));
        UPDRAFT_COMPARE(review->firstText(), std::string("Alex from IT"));
        std::map<std::string, std::string> facts;

        for (const auto& f : review->facts())
        {
            facts[f.name] = f.value;
        }

        UPDRAFT_COMPARE(facts["Action"], std::string("run-script"));
        UPDRAFT_COMPARE(facts["Targets"], "Group lab; Machine " + People::kMe);
        UPDRAFT_COMPARE(facts["Valid until"], base::Time::toIso(command.expires));
        UPDRAFT_COMPARE(facts["script.args[0]"], std::string("--force"));
        UPDRAFT_COMPARE(facts["script.checks[0].value"], std::string("/bin/test"));
        UPDRAFT_COMPARE(facts["script.checks[0].args[2]"], std::string("/tmp/x"));
        UPDRAFT_COMPARE(review->texts().size(), std::size_t(1));
        UPDRAFT_COMPARE(review->texts()[0].value, std::string("rm -rf /tmp/x\necho <U+202E>done\n"));
        UPDRAFT_COMPARE(review->problem(base::Time::now()), std::string());
    }

    void approvingApprovesTheSameBytes()
    {
        const People people;
        const auto now = base::Time::now();
        const std::string first = Operators::envelope(Operators::script(5, People::kMe), { &people.alex });
        const auto review = CommandReview::open(first, people.trust, now, nullptr);
        const auto ok = review->approve(people.sam.pair.secretKey, now);
        REQUIRE_MESSAGE(!ok.body.empty(), ok.error);
        const Json body = *Json::parse(ok.body);
        CommandEnvelope envelope = *CommandEnvelope::parse(first);
        envelope.signatures.push_back(
            { body["key"].asString(), *base::Crypto::fromBase64(body["signature"].asString(), 64) });
        UPDRAFT_COMPARE(people.code(envelope.dump()), std::string("accepted"));
        REQUIRE(has(review->approve(people.alex.pair.secretKey, now).error, "approved it first"));
        REQUIRE(has(review->approve(people.kim.pair.secretKey, now).error, "Kim may not approve run-script"));
        REQUIRE(has(review->approve(people.stranger.pair.secretKey, now).error, "no account"));
        REQUIRE(has(review->approve("short", now).error, "Couldn't approve"));
        REQUIRE(has(review->approve(people.sam.pair.secretKey, now + std::chrono::hours(2)).error, "expired"));
    }

    void whatCannotBeCheckedCannotBeApproved()
    {
        const People people;
        const auto now = base::Time::now();
        const Command command = Operators::script(5, People::kMe);
        const auto problem = [&](const std::string& env)
        {
            const auto review = CommandReview::open(env, people.trust, now, nullptr);
            return review ? review->problem(now) : "unreadable";
        };

        const auto unknown =
            CommandReview::open(Operators::envelope(command, { &people.stranger }), people.trust, now, nullptr);
        REQUIRE(unknown->firstText().starts_with("unknown key " + people.stranger.fingerprint().substr(0, 16)));
        REQUIRE(has(unknown->problem(now), "Nobody in the trust file"));
        REQUIRE(unknown->approve(people.sam.pair.secretKey, now).body.empty());
        CommandEnvelope forged = *CommandEnvelope::parse(Operators::envelope(command, { &people.stranger }));
        forged.signatures[0].key = people.alex.fingerprint();
        REQUIRE(has(problem(forged.dump()), "not genuine"));
        REQUIRE(has(problem(Operators::envelope(command, { &people.kim })), "may not approve"));
        // a field the codec reads past must not slip by the second person
        Command two = command;
        two.needsTwo = true;
        two.account = people.alex.id();
        const std::string hidden = Json::parse(CommandCodec::encode(two))->set("note", "x").dump();
        REQUIRE(has(problem(Operators::envelopeOf(hidden, { &people.alex })), "cannot show"));
        UPDRAFT_COMPARE(problem(Operators::sign(command, people.alex)), std::string("unreadable"));
        UPDRAFT_COMPARE(problem(Operators::envelopeOf(CommandCodec::encode(
                                                          [&]
                                                          {
                                                              Command one = command;
                                                              one.account = people.alex.id();
                                                              return one;
                                                          }()),
                                                      { &people.alex })),
                        std::string("unreadable"));
    }

    void approvingTheNewerOfTwoIsPointedOut()
    {
        const People people;
        Json list = Json::Array{};
        Command other = Operators::script(6, "ffffffffffffffff");
        Command group = Operators::script(8, People::kMe);
        group.machines.clear();
        group.hostGroups = { "lab" };

        for (const Command& c : { group, Operators::script(5, People::kMe), other, Operators::script(7, People::kMe) })
        {
            list.push(Json().set("envelope", *Json::parse(Operators::envelope(c, { &people.alex }))));
        }

        list.push(Json().set("envelope", "junk"));
        int unreadable = 0;
        const auto all = CommandReview::openAll(Json().set("pending", std::move(list)), people.trust, base::Time::now(),
                                                &unreadable);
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
        auto found = CommandBuilder::byTwoPeople(
            CommandBuilder::build(CommandAction::CheckNow, "", "", everyone, false, base::Time::now(), 0));
        REQUIRE_MESSAGE(found.command, found.error);
        found.command->account = "alex";
        REQUIRE(found.command->needsTwo);
        REQUIRE(has(CommandCodec::encode(*found.command), "\"v\":2"));
        REQUIRE(CommandCodec::decode(CommandCodec::encode(*found.command))->needsTwo);
        REQUIRE(!CommandBuilder::byTwoPeople(
                     CommandBuilder::build(CommandAction::Install, "", "", everyone, false, base::Time::now(), 0))
                     .command);
    }

    // More than the usual time needs a right of its own, and it is the machine that looks: whatever console or server
    // sent it.
    void unusuallyLongNeedsItsOwnRight()
    {
        const Operator usual
        {
            "Usual",
            { "terminal", "desktop", "manage", "local-account" }
        };

        const Operator admin
        {
            "Admin",
            usual.actions
        };

        test::TestFleet fleet = Operators::fleet({ &usual, &admin });
        fleet.account(admin.id()).may.push_back(Right::kUnlimitedTime);
        UPDRAFT_COMPARE(fleet.file.problem(), std::string());
        const Trust trust = fleet.trust();

        const CommandContext ctx
        {
            People::kMe,
            {},
            base::Time::now(),
            {},
            {}
        };

        std::int64_t serial = 20;
        const auto code = [&](Command c, const Operator& by)
        {
            const auto verified = CommandVerifier::verify(Operators::sign(std::move(c), by), trust, ctx);
            return verified.command ? std::string("accepted") : verified.code;
        };

        const auto account = [&](std::optional<int> minutes)
        {
            Command command = Operators::script(++serial, People::kMe);
            command.script = {};
            command.action = CommandAction::LocalAccount;
            command.localAccount = { AccountChange::Op::Admin, "anna", minutes };
            return command;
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
