#include "support/Date.h"
#include "support/DateTime.h"
#include "support/JsonMap.h"
#include "support/JsonOps.h"
#include "support/Operator.h"
#include "support/Operators.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TextOps.h"
#include "support/Time.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Sha256.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/BootPlaceholders.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/CommandContext.h"
#include "updraft/fleet/CommandTarget.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/fleet/GuestTools.h"
#include "updraft/fleet/Presence.h"
#include "updraft/fleet/PresenceClassifier.h"
#include "updraft/fleet/ProfilesFile.h"
#include "updraft/fleet/RuleException.h"
#include "updraft/fleet/SentCommand.h"
#include "updraft/fleet/VerifiedCommand.h"
#include "updraft/fleet/VmsFile.h"
#include "updraft/rule_lang/Finding.h"
#include "updraft/rule_lang/RuleEngine.h"
#include "updraft/rule_lang/RuleParser.h"
#include "updraft/rule_lang/Verdict.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

using namespace updraft;
using namespace updraft::fleet;
// Qt-side helpers for the std rule API.
using updraft::test::Operator;

using updraft::test::Operators;

static updraft::base::Json F(const ::updraft::test::JsonMap& m)
{
    return ::updraft::base::Json(m);
}

[[maybe_unused]] static std::optional<updraft::fleet::ComplianceRule> fromQ(const ::updraft::base::Json& o,
                                                                            std::string* why = nullptr)
{
    std::string text;
    auto read = updraft::fleet::RuleParser::fromJson(o, &text);

    if (why)
    {
        *why = text;
    }

    return read;
}

[[maybe_unused]] static ::updraft::base::Json toQ(const updraft::fleet::ComplianceRule& r)
{
    return updraft::fleet::RuleParser::toJson(r);
}

static const ::updraft::test::DateTime kNow = ::updraft::test::DateTime(
    ::updraft::test::Date(2026, 12, 17), ::updraft::test::Time(12, 0), ::updraft::test::DateTime::UTC);

static base::TimePoint at(const ::updraft::test::DateTime& t)
{
    return ::updraft::test::DateTime::toStd(t);
}

static std::string q(const std::string& s)
{
    return s;
}

// As it travels: a command nobody has signed yet names no account.
static std::string enc(Command c)
{
    if (c.account.empty())
    {
        c.account = "alex";
    }

    return CommandCodec::encode(c);
}

static std::optional<Command> dec(const std::string& b, std::string* why = nullptr)
{
    std::string text;
    auto decoded = CommandCodec::decode(std::string_view(b), &text);

    if (why)
    {
        *why = q(text);
    }

    return decoded;
}

static VerifiedCommand verifyQ(const std::string& env, const Operator& by, const CommandContext& ctx)
{
    return CommandVerifier::verify(env, Operators::trust({ &by }, {}, at(kNow.addDays(-2))), ctx);
}

static ComplianceRule rule(const std::string& json)
{
    const auto one = fromQ(::updraft::test::JsonOps::parse(json));

    return one ? *one : ComplianceRule{};
}

static Command install(std::int64_t serial = 5)
{
    Command command;
    command.id = "cmd-1";
    command.account = "alex";
    command.serial = serial;
    command.issued = at(kNow.addSecs(-60));
    command.expires = at(kNow.addSecs(3600));
    command.action = CommandAction::Install;
    command.product = "acme";
    command.version = "2.0.0";
    command.machines = { "abcdef0123456789" };

    return command;
}

class TstFleetLib
{
public:
    void aRuleCarriesAFix()
    {
        const auto with = [](const base::Json& fix)
        {
            return base::Json()
                .set("id", "r")
                .set("title", "T")
                .set("fact", "disk.free_gb")
                .set("op", "ge")
                .set("value", 1)
                .set("fix", fix);
        };

        const base::Json good = base::Json().set("interpreter", "sh").set("script", "echo a\r\necho \xC3\xA9\n");
        const auto one = fromQ(with(good));

        REQUIRE(one);
        REQUIRE(one->fix);
        UPDRAFT_COMPARE(one->fix->script, std::string("echo a\r\necho \xC3\xA9\n")); // byte for byte
        UPDRAFT_COMPARE(toQ(*fromQ(toQ(*one))).dump(), toQ(*one).dump());
        REQUIRE(!fromQ(base::Json(with(good))
                           .set("fix", base::Json(good).set("script", std::string(RuleFix::kMaxBody + 1, 'x')))));
        REQUIRE(fromQ(with(base::Json(good).set("script", std::string(RuleFix::kMaxBody, 'x')))));

        for (const base::Json& bad :
             {
                 base::Json(), base::Json("rm"), base::Json(good).set("interpreter", "nope"),
                 base::Json(good).set("script", ""), base::Json(good).set("script", 5),
                 base::Json(good).set("script", std::string("a\0b", 3)), base::Json().set("interpreter", "sh")
             })
        {
            std::string why;

            REQUIRE_MESSAGE(!fromQ(with(bad), &why), bad.dump());
            REQUIRE(!why.empty());
        }

        // what a viewer gets says there is a fix, holds none of its text, and can't be saved over the real one
        const base::Json seen =
            RuleParser::withoutScripts(base::Json().set("rules", base::Json(base::Json::Array{ with(good) })));

        REQUIRE(seen.dump().find("echo") == std::string::npos);
        UPDRAFT_COMPARE(seen["rules"][0]["fix"]["interpreter"].asString(), std::string("sh"));
        REQUIRE(!fromQ(seen["rules"][0]));
    }

    // Or an operation on packages, instead of a script and never beside one.
    void aFixCanBeAPackagesOperation()
    {
        const auto rule = [](const std::string& fix)
        {
            return *base::Json::parse(R"({"id":"r","title":"T","fact":"disk.free_gb","op":"ge","value":1,"fix":)" +
                                      fix + "}");
        };

        const std::string op = R"({"op":"upgrade","packages":[{"name":"openssl"}]})";
        const auto one = fromQ(rule(R"({"packages":)" + op + "}"));

        REQUIRE(one);
        REQUIRE((one->fix && one->fix->packages && one->fix->script.empty()));
        UPDRAFT_COMPARE(one->fix->packages->packages[0].name, std::string("openssl"));
        UPDRAFT_COMPARE(toQ(*fromQ(toQ(*one))).dump(), toQ(*one).dump());

        for (const std::string& bad :
             {
                 R"({"packages":)" + op + R"(,"interpreter":"sh","script":"echo"})",
                 std::string(R"({"packages":{"op":"purge"}})"),
                 std::string(R"({"packages":{"op":"install","packages":[]}})"), std::string(R"({"packages":null})")
             })
        {
            std::string why;

            REQUIRE_MESSAGE(!fromQ(rule(bad), &why), bad);
            REQUIRE(!why.empty());
        }

        const base::Json seen = RuleParser::withoutScripts(
            base::Json().set("rules", base::Json(base::Json::Array{ rule(R"({"packages":)" + op + "}") })));

        REQUIRE(seen.dump().find("openssl") == std::string::npos);
        UPDRAFT_COMPARE(seen["rules"][0]["fix"]["packages"]["op"].asString(), std::string("upgrade"));
    }

    void presenceUsesIntervalMultiples()
    {
        using P = Presence;

        UPDRAFT_COMPARE(PresenceClassifier::classify(::updraft::test::DateTime::toStd(kNow.addSecs(-60)),
                                                     ::updraft::test::DateTime::toStd(kNow), 15),
                        P::Online);
        UPDRAFT_COMPARE(PresenceClassifier::classify(::updraft::test::DateTime::toStd(kNow.addSecs(-45 * 60)),
                                                     ::updraft::test::DateTime::toStd(kNow), 15),
                        P::Stale);
        UPDRAFT_COMPARE(PresenceClassifier::classify(::updraft::test::DateTime::toStd(kNow.addSecs(-150 * 60)),
                                                     ::updraft::test::DateTime::toStd(kNow), 15),
                        P::Offline);
        UPDRAFT_COMPARE(PresenceClassifier::classify(std::nullopt, ::updraft::test::DateTime::toStd(kNow), 15),
                        P::NeverSeen);
        UPDRAFT_COMPARE(PresenceClassifier::classify(::updraft::test::DateTime::toStd(kNow.addSecs(-60)),
                                                     ::updraft::test::DateTime::toStd(kNow), 0),
                        P::Online); // a bad interval is treated as 1 minute
    }

    void ruleParserRefusesBadRules()
    {
        REQUIRE(fromQ(::updraft::test::JsonOps::parse(R"({"id":"a","title":"t","fact":"x","op":"present"})")));

        const std::vector<std::string> bad =
        {
            R"({"id":"A","title":"t","fact":"x","op":"present"})", R"({"id":"a","title":"","fact":"x","op":"present"})",
            R"({"id":"a","title":"t","fact":"bad fact","op":"present"})",
            R"({"id":"a","title":"t","fact":"x","op":"nope"})", R"({"id":"a","title":"t","fact":"x","op":"eq"})",
            R"({"id":"a","title":"t","fact":"x","op":"eq","value":[1]})",
            R"({"id":"a","title":"t","fact":"x","op":"version_ge","value":"banana"})",
            R"({"id":"a","title":"t","fact":"x","op":"present","host_group":"no spaces"})",
        };

        for (const std::string& b : bad)
        {
            std::string why;

            REQUIRE_MESSAGE(!fromQ(::updraft::test::JsonOps::parse(b), &why), (b).c_str());
            REQUIRE(!why.empty());
        }
    }

    void ruleRoundTripsThroughJson()
    {
        const ComplianceRule complianceRule = rule(
            R"({"id":"agent-new","title":"Agent is current","fact":"agent.version","op":"version_ge","value":"1.4.0","host_group":"lab"})");
        const auto again = fromQ(toQ(complianceRule));

        REQUIRE(again);
        UPDRAFT_COMPARE(again->id, complianceRule.id);
        UPDRAFT_COMPARE(again->hostGroup, std::string("lab"));
        UPDRAFT_COMPARE(again->op, RuleOp::VersionGe);
    }

    void versionRuleComparesSemver()
    {
        const ComplianceRule complianceRule =
            rule(R"({"id":"v","title":"t","fact":"agent.version","op":"version_ge","value":"1.10.0"})");

        UPDRAFT_COMPARE(RuleEngine::evaluate(complianceRule, F({ { "agent.version", "1.9.0" } }), {}).verdict,
                        Verdict::Fail); // not a string compare
        UPDRAFT_COMPARE(RuleEngine::evaluate(complianceRule, F({ { "agent.version", "1.10.0" } }), {}).verdict,
                        Verdict::Pass);
        UPDRAFT_COMPARE(RuleEngine::evaluate(complianceRule, F({ { "agent.version", "garbage" } }), {}).verdict,
                        Verdict::Fail);
    }

    void missingFactIsUnknownNotPass()
    {
        const ComplianceRule complianceRule =
            rule(R"({"id":"d","title":"t","fact":"disk.free_gb","op":"ge","value":5})");
        const Finding finding = RuleEngine::evaluate(complianceRule, F({}), {});

        UPDRAFT_COMPARE(finding.verdict, Verdict::Unknown);
        REQUIRE(::updraft::base::Text::contains(q(finding.evidence), "not reported"));
    }

    void numericAndBoolComparisons()
    {
        const ComplianceRule num = rule(R"({"id":"d","title":"t","fact":"disk.free_gb","op":"ge","value":5})");

        UPDRAFT_COMPARE(RuleEngine::evaluate(num, F({ { "disk.free_gb", 12 } }), {}).verdict, Verdict::Pass);
        UPDRAFT_COMPARE(RuleEngine::evaluate(num, F({ { "disk.free_gb", 4.5 } }), {}).verdict, Verdict::Fail);
        UPDRAFT_COMPARE(RuleEngine::evaluate(num, F({ { "disk.free_gb", 10 } }), {}).verdict,
                        Verdict::Pass); // 10 >= 5 numerically, not as text

        const ComplianceRule flag = rule(R"({"id":"h","title":"t","fact":"health.ok","op":"eq","value":true})");

        UPDRAFT_COMPARE(RuleEngine::evaluate(flag, F({ { "health.ok", true } }), {}).verdict, Verdict::Pass);
        UPDRAFT_COMPARE(RuleEngine::evaluate(flag, F({ { "health.ok", false } }), {}).verdict, Verdict::Fail);
    }

    void presentAndAbsent()
    {
        const ComplianceRule present = rule(R"({"id":"p","title":"t","fact":"x","op":"present"})");
        const ComplianceRule absent = rule(R"({"id":"a","title":"t","fact":"x","op":"absent"})");

        UPDRAFT_COMPARE(RuleEngine::evaluate(present, F({}), {}).verdict, Verdict::Fail);
        UPDRAFT_COMPARE(RuleEngine::evaluate(present, F({ { "x", 1 } }), {}).verdict, Verdict::Pass);
        UPDRAFT_COMPARE(RuleEngine::evaluate(absent, F({}), {}).verdict, Verdict::Pass);
        UPDRAFT_COMPARE(RuleEngine::evaluate(absent, F({ { "x", 1 } }), {}).verdict, Verdict::Fail);
    }

    void hostGroupScopeAndPassRate()
    {
        const std::vector<ComplianceRule> rules =
        {
            rule(R"({"id":"all","title":"t","fact":"x","op":"present"})"),
            rule(R"({"id":"lab","title":"t","fact":"y","op":"present","host_group":"lab"})"),
        };

        const std::vector<Finding> evaluateAll = RuleEngine::evaluateAll(rules, F({ { "x", 1 } }), { "office" });

        UPDRAFT_COMPARE(evaluateAll[1].verdict, Verdict::NotApplicable);
        UPDRAFT_COMPARE(RuleEngine::passRate(evaluateAll), 1.0);
        UPDRAFT_COMPARE(RuleEngine::passRate(RuleEngine::evaluateAll(rules, F({}), { "lab" })),
                        0.0); // unknown does not pass
        UPDRAFT_COMPARE(RuleEngine::passRate({}), -1.0);
    }

    void commandCodecRoundTrips()
    {
        const Command command = install();
        const auto back = dec(enc(command));

        REQUIRE(back);
        UPDRAFT_COMPARE(back->id, command.id);
        UPDRAFT_COMPARE(back->serial, command.serial);
        UPDRAFT_COMPARE(back->action, CommandAction::Install);
        UPDRAFT_COMPARE(q(back->version), std::string("2.0.0"));
        UPDRAFT_COMPARE(back->machines, command.machines);
        UPDRAFT_COMPARE(back->expires, command.expires);
    }

    void anApprovedCommandCarriesTheAcceptedLicence()
    {
        Command command = install();
        command.acceptLicense = "LGPL-3.0";
        const auto back = dec(enc(command));

        REQUIRE(back);
        UPDRAFT_COMPARE(q(back->acceptLicense), std::string("LGPL-3.0"));

        const auto with = [&](const ::updraft::base::Json& v)
        {
            ::updraft::base::Json o = ::updraft::test::JsonOps::parse(enc(install()));

            o.set("accept_license", v);
            return ::updraft::base::Json(o).dumpPretty();
        };

        REQUIRE(!dec(with(std::string(121, 'x'))));
        REQUIRE(!dec(with("two\nlines")));
        REQUIRE(!dec(with(5)));

        Command rb = install();
        rb.action = CommandAction::Rollback;
        ::updraft::base::Json o = ::updraft::test::JsonOps::parse(enc(rb));

        o.set("accept_license", "x");
        REQUIRE(!dec(::updraft::base::Json(o).dumpPretty()));
    }

    void commandCodecRefusesBadCommands()
    {
        const auto base = []
        {
            return ::updraft::test::JsonOps::parse(enc(install()));
        };

        const auto without = [&](const char* key)
        {
            ::updraft::base::Json o = base();

            o.erase(std::string_view(key));
            return ::updraft::base::Json(o).dumpPretty();
        };

        const auto with = [&](const char* key, const ::updraft::base::Json& v)
        {
            ::updraft::base::Json o = base();

            o.set(std::string_view(key), v);
            return ::updraft::base::Json(o).dumpPretty();
        };

        for (const std::string& b :
             {
                 std::string(), std::string("[]"), without("machines"), without("id"), with("serial", 0),
                 with("action", "reformat"), with("version", "x"), with("v", 3),
                 with("machines", ::updraft::test::JsonOps::array({ "NOT-HEX" })),
                 with("expires", "2000-01-01T00:00:00Z"), std::string(CommandCodec::kMaxPayloadBytes + 1, ' ')
             })
        {
            std::string why;

            REQUIRE_MESSAGE(!dec(b, &why), b.substr(0, 60).c_str());
            REQUIRE(!why.empty());
        }
    }

    void targetingByMachineGroupAndAll()
    {
        Command command = install();

        REQUIRE(command.targets("abcdef0123456789", {}));
        REQUIRE(!command.targets("0000000011111111", { "lab" }));
        command.hostGroups = { "lab" };
        REQUIRE(command.targets("0000000011111111", { "lab" }));
        command.machines.clear();
        command.hostGroups.clear();
        command.allMachines = true;
        REQUIRE(command.targets("anyone", {}));
    }

    void approvedCommandVerifies()
    {
        const Operator kp = Operator::everything();
        const std::string env = Operators::sign(install(), kp);

        REQUIRE(!env.empty());

        const CommandContext ctx
        {
            "abcdef0123456789",
            {},
            at(kNow),
            {
                { kp.id(), 4 }
            },
            {}
        };

        const auto verified = verifyQ(env, kp, ctx);

        REQUIRE_MESSAGE(verified.command.has_value(), verified.error.c_str());
        UPDRAFT_COMPARE(verified.command->product, std::string("acme"));
    }

    // "Push again": only from bytes a known key signed, and always as a command of its own.
    void aSentCommandIsReadAndMadeAnew()
    {
        const Operator kp = Operator::everything();
        const Operator other = Operator::everything();
        Command sent = install();
        sent.overrideWindow = true;
        sent.expires = at(kNow.addSecs(-30)); // long over
        const std::string env = Operators::sign(sent, kp);
        const Trust known = Operators::trust({ &other, &kp }, {}, at(kNow));
        std::string why;
        const auto back = SentCommand::read(env, "cmd-1", known, at(kNow), &why);

        REQUIRE_MESSAGE(back, why);
        REQUIRE(!SentCommand::read(env, "cmd-1", Operators::trust({ &other }, {}, at(kNow)), at(kNow), &why));
        UPDRAFT_COMPARE(why, std::string("It isn't approved by anybody in the trust file."));
        REQUIRE(!SentCommand::read(env, "cmd-1", Trust(), at(kNow), &why));
        REQUIRE(!SentCommand::read(env, "cmd-2", known, at(kNow), &why)); // another genuine command in its place
        UPDRAFT_COMPARE(why, std::string("The server gave back a different command."));

        base::Json forged = test::JsonOps::parse(env);

        forged.set("payload", test::TextOps::toBase64(base::Text::replaceAll(
                                  test::TextOps::fromBase64(forged["payload"].asString()), "2.0.0", "9.9.9")));
        REQUIRE(!SentCommand::read(forged.dump(), "cmd-1", known, at(kNow), &why));

        for (const char* bad : { "", "{}", "[]", "nonsense" })
        {
            REQUIRE(!SentCommand::read(bad, "cmd-1", known, at(kNow), &why));
        }

        CommandTarget one;
        one.machines = { "fedcba9876543210" };
        const auto built = CommandBuilder::again(*back, one, at(kNow), 40);

        REQUIRE_MESSAGE(built.command, built.error);

        const Command& command = *built.command;

        REQUIRE(
            (command.id != sent.id && command.serial > 40 && command.issued <= at(kNow) && command.expires > at(kNow)));
        REQUIRE((command.product == "acme" && command.version == "2.0.0" && command.overrideWindow &&
                 command.machines == one.machines));
        REQUIRE(!CommandBuilder::again(*back, {}, at(kNow), 40).command); // for nobody
        REQUIRE(!CommandBuilder::again(job(JobControl::Op::Stop), one, at(kNow), 40).command);

        for (const auto a :
        {
            CommandAction::Desktop, CommandAction::Terminal, CommandAction::Macro, CommandAction::Wake,
            CommandAction::Netboot, CommandAction::Collect
        })
        {
            REQUIRE(!CommandBuilder::repeatable(a));
        }

        for (const auto op : { VmEntry::Op::Revert, VmEntry::Op::DeleteSnapshot })
        {
            // has a box to tick, which is not here
            Command vm;
            vm.action = CommandAction::Vm;
            VmEntry entry;
            entry.name = "lab01";
            entry.op = op;
            entry.snapshot = "before";
            vm.vms.vms = { entry };

            REQUIRE(!CommandBuilder::again(vm, one, at(kNow), 40).command);
        }

        // retried where it failed: never wider than asked, whomever the first one was for
        Command wide = sent;

        wide.machines.clear();
        wide.allMachines = true;

        Command group = sent;

        group.machines.clear();
        group.hostGroups = { "lab" };

        for (const Command& w : { wide, group })
        {
            const auto narrow = CommandBuilder::again(w, one, at(kNow), 40);

            REQUIRE_MESSAGE(narrow.command, narrow.error);

            const auto onWire = dec(enc(*narrow.command));

            REQUIRE((onWire && !onWire->allMachines && onWire->hostGroups.empty() && onWire->machines == one.machines));
        }

        Command hold;
        hold.action = CommandAction::Packages;
        hold.packages.until = "2026-12-17"; // today

        REQUIRE(!CommandBuilder::again(hold, one, at(kNow), 40).command);
    }

    void wrongKeyOrTamperedPayloadIsRefused()
    {
        const Operator kp = Operator::everything();
        const Operator other = Operator::everything();
        const std::string env = Operators::sign(install(), kp);

        const CommandContext ctx
        {
            "abcdef0123456789",
            {},
            at(kNow),
            {},
            {}
        };

        REQUIRE(!verifyQ(env, other, ctx).command);

        ::updraft::base::Json o = ::updraft::test::JsonOps::parse(env);
        std::string payload = ::updraft::test::TextOps::fromBase64(o["payload"].asString());
        payload = ::updraft::base::Text::replaceAll(payload, "2.0.0", "9.9.9");

        o.set("payload", std::string(::updraft::test::TextOps::toBase64(payload)));

        const auto bad = verifyQ(::updraft::base::Json(o).dumpPretty(), kp, ctx);

        REQUIRE(!bad.command);
        UPDRAFT_COMPARE(q(bad.error), std::string("signature verification failed"));
    }

    void expiredReplayedFutureAndForeignCommandsAreRefused()
    {
        const Operator kp = Operator::everything();
        const std::string env = Operators::sign(install(5), kp);

        UPDRAFT_COMPARE(verifyQ(env, kp, { "abcdef0123456789", {}, at(kNow.addDays(1)), {}, {} }).error,
                        std::string("command expired"));
        UPDRAFT_COMPARE(verifyQ(env, kp, { "abcdef0123456789", {}, at(kNow), { { kp.id(), 5 } }, {} }).error,
                        std::string("command serial already seen"));
        UPDRAFT_COMPARE(verifyQ(env, kp, { "abcdef0123456789", {}, at(kNow.addDays(-1)), {}, {} }).error,
                        std::string("command issued in the future"));

        const auto foreign = verifyQ(env, kp, { "0000000011111111", {}, at(kNow), {}, {} });

        REQUIRE(!foreign.command);
        REQUIRE(foreign.notForThisMachine);
    }

    void malformedEnvelopesAreRefusedWithoutCrashing()
    {
        const Operator kp = Operator::everything();

        const CommandContext ctx
        {
            "abcdef0123456789",
            {},
            at(kNow),
            {},
            {}
        };

        for (const std::string& b :
        {
            std::string(), std::string("null"), std::string("{}"), std::string(R"({"payload":"!!","signature":"!!"})"),
            std::string(40000, '{')
        })
        {
            REQUIRE(!verifyQ(b, kp, ctx).command);
        }

        REQUIRE(!verifyQ(Operators::sign(install(), kp), Operator::everything(), ctx).command);
    }

    static Command script()
    {
        Command command = install();
        command.action = CommandAction::RunScript;

        command.product.clear();
        command.version.clear();
        command.script.interpreter = "sh";
        command.script.body = "#!/bin/sh\necho \"héllo\"\n";
        command.script.args = { "--fast", "two words" };
        command.script.timeoutSec = 90;

        command.script.checks =
        {
            {
                "ok",
                ScriptCheck::Kind::ExitCode,
                "0",
                {}
            },
            {
                "said",
                ScriptCheck::Kind::OutputContains,
                "héllo",
                {}
            },
            {
                "bin",
                ScriptCheck::Kind::FileExists,
                "/usr/bin/true",
                {}
            },
            {
                "probe",
                ScriptCheck::Kind::Program,
                "/usr/bin/test",
                { "-d", "/tmp" }
            }
        };

        return command;
    }

    void runScriptRoundTrips()
    {
        const Command command = script();
        std::string why;
        const auto back = dec(enc(command), &why);

        REQUIRE(back);
        UPDRAFT_COMPARE(back->action, CommandAction::RunScript);
        UPDRAFT_COMPARE(back->script.body, command.script.body);
        UPDRAFT_COMPARE(back->script.args, command.script.args);
        UPDRAFT_COMPARE(back->script.timeoutSec, 90);
        UPDRAFT_COMPARE(back->script.checks.size(), std::size_t(4));
        UPDRAFT_COMPARE(back->script.checks[3].args, (std::vector<std::string>{ "-d", "/tmp" }));
        UPDRAFT_COMPARE(back->script.checks[1].kind, ScriptCheck::Kind::OutputContains);

        // signed and verified like any command
        const Operator kp = Operator::everything();

        const CommandContext ctx
        {
            "abcdef0123456789",
            {},
            at(kNow),
            {},
            {}
        };

        const auto verified = verifyQ(Operators::sign(command, kp), kp, ctx);

        REQUIRE(verified.command);
        UPDRAFT_COMPARE(verified.command->script.body, command.script.body);
    }

    void runScriptRefusesBadScripts()
    {
        const auto refused = [](Command c, const std::string& expect)
        {
            std::string why;
            const bool refused = !dec(enc(c), &why);

            REQUIRE(refused);
            REQUIRE_MESSAGE(why.find(expect) != std::string::npos, why);
        };

        Command command = script();
        command.script.interpreter = "lua";

        refused(command, "interpreter");
        command = script();
        command.script.body.clear();
        refused(command, "body");
        command = script();
        command.script.body = std::string(Script::kMaxBody + 1, 'x');
        refused(command, "body");
        command = script();
        command.script.body = std::string("a\0b", 3);
        refused(command, "UTF-8");
        command = script();
        command.script.body = "\xff\xfe";
        refused(command, ""); // the JSON layer already refuses it
        command = script();
        command.script.args = { "a\nb" };
        refused(command, "script.args");
        command = script();
        command.script.args.assign(33, "x");
        refused(command, "script.args");
        command = script();
        command.script.timeoutSec = Script::kMaxTimeoutSec + 1;
        refused(command, "timeout");
        command = script();
        command.script.checks.assign(17, { "x", ScriptCheck::Kind::ExitCode, "0", {} });
        refused(command, "checks");
        command = script();

        command.script.checks =
        {
            {
                "a",
                ScriptCheck::Kind::ExitCode,
                "0",
                {}
            },
            {
                "a",
                ScriptCheck::Kind::ExitCode,
                "1",
                {}
            }
        };

        refused(command, "duplicate");
        command = script();

        command.script.checks =
        {
            {
                "rel",
                ScriptCheck::Kind::FileExists,
                "etc/passwd",
                {}
            }
        };

        refused(command, "rel");
        command = script();

        command.script.checks =
        {
            {
                "up",
                ScriptCheck::Kind::FileExists,
                "/a/../etc/passwd",
                {}
            }
        };

        refused(command, "up");
        command = script();

        command.script.checks =
        {
            {
                "n",
                ScriptCheck::Kind::ExitCode,
                "zero",
                {}
            }
        };

        refused(command, "n");
        command = script();

        command.script.checks =
        {
            {
                "bad name!",
                ScriptCheck::Kind::ExitCode,
                "0",
                {}
            }
        };

        refused(command, "check name");
        command = script();

        command.script.checks =
        {
            {
                "a",
                ScriptCheck::Kind::FileExists,
                "/x",
                { "arg" }
            }
        };

        refused(command, "args");

        // a script on another action, and run-script without one
        command = install();
        command.script = script().script;

        const std::string wire = enc(script());
        std::string why;

        REQUIRE(!dec(base::Text::replaceAll(wire, "\"run-script\"", "\"install\""), &why));
        REQUIRE(!dec(base::Text::replaceAll(wire, "\"script\":", "\"other\":"), &why));
        REQUIRE(why.find("needs a script") != std::string::npos);
    }

    void builderMakesScriptCommands()
    {
        CommandTarget all;
        all.all = true;
        const auto built = CommandBuilder::buildScript(script().script, all, at(kNow), 0);

        REQUIRE(built.command);
        UPDRAFT_COMPARE(built.command->action, CommandAction::RunScript);
        REQUIRE(!CommandBuilder::buildScript(Script{}, all, at(kNow), 0).command);
        REQUIRE(!CommandBuilder::build(CommandAction::RunScript, {}, {}, all, false, at(kNow), 0).command);

        Script bad = script().script;
        bad.interpreter = "lua";

        REQUIRE(CommandBuilder::buildScript(bad, all, at(kNow), 0).error.find("interpreter") != std::string::npos);
    }

    static Command fetch()
    {
        Command command = install();
        command.action = CommandAction::Fetch;

        command.product.clear();
        command.version.clear();

        command.fetch =
        {
            "ubuntu-24.04.1-live-server-amd64.iso",
            "https://mirror.example.com/releases/24.04/ubuntu-24.04.1-live-server-amd64.iso",
            std::string(64, 'e'), 2'773'874'688
        };

        return command;
    }

    void fetchRoundTripsAndIsApproved()
    {
        const Command command = fetch();
        std::string why;
        const auto back = dec(enc(command), &why);

        REQUIRE_MESSAGE(back, why);
        UPDRAFT_COMPARE(back->action, CommandAction::Fetch);
        UPDRAFT_COMPARE(back->fetch.name, command.fetch.name);
        UPDRAFT_COMPARE(back->fetch.url, command.fetch.url);
        UPDRAFT_COMPARE(back->fetch.sha256, command.fetch.sha256);
        UPDRAFT_COMPARE(back->fetch.size, command.fetch.size);

        const Operator kp = Operator::everything();

        const CommandContext ctx
        {
            "abcdef0123456789",
            {},
            at(kNow),
            {},
            {}
        };

        const auto verified = verifyQ(Operators::sign(command, kp), kp, ctx);

        REQUIRE(verified.command);
        UPDRAFT_COMPARE(verified.command->fetch.sha256, command.fetch.sha256);
    }

    // The command names a file, never a path; the address carries no credentials; the hash and size are the file's
    // identity.
    void fetchRefusesBadFiles()
    {
        const auto refused = [](Command c, const std::string& expect)
        {
            std::string why;
            const bool refused = !dec(enc(c), &why);

            REQUIRE(refused);
            REQUIRE_MESSAGE(why.find(expect) != std::string::npos, why);
        };

        for (const char* name :
             { "../etc/passwd", "a/b.iso", "a\\b.iso", ".hidden", "", "space name.iso", "nul\x01.iso" })
        {
            Command command = fetch();
            command.fetch.name = name;

            refused(command, "fetch.name");
        }

        for (const char* url :
        {
            "http://mirror.example.com/x.iso", "ftp://mirror.example.com/x.iso",
            "https://user:pw@mirror.example.com/x.iso", "https://mirror.example.com/x.iso#frag",
            "https:///x.iso", "file:///etc/passwd", "mirror.example.com/x.iso"
        })
        {
            Command command = fetch();
            command.fetch.url = url;

            refused(command, "fetch.url");
        }

        Command command = fetch();
        command.fetch.sha256 = std::string(63, 'e');

        refused(command, "sha256");
        command = fetch();
        command.fetch.sha256 = std::string(64, 'E');
        refused(command, "sha256");
        command = fetch();
        command.fetch.size = 0;
        refused(command, "size");
        command = fetch();
        command.fetch.size = Fetch::kMaxSize + 1;
        refused(command, "size");

        std::string why;
        std::string other = enc(fetch()); // a file on another action
        other = base::Text::replaceAll(other, "\"action\":\"fetch\"", "\"action\":\"check-now\"");

        REQUIRE(!dec(other, &why));
        REQUIRE_MESSAGE(why.find("fetch belongs") != std::string::npos, why);

        // a fetch with no file at all
        std::string json = enc(fetch());
        const auto at = json.find(",\"fetch\":{");

        REQUIRE(at != std::string::npos);
        json.erase(at, json.find('}', at) - at + 1);
        REQUIRE(!dec(json, &why));
        REQUIRE_MESSAGE(why.find("needs a file") != std::string::npos, why);

        // plain http to this machine is a local mirror, as for pinned vendor downloads
        command = fetch();
        command.fetch.url = "http://127.0.0.1:8080/x.iso";
        REQUIRE(dec(enc(command), &why));
    }

    static BootProfile profile(const std::string& mac, const std::string& host)
    {
        BootProfile bootProfile;
        bootProfile.mac = mac;
        bootProfile.hostname = host;
        bootProfile.kind = BootProfile::Kind::Debian;
        bootProfile.kernel = { "debian-12-linux", std::string(64, 'a') };
        bootProfile.initrd = { "debian-12-initrd.gz", std::string(64, 'b') };
        bootProfile.cmdline = "console=ttyS0,115200n8 net.ifnames=0";
        bootProfile.config =
            "d-i debian-installer/locale string en_US\nd-i preseed/late_command string wget -q -O- {{done_url}}\n";

        return bootProfile;
    }

    static Command netboot()
    {
        Command command = install();
        command.action = CommandAction::Netboot;

        command.product.clear();
        command.version.clear();

        BootProfile bootProfile = profile("52:54:00:aa:bb:02", "web02");
        bootProfile.kind = BootProfile::Kind::Ubuntu;
        bootProfile.iso = { "ubuntu-24.04.1-live-server-amd64.iso", std::string(64, 'c') };

        command.netboot.profiles = { profile("52:54:00:aa:bb:01", "web01"), bootProfile };
        return command;
    }

    void netbootRoundTripsAndIsApproved()
    {
        const Command command = netboot();
        std::string why;
        const auto back = dec(enc(command), &why);

        REQUIRE_MESSAGE(back, why);
        UPDRAFT_COMPARE(back->action, CommandAction::Netboot);
        REQUIRE(back->netboot.profiles.size() == 2);

        const BootProfile& profile = back->netboot.profiles[1];

        UPDRAFT_COMPARE(profile.kind, BootProfile::Kind::Ubuntu);
        UPDRAFT_COMPARE(profile.iso.name, command.netboot.profiles[1].iso.name);
        UPDRAFT_COMPARE(profile.config, command.netboot.profiles[1].config);
        UPDRAFT_COMPARE(back->netboot.profiles[0].cmdline, command.netboot.profiles[0].cmdline);
        UPDRAFT_COMPARE(enc(*back), enc(command));

        Command clear = netboot(); // an empty set clears the boot server

        clear.netboot.profiles.clear();
        REQUIRE(dec(enc(clear), &why));

        const Operator kp = Operator::everything();

        const CommandContext ctx
        {
            "abcdef0123456789",
            {},
            at(kNow),
            {},
            {}
        };

        const auto verified = verifyQ(Operators::sign(command, kp), kp, ctx);

        REQUIRE(verified.command);
        UPDRAFT_COMPARE(verified.command->netboot.profiles[0].mac, std::string("52:54:00:aa:bb:01"));
    }

    // A packages command: an op and plain package names (never an option or a shell word), at most 64 of them.
    void packagesCommandsAreChecked()
    {
        Command command;
        command.id = "cmd-p";
        command.serial = 9;
        command.action = CommandAction::Packages;
        command.allMachines = true;
        command.expires = at(kNow.addSecs(3600));

        command.packages =
        {
            fleet::Packages::Op::Install,
            {
                { "open-vm-tools", "2:12.5.0-1~deb13u1" },
                { "htop", "" }
            }
        };

        std::string firstWhy;
        const auto back = dec(enc(command), &firstWhy);

        REQUIRE_MESSAGE(back, firstWhy);
        UPDRAFT_COMPARE(back->packages.packages.size(), std::size_t(2));
        UPDRAFT_COMPARE(back->packages.packages[0].version, std::string("2:12.5.0-1~deb13u1"));
        UPDRAFT_COMPARE(enc(*back), enc(command));
        REQUIRE(
            enc(command).find(
                R"("packages":{"op":"install","packages":[{"name":"open-vm-tools","version":"2:12.5.0-1~deb13u1"},{"name":"htop"}]})") !=
            std::string::npos);

        const auto refused = [&](const std::string& packagesJson, const std::string& expect)
        {
            std::string json = enc(command);
            const std::size_t at = json.find(R"("packages":{)");
            const std::size_t end = json.find("]}", at) + 2;

            json.replace(at, end - at, R"("packages":)" + packagesJson);

            std::string why;

            REQUIRE_MESSAGE(!dec(json, &why), packagesJson);
            REQUIRE_MESSAGE(why.find(expect) != std::string::npos, why);
        };

        refused(R"({"op":"purge","packages":[{"name":"htop"}]})", "packages.op");
        refused(R"({"op":"install","packages":[]})", "name the packages to install");
        refused(R"({"op":"refresh","packages":[{"name":"htop"}]})", "refresh takes no packages");
        refused(R"({"op":"system-update","packages":[{"name":"htop"}]})", "takes KB numbers");
        refused(R"({"op":"upgrade","packages":[{"name":"htop","version":"1"}]})", "upgrade takes no version");

        Command all = command;

        all.packages =
        {
            fleet::Packages::Op::Upgrade,
            {}
        };

        REQUIRE(dec(enc(all)));
        REQUIRE(dec(enc(all))->packages.op == fleet::Packages::Op::Upgrade);

        all.packages.packages =
        {
            {
                "htop",
                ""
            }
        };

        REQUIRE(dec(enc(all)));
        UPDRAFT_COMPARE(fleet::Packages::describe(dec(enc(all))->packages), std::string("Update htop"));

        all.packages =
        {
            fleet::Packages::Op::SystemUpdate,
            {}
        };

        REQUIRE(dec(enc(all))->packages.op == fleet::Packages::Op::SystemUpdate);

        all.packages =
        {
            fleet::Packages::Op::HoldUpdates,
            {
                { "KB5127648", "" }
            },
            "2027-01-31"
        };

        UPDRAFT_COMPARE(dec(enc(all))->packages.until, std::string("2027-01-31"));
        UPDRAFT_COMPARE(fleet::Packages::describe(all.packages), std::string("Hold back KB5127648 until 2027-01-31"));
        refused(R"({"op":"hold-updates","packages":[]})", "needs the day it ends");

        for (const char* day : { "2027-02-30", "2027-1-31", "soon", "2027-01-31T00:00:00Z" })
        {
            refused(R"({"op":"hold-updates","packages":[],"until":")" + std::string(day) + R"("})",
                    "needs the day it ends");
        }

        refused(R"({"op":"release-updates","packages":[],"until":"2027-01-31"})", "takes no end date");

        for (const char* kb : { "KB123", "kb5127648", "KB5127648x", "5127648" })
        {
            refused(R"({"op":"hold-updates","packages":[{"name":")" + std::string(kb) + R"("}],"until":"2027-01-31"})",
                    "takes KB numbers");
        }

        refused(R"({"op":"install","packages":[{"name":"-y"}]})", "a package name");
        refused(R"({"op":"install","packages":[{"name":"a b"}]})", "a package name");
        refused(R"({"op":"install","packages":[{"name":"openssh-server-"}]})", "a package name"); // apt: remove it
        REQUIRE(fleet::Packages::validName("g++"));
        refused(R"({"op":"install","packages":[{"name":"htop","version":"1;rm"}]})", "the version must be plain");
        refused(R"({"op":"install","packages":[{"name":"htop","version":3}]})", "the version must be plain");
        refused(R"({"op":"remove","packages":[{"name":"htop","version":"1"}]})", "remove takes no version");
        refused(R"({"op":"install","packages":[{"name":"htop"},{"name":"htop"}]})", "twice");

        std::string many = R"({"op":"install","packages":[)";

        for (int i = 0; i < 65; ++i)
        {
            many += std::string(i ? "," : "") + R"({"name":"p)" + std::to_string(i) + R"("})";
        }

        refused(many + "]}", "at most 64");
        REQUIRE(!fleet::Packages::validName(std::string(129, 'a')));

        std::string why;

        REQUIRE(!dec(enc(command).replace(enc(command).find(R"("action":"packages")"), 19, R"("action":"check-now")"),
                     &why));
        REQUIRE_MESSAGE(why.find("packages belongs to the packages action") != std::string::npos, why);

        std::string bare = enc(command);
        const std::size_t found = bare.find(R"(,"packages":{)");

        bare.erase(found, bare.find("]}", found) + 2 - found);
        REQUIRE(!dec(bare, &why));
        REQUIRE_MESSAGE(why.find("packages needs an op") != std::string::npos, why);
        REQUIRE(fleet::CommandCodec::limitFor(CommandAction::Packages) == fleet::CommandCodec::kMaxPlainBytes);
    }

    // A VM's profile: its architecture, hypervisor (and so its guest tools) and the agent package to install.
    void netbootProfilesCarryTheGuest()
    {
        Command command = netboot();
        BootProfile& profile = command.netboot.profiles[0];
        profile.arch = BootProfile::Arch::Arm64;
        profile.hypervisor = BootProfile::Hypervisor::Vmware;
        profile.guestTools = true;
        profile.agent = { "updraft-agent_1.0_arm64.deb", std::string(64, 'c') };
        command.netboot.profiles[1].hypervisor = BootProfile::Hypervisor::Qemu;
        command.netboot.profiles[1].guestTools = false; // switched off by its owner
        std::string why;
        const auto back = dec(enc(command), &why);

        REQUIRE_MESSAGE(back, why);
        UPDRAFT_COMPARE(back->netboot.profiles[0].arch, BootProfile::Arch::Arm64);
        UPDRAFT_COMPARE(back->netboot.profiles[0].hypervisor, BootProfile::Hypervisor::Vmware);
        REQUIRE(back->netboot.profiles[0].guestTools);
        UPDRAFT_COMPARE(back->netboot.profiles[0].agent.name, profile.agent.name);
        REQUIRE(!back->netboot.profiles[1].guestTools);
        UPDRAFT_COMPARE(enc(*back), enc(command));
        UPDRAFT_COMPARE(fleet::GuestTools::packages(BootProfile::Hypervisor::Vmware),
                        std::vector<std::string>{ "open-vm-tools" });
        REQUIRE(fleet::GuestTools::packages(BootProfile::Hypervisor::None).empty());

        // a person's file: guest tools come on with a hypervisor unless switched off
        fleet::Netboot currentNetboot;
        const std::string file =
            R"([{"mac":"00-50-56-00-12-34","hostname":"lab01","kind":"debian","arch":"arm64","hypervisor":"vmware",
            "kernel":{"name":"k","sha256":")" +
            std::string(64, 'a') + R"("},"initrd":{"name":"i","sha256":")" + std::string(64, 'a') +
            R"("},"config":"x"}])";

        REQUIRE(fleet::ProfilesFile::parse(file, ".", &currentNetboot, &why));
        REQUIRE(currentNetboot.profiles[0].guestTools);
        UPDRAFT_COMPARE(currentNetboot.profiles[0].mac, std::string("00:50:56:00:12:34"));

        for (const std::string bad : { R"("arch":"riscv")", R"("hypervisor":"xen")", R"("guest_tools":"yes")" })
        {
            std::string text = file;

            text.replace(text.find(R"("arch":"arm64")"), 14, bad);
            REQUIRE(!fleet::ProfilesFile::parse(text, ".", &currentNetboot, &why));
        }

        // starters for a VM: VMware's static MAC range, arm64 file names and mirrors
        const auto vm = fleet::ProfilesFile::example("rhel", "arm64", "vmware");

        REQUIRE(vm.profiles.find("00:50:56:00:12:34") != std::string::npos);
        REQUIRE(vm.profiles.find("rocky-9-arm64-vmlinuz") != std::string::npos);
        REQUIRE(vm.profiles.find("aarch64") != std::string::npos);
        REQUIRE(vm.config.find("{{guest_tools}}") != std::string::npos);
        REQUIRE(vm.config.find("{{agent_install}}") != std::string::npos);
        REQUIRE(fleet::ProfilesFile::example("debian", "sparc").profiles.empty());
    }

    // What lands in an iPXE script or a file path is checked: MACs, names, files, the kernel command line.
    void netbootRefusesBadProfiles()
    {
        const auto refused = [](Command c, const std::string& expect)
        {
            std::string why;
            const bool refused = !dec(enc(c), &why);

            REQUIRE(refused);
            REQUIRE_MESSAGE(why.find(expect) != std::string::npos, why);
        };

        using Edit = std::function<void(BootProfile&)>;

        const std::vector<std::pair<Edit, const char*>> cases =
        {
            {
                [](BootProfile& b)
                {
                    b.mac = "52:54:00:AA:BB:01";
                },
                "mac"
            },
            {
                [](BootProfile& b)
                {
                    b.mac = "52-54-00-aa-bb-01";
                },
                "mac"
            },
            {
                [](BootProfile& b)
                {
                    b.mac = "52:54:00:aa:bb";
                },
                "mac"
            },
            {
                [](BootProfile& b)
                {
                    b.hostname = "Web01";
                },
                "hostname"
            },
            {
                [](BootProfile& b)
                {
                    b.hostname = "web01.lab";
                },
                "hostname"
            },
            {
                [](BootProfile& b)
                {
                    b.hostname = "-web";
                },
                "hostname"
            },
            {
                [](BootProfile& b)
                {
                    b.kernel.name = "../vmlinuz";
                },
                "kernel"
            },
            {
                [](BootProfile& b)
                {
                    b.initrd.sha256 = std::string(63, 'a');
                },
                "initrd"
            },
            {
                [](BootProfile& b)
                {
                    b.iso = { "x.iso", std::string(64, 'a') };
                },
                "iso is for ubuntu"
            },
            {
                [](BootProfile& b)
                {
                    b.kind = BootProfile::Kind::Ubuntu;
                },
                "ubuntu needs the iso"
            },
            {
                [](BootProfile& b)
                {
                    b.cmdline = "quiet; reboot";
                },
                "cmdline"
            },
            {
                [](BootProfile& b)
                {
                    b.cmdline = "x=${net0/mac}";
                },
                "cmdline"
            },
            {
                [](BootProfile& b)
                {
                    b.cmdline = "a\nchain http://evil/";
                },
                "cmdline"
            },
            {
                [](BootProfile& b)
                {
                    b.cmdline = "a || shell";
                },
                "cmdline"
            },
            {
                [](BootProfile& b)
                {
                    b.cmdline = std::string(513, 'a');
                },
                "cmdline"
            },
            {
                [](BootProfile& b)
                {
                    b.config.clear();
                },
                "config"
            },
            {
                [](BootProfile& b)
                {
                    b.config = std::string("a\0b", 3);
                },
                "config"
            },
            {
                [](BootProfile& b)
                {
                    b.agent = { "updraft.tar", std::string(64, 'a') };
                },
                "agent"
            },
            {
                [](BootProfile& b)
                {
                    b.agent = { "../updraft.deb", std::string(64, 'a') };
                },
                "agent"
            },
        };

        for (const auto& [edit, expect] : cases)
        {
            Command command = netboot();

            edit(command.netboot.profiles[0]);
            refused(command, expect);
        }

        Command command = netboot();
        command.netboot.profiles[1].mac = command.netboot.profiles[0].mac;

        refused(command, "twice");
        command = netboot();
        command.netboot.profiles[1].hostname = command.netboot.profiles[0].hostname;
        refused(command, "twice");
        command = netboot();
        command.netboot.profiles[0].config = std::string(20 * 1024, 'x');
        command.netboot.profiles[1].config = std::string(13 * 1024, 'x');
        refused(command, "32 KiB");
        command = netboot();
        command.netboot.profiles.clear();

        for (int i = 0; i < 65; ++i)
        {
            char mac[18];

            std::snprintf(mac, sizeof mac, "52:54:00:00:00:%02x", i);

            BootProfile bootProfile = profile(mac, "h" + std::to_string(i));
            bootProfile.config = "x";

            command.netboot.profiles.push_back(bootProfile);
        }

        refused(command, "64 profiles");

        std::string why;
        std::string other = enc(netboot()); // profiles on another action
        other = base::Text::replaceAll(other, "\"action\":\"netboot\"", "\"action\":\"check-now\"");

        REQUIRE(!dec(other, &why));
        REQUIRE_MESSAGE(why.find("netboot belongs") != std::string::npos, why);

        std::string none = enc(netboot());
        none =
            none.substr(0, none.find(",\"netboot\":")) + none.substr(none.find("],", none.find(",\"netboot\":")) + 1);

        REQUIRE(!dec(none, &why));
        REQUIRE_MESSAGE(why.find("needs its list") != std::string::npos, why);
    }

    void builderMakesNetbootCommands()
    {
        CommandTarget all;
        all.all = true;
        Netboot netboot;
        BootProfile bootProfile = profile("52-54-00-AA-BB-01", "Web01"); // typed by a person: tidied
        bootProfile.kernel.sha256 = std::string(64, 'A');
        netboot.profiles = { bootProfile };
        const auto built = CommandBuilder::buildNetboot(netboot, all, at(kNow), 0);

        REQUIRE_MESSAGE(built.command, built.error);
        UPDRAFT_COMPARE(built.command->netboot.profiles[0].mac, std::string("52:54:00:aa:bb:01"));
        UPDRAFT_COMPARE(built.command->netboot.profiles[0].hostname, std::string("web01"));
        UPDRAFT_COMPARE(built.command->netboot.profiles[0].kernel.sha256, std::string(64, 'a'));
        netboot.profiles[0].cmdline = "a;b";

        const auto bad = CommandBuilder::buildNetboot(netboot, all, at(kNow), 0);

        REQUIRE(!bad.command);
        REQUIRE_MESSAGE(bad.error.find("cmdline") != std::string::npos, bad.error);
        REQUIRE(!CommandBuilder::build(CommandAction::Netboot, {}, {}, all, false, at(kNow), 0).command);
    }

    // The file a person writes: answer files next to it as "@name", typed MACs tidied; the starters read back as valid.
    void profilesFilesReadAnswerFilesNextToThem()
    {
        for (const char* kind : { "debian", "ubuntu", "rhel", "windows", "proxmox" })
        {
            ::updraft::test::TempDir dir;
            const auto example = ProfilesFile::example(kind);

            REQUIRE(!example.profiles.empty());
            REQUIRE(base::Fs::writeFileAtomic(dir.filePath(std::string("profiles.json")), example.profiles));
            REQUIRE(base::Fs::writeFileAtomic(dir.filePath(example.configName), example.config));

            Netboot netboot;
            std::string why;

            REQUIRE_MESSAGE(ProfilesFile::read(dir.filePath(std::string("profiles.json")), &netboot, &why), why);
            REQUIRE(netboot.profiles.size() == 1);
            UPDRAFT_COMPARE(Netboot::kindName(netboot.profiles[0].kind), std::string(kind));
            REQUIRE(netboot.profiles[0].config.find(
                        netboot.profiles[0].proxmox() ? "{{first_boot_url}}" : "{{done_url}}") != std::string::npos);
        }

        // a VM has its iPXE boot disk next to its own: the starters install on the largest disk, never ask or wipe both
        REQUIRE(base::Text::contains(ProfilesFile::example("debian").config, "debconf-set partman-auto/disk"));
        REQUIRE(base::Text::contains(ProfilesFile::example("rhel").config, "%include /tmp/updraft-disk.ks"));
        REQUIRE(!base::Text::contains(ProfilesFile::example("rhel").config, "\nclearpart --all --initlabel\n"));
        REQUIRE(ProfilesFile::example("solaris").profiles.empty());

        Netboot netboot;
        std::string why;
        const std::string sha(64, 'A');
        const std::string typed =
            R"([{"mac":"52-54-00-AB-CD-EF","hostname":"Lab02","kind":"debian","kernel":{"name":"k","sha256":")" + sha +
            R"("},"initrd":{"name":"i","sha256":")" + sha + R"("},"config":"x"}])";

        REQUIRE_MESSAGE(ProfilesFile::parse(typed, ".", &netboot, &why), why);
        UPDRAFT_COMPARE(netboot.profiles[0].mac, std::string("52:54:00:ab:cd:ef"));
        REQUIRE(!ProfilesFile::parse(base::Text::replaceAll(typed, "\"config\":\"x\"", "\"config\":\"@../secret\""),
                                     ".", &netboot, &why));
        REQUIRE_MESSAGE(why.find("next to the profiles file") != std::string::npos, why);
        REQUIRE(!ProfilesFile::parse(base::Text::replaceAll(typed, "\"config\":\"x\"", "\"config\":\"@absent.cfg\""),
                                     "/nonexistent", &netboot, &why));
        REQUIRE(!ProfilesFile::parse("{", ".", &netboot, &why));
        REQUIRE(ProfilesFile::parse(R"({"profiles":[]})", ".", &netboot, &why));
        REQUIRE(netboot.profiles.empty());
    }

    void builderMakesFetchCommands()
    {
        CommandTarget all;
        all.all = true;
        Fetch currentFetch = fetch().fetch;
        currentFetch.sha256 = std::string(64, 'E'); // pasted in capitals: the builder lowers it
        const auto built = CommandBuilder::buildFetch(currentFetch, all, at(kNow), 0);

        REQUIRE_MESSAGE(built.command, built.error);
        UPDRAFT_COMPARE(built.command->fetch.sha256, std::string(64, 'e'));
        REQUIRE(!CommandBuilder::build(CommandAction::Fetch, {}, {}, all, false, at(kNow), 0).command);
        currentFetch.url = "http://mirror.example.com/x.iso";
        REQUIRE(CommandBuilder::buildFetch(currentFetch, all, at(kNow), 0).error.find("https") != std::string::npos);
        currentFetch = fetch().fetch;
        currentFetch.size = 0;
        REQUIRE(!CommandBuilder::buildFetch(currentFetch, all, at(kNow), 0).command);
    }

    static Command job(JobControl::Op op = JobControl::Op::Pause)
    {
        Command command = install();
        command.action = CommandAction::Job;

        command.product.clear();
        command.version.clear();
        command.job = { op, "cmd-0123456789abcdef" };
        return command;
    }

    // stop, pause and resume name the earlier command whose work they control, and nothing else
    void exceptionsHaveAReasonAndAnEnd()
    {
        const auto now = *::updraft::base::Time::parseIso("2026-12-22T23:30:00Z");

        const auto read = [&](const std::string& reason, const std::string& until, std::string* why)
        {
            RuleException exception;

            return RuleException::read(::updraft::base::Json().set("reason", reason).set("until", until), now,
                                       &exception, why)
                       ? std::optional(exception)
                       : std::nullopt;
        };

        std::string why;
        const auto content = read("  Waits for a new disk ", "2027-03-01", &why);

        REQUIRE_MESSAGE(content, why);
        UPDRAFT_COMPARE(content->reason, std::string("Waits for a new disk"));
        REQUIRE(
            content->inForce(*::updraft::base::Time::parseIso("2027-03-01T23:59:59Z"))); // its last day counts whole
        REQUIRE(!content->inForce(*::updraft::base::Time::parseIso("2027-03-02T00:00:00Z")));
        REQUIRE(read("x", "2026-12-22", &why));

        for (const auto& [reason, until] :
             std::vector<std::pair<std::string, std::string>>
             {
                 { "", "2027-03-01" },
                 { "  ", "2027-03-01" },
                 { std::string(301, 'x'), "2027-03-01" },
                 { "a\nb", "2027-03-01" },
                 { "x", "2026-12-21" },
                 { "x", "2028-01-01" },
                 { "x", "2027-02-30" },
                 { "x", "2027-3-1" },
                 { "x", "never" },
                 { "x", "2027-03-01T00:00:00Z" },
                 { "x", "" }
             })
        {
            REQUIRE_MESSAGE(!read(reason, until, &why), reason << "|" << until);
        }

        RuleException out;

        REQUIRE(!RuleException::read(
            ::updraft::test::JsonOps::parse(R"({"reason":"x","until":"2027-03-01","verdict":"pass"})"), now, &out,
            &why));

        // only a failure can be excepted, and it is not a pass
        for (const auto& [was, is] :
             std::vector<std::pair<Verdict, Verdict>>
             {
                 { Verdict::Fail, Verdict::Excepted },
                 { Verdict::Pass, Verdict::Pass },
                 { Verdict::Unknown, Verdict::Unknown },
                 { Verdict::NotApplicable, Verdict::NotApplicable }
             })
        {
            Finding finding{ "r", was, "evidence" };

            content->apply(&finding);
            REQUIRE(finding.verdict == is);
        }

        UPDRAFT_COMPARE(RuleEngine::passRate({ { "a", Verdict::Pass, {} }, { "b", Verdict::Excepted, {} } }), 0.5);

        const auto rule = [](const std::string& json)
        {
            return *RuleParser::fromJson(::updraft::test::JsonOps::parse(json));
        };

        const auto currentRule = rule(R"({"id":"disk","title":"Disk","fact":"disk.free_gb","op":"ge","value":10})");

        REQUIRE(RuleException::sameTest(
            currentRule, rule(R"({"id":"disk","title":"Free space","fact":"disk.free_gb","op":"ge","value":10})")));
        REQUIRE(!RuleException::sameTest(
            currentRule, rule(R"({"id":"disk","title":"Disk","fact":"disk.free_gb","op":"ge","value":20})")));
        REQUIRE(!RuleException::sameTest(
            currentRule,
            rule(R"({"id":"disk","title":"Disk","fact":"disk.free_gb","op":"ge","value":10,"host_group":"lab"})")));
    }

    void wakeCommandsAreChecked()
    {
        CommandTarget one;
        one.machines = { "0123456789abcdef" };
        const auto built = CommandBuilder::buildWake({ { "a4:83:e7:01:02:03" } }, one, at(kNow), 7);

        REQUIRE_MESSAGE(built.command, built.error);

        std::string why;
        const auto back = dec(enc(*built.command), &why);

        REQUIRE_MESSAGE(back, why);
        UPDRAFT_COMPARE(back->wake.macs, std::vector<std::string>{ "a4:83:e7:01:02:03" });
        REQUIRE(!CommandBuilder::buildWake({}, one, at(kNow), 7).command);
        REQUIRE(!CommandBuilder::buildWake({ { "A4-83-E7-01-02-03" } }, one, at(kNow), 7).command);

        const auto with = [&](const std::string& wake)
        {
            ::updraft::base::Json o = ::updraft::test::JsonOps::parse(enc(*built.command));

            o.set("wake", ::updraft::test::JsonOps::parse(wake));
            return o.dumpPretty();
        };

        // no address to send to, no second kind of address, no group or empty hardware address
        for (const char* bad :
             {
                 R"({"macs":[]})", R"({"macs":["a4:83:e7:01:02"]})", R"({"macs":["ff:ff:ff:ff:ff:ff"]})",
                 R"({"macs":["00:00:00:00:00:00"]})", R"({"macs":["02:00:00:00:00:00"]})",
                 R"({"macs":["01:00:5e:00:00:01"]})", R"({"macs":["a4:83:e7:01:02:03"],"to":"8.8.8.8"})",
                 R"({"macs":"a4:83:e7:01:02:03"})", R"({"macs":[1]})"
             })
        {
            REQUIRE_MESSAGE(!dec(with(bad), &why), bad);
        }

        ::updraft::base::Json o = ::updraft::test::JsonOps::parse(enc(install()));

        o.set("wake", ::updraft::test::JsonOps::parse(R"({"macs":["a4:83:e7:01:02:03"]})"));
        REQUIRE(!dec(o.dumpPretty(), &why));
    }

    void jobCommandsAreChecked()
    {
        for (const auto op : { JobControl::Op::Stop, JobControl::Op::Pause, JobControl::Op::Resume })
        {
            std::string why;
            const auto back = dec(enc(job(op)), &why);

            REQUIRE_MESSAGE(back, why);
            REQUIRE(back->job.op == op);
            UPDRAFT_COMPARE(back->job.command, std::string("cmd-0123456789abcdef"));
            UPDRAFT_COMPARE(enc(*back), enc(job(op)));
        }

        REQUIRE(
            ::updraft::base::Text::contains(enc(job()), R"("job":{"command":"cmd-0123456789abcdef","op":"pause"})"));

        const auto base = []
        {
            return ::updraft::test::JsonOps::parse(enc(job()));
        };

        const auto withJob = [&](const ::updraft::base::Json& j)
        {
            ::updraft::base::Json o = base();

            o.set("job", j);
            return o.dumpPretty();
        };

        const auto withoutJob = [&]
        {
            ::updraft::base::Json o = base();

            o.erase(std::string_view("job"));
            return o.dumpPretty();
        };

        const auto jobOn = [&](const char* action)
        {
            ::updraft::base::Json o = ::updraft::test::JsonOps::parse(enc(install()));

            o.set("job", base()["job"]);
            o.set("action", action);
            return o.dumpPretty();
        };

        const std::vector<std::pair<std::string, std::string>> bad =
        {
            {
                withoutJob(),
                "job"
            },
            {
                withJob("cmd-1"),
                "job"
            },
            {
                withJob(::updraft::base::Json().set("op", "kill").set("command", "cmd-1")),
                "op"
            },
            {
                withJob(::updraft::base::Json().set("op", "stop")),
                "command"
            },
            {
                withJob(::updraft::base::Json().set("op", "stop").set("command", "")),
                "command"
            },
            {
                withJob(::updraft::base::Json().set("op", "stop").set("command", "cmd 1; rm")),
                "command"
            },
            {
                withJob(::updraft::base::Json().set("op", "stop").set("command", std::string(65, 'a'))),
                "command"
            },
            {
                withJob(::updraft::base::Json().set("op", "stop").set("command", "cmd-1").set("script", "x")),
                "job"
            },
            {
                jobOn("install"),
                "job"
            },
        };

        for (const auto& [b, expect] : bad)
        {
            std::string why;

            REQUIRE_MESSAGE(!dec(b, &why), b.substr(0, 200).c_str());
            REQUIRE_MESSAGE(why.find(expect) != std::string::npos, why);
        }

        CommandTarget all;
        all.all = true;
        const auto built = CommandBuilder::buildJob({ JobControl::Op::Stop, "  cmd-9  " }, all, at(kNow), 7);

        REQUIRE_MESSAGE(built.command, built.error);
        UPDRAFT_COMPARE(built.command->job.command, std::string("cmd-9"));
        REQUIRE(built.command->serial > 7);
        REQUIRE(!CommandBuilder::buildJob({ JobControl::Op::Stop, " " }, all, at(kNow), 0).command);
        REQUIRE(JobControl::opFromName("pause") == JobControl::Op::Pause);
        REQUIRE(!JobControl::opFromName("PAUSE"));

        const auto vm = CommandBuilder::buildVmOp(VmEntry::Op::Suspend, { "lab01", "lab02" }, all, at(kNow), 0);

        REQUIRE_MESSAGE(vm.command, vm.error);
        UPDRAFT_COMPARE(vm.command->vms.vms.size(), std::size_t(2));
        REQUIRE(vm.command->vms.vms[1].op == VmEntry::Op::Suspend);
        REQUIRE(!CommandBuilder::buildVmOp(VmEntry::Op::Create, { "lab01" }, all, at(kNow), 0).command);
        REQUIRE(!CommandBuilder::buildVmOp(VmEntry::Op::Start, {}, all, at(kNow), 0).command);
        REQUIRE(!CommandBuilder::buildVmOp(VmEntry::Op::Start, { "Bad Name" }, all, at(kNow), 0).command);

        const auto back =
            CommandBuilder::buildVmOp(VmEntry::Op::Revert, { "lab01" }, all, at(kNow), 0, 60, "before-2-1-0");

        REQUIRE_MESSAGE(back.command, back.error);
        REQUIRE(CommandCodec::encode(*back.command)
                    .find(R"("vms":[{"name":"lab01","op":"revert","snapshot":"before-2-1-0"}])") != std::string::npos);
        REQUIRE(!CommandBuilder::buildVmOp(VmEntry::Op::Revert, { "lab01" }, all, at(kNow), 0).command); // no name
        REQUIRE(!CommandBuilder::buildVmOp(VmEntry::Op::Start, { "lab01" }, all, at(kNow), 0, 60, "before-2-1-0")
                     .command); // one too many

        // what a person is told: only the ops that lose something need a yes
        for (const auto op :
        {
            VmEntry::Op::Create, VmEntry::Op::Start, VmEntry::Op::Delete, VmEntry::Op::Snapshot, VmEntry::Op::Revert,
            VmEntry::Op::DeleteSnapshot
        })
        {
            VmEntry entry;
            entry.op = op;
            entry.name = "lab01";
            entry.snapshot = "s1";

            UPDRAFT_COMPARE(Vms::warning(entry).empty(), !Vms::needsConfirmation(op));
            REQUIRE(Vms::opFromName(Vms::opName(op)) == op);
        }
    }

    // A form shows what the parser refuses, at the field: both ask the same check.
    void aProfileIsCheckedFieldByField()
    {
        const auto fields = [](const fleet::FieldProblems& all)
        {
            std::string out;

            for (const auto& p : all)
            {
                out += (out.empty() ? "" : " ") + p.field;
            }

            return out;
        };

        BootProfile bootProfile;

        UPDRAFT_COMPARE(fields(Netboot::check(bootProfile)),
                        std::string("mac hostname kernel.name kernel.sha256 initrd.name initrd.sha256 config"));
        bootProfile = profile("52:54:00:aa:bb:01", "web01");
        REQUIRE(Netboot::check(bootProfile).empty());
        bootProfile.mac = "01:54:00:aa:bb:01";
        UPDRAFT_COMPARE(fields(Netboot::check(bootProfile)), std::string("mac")); // one of many machines is not one
        bootProfile.mac = "52-54-00-AA-BB-01";
        bootProfile.kernel.sha256 = std::string(64, 'A');
        Netboot::tidy(&bootProfile);
        REQUIRE(Netboot::check(bootProfile).empty());

        bootProfile.agent =
        {
            "updraft.rpm",
            {}
        };

        UPDRAFT_COMPARE(fields(Netboot::check(bootProfile)), std::string("agent.sha256"));
        bootProfile.kind = BootProfile::Kind::Proxmox;
        UPDRAFT_COMPARE(fields(Netboot::check(bootProfile)),
                        std::string("iso.name iso.sha256 agent.name agent.sha256"));
        bootProfile.kind = BootProfile::Kind::Windows;

        bootProfile.drivers =
        {
            {
                "netkvm.inf",
                std::string(64, 'a')
            },
            {
                "readme.txt",
                std::string(64, 'a')
            },
            {
                "NETKVM.inf",
                "1"
            }
        };

        UPDRAFT_COMPARE(
            fields(Netboot::check(bootProfile)),
            std::string(
                "bcd.name bcd.sha256 boot_sdi.name boot_sdi.sha256 boot_wim.name boot_wim.sha256 agent.name agent.sha256 "
                "drivers.1.name drivers.2.name drivers.2.sha256"));

        // what another system takes stays out of the command, though the form still has it
        REQUIRE(!Netboot::toJson({ { bootProfile } })[0].contains("kernel"));
        bootProfile.kind = BootProfile::Kind::Debian;

        const BootProfile used = Netboot::onlyUsed(bootProfile);

        REQUIRE(used.drivers.empty());
        UPDRAFT_COMPARE(used.kernel.name, bootProfile.kernel.name);

        Netboot two
        {
            {
                profile("52:54:00:aa:bb:01", "a"),
                profile("52:54:00:aa:bb:01", "a")
            }
        };

        UPDRAFT_COMPARE(fields(Netboot::check(two, 1)), std::string("mac hostname"));
        two.profiles[1] = profile("52:54:00:aa:bb:02", "b");
        two.profiles[0].config = two.profiles[1].config = std::string(20 * 1024, 'x');
        UPDRAFT_COMPARE(fields(Netboot::check(two, 0)), std::string("config"));

        for (const auto kind : Netboot::kinds())
        {
            REQUIRE(Netboot::kindFromName(Netboot::kindName(kind)) == kind);
        }

        UPDRAFT_COMPARE(Netboot::archs().size(), std::size_t(2));
        REQUIRE(fleet::GuestTools::hypervisors().front() == BootProfile::Hypervisor::None);

        // a file it writes is one it reads
        two.profiles[0].config = "x";

        Netboot back;
        std::string why;

        REQUIRE_MESSAGE(ProfilesFile::parse(ProfilesFile::text(two), ".", &back, &why), why);
        UPDRAFT_COMPARE(Netboot::toJson(back).dump(), Netboot::toJson(two).dump());
    }

    void placeholdersAreKnownOrNamed()
    {
        using fleet::BootPlaceholders;

        for (const auto kind : Netboot::kinds())
        {
            const auto example = ProfilesFile::example(Netboot::kindName(kind));

            REQUIRE_MESSAGE(BootPlaceholders::unknown(kind, example.config).empty(), Netboot::kindName(kind));
            REQUIRE_MESSAGE(BootPlaceholders::callsBack(kind, example.config), Netboot::kindName(kind));
        }

        using K = BootProfile::Kind;

        UPDRAFT_COMPARE(
            BootPlaceholders::unknown(K::Debian, "{{hostnme}} {{hostname}} {{disk}} {{hostnme}} {{a\nb}} {{}} {{open"),
            (std::vector<std::string>{ "hostnme", "disk" }));
        REQUIRE(BootPlaceholders::unknown(K::Windows, "{{disk}}").empty());
        REQUIRE(!BootPlaceholders::callsBack(K::Debian, "{{first_boot_url}}")); // Proxmox's own
    }

    void aVirtualMachineIsCheckedFieldByField()
    {
        const auto fields = [](const fleet::FieldProblems& all)
        {
            std::string out;

            for (const auto& p : all)
            {
                out += (out.empty() ? "" : " ") + p.field;
            }

            return out;
        };

        VmEntry entry;

        UPDRAFT_COMPARE(fields(Vms::check(entry)), std::string("name hypervisor template mac network"));

        entry =
        {
            VmEntry::Op::Create,
            "lab01",
            {},
            "proxmox",
            {},
            {},
            fleet::VmSpec{},
            "bc:24:11:12:34:56",
            "lab",
            "disk",
            true
        };

        REQUIRE(Vms::check(entry).empty());
        entry.boot = "ipxe-disk";
        entry.spec = fleet::VmSpec{ "", 0, 100, 3, "windows" };
        UPDRAFT_COMPARE(fields(Vms::check(entry)),
                        std::string("spec.arch spec.cpus spec.memory_mib spec.disk_gib boot"));
        entry.spec = fleet::VmSpec{ "arm64", 2, 2048, 64, "windows" };
        entry.boot = "disk";
        UPDRAFT_COMPARE(fields(Vms::check(entry)), std::string("spec.arch spec.memory_mib"));
        entry.spec.reset();
        entry.templateName = "base";

        for (const std::string& hv : Vms::hypervisors())
        {
            // the first way to start it is one that is taken
            entry.hypervisor = hv;
            entry.mac = "00:50:56:00:12:34";
            entry.boot = Vms::bootsFor(hv, true).front();
            REQUIRE_MESSAGE(Vms::check(entry).empty(), hv);
        }

        entry = {};
        entry.op = VmEntry::Op::Revert;
        entry.name = "lab01";
        UPDRAFT_COMPARE(fields(Vms::check(entry)), std::string("snapshot"));
        entry.snapshot = "s1";
        UPDRAFT_COMPARE(fields(Vms::check(Vms{ { entry, entry } }, 0)), std::string("name"));
        UPDRAFT_COMPARE(Vms::ops().size(), std::size_t(16));
        REQUIRE((Vms::isBuildName("build-linux-0123456789ab") && !Vms::isBuildName("build-linux-0123456789aX") &&
                 !Vms::isBuildName("build-0123456789ab") && !Vms::isBuildName("build-server")));

        Vms back;
        std::string why;

        REQUIRE_MESSAGE(fleet::VmsFile::parse(fleet::VmsFile::text(Vms{ { entry } }), &back, &why), why);
        UPDRAFT_COMPARE(back.vms[0].snapshot, std::string("s1"));
        REQUIRE(!fleet::VmsFile::parse("{", &back, &why));
        REQUIRE(!fleet::VmsFile::parse(R"({"vms":[]})", &back, &why));
    }

    // windows: WinPE's three files instead of a kernel, its drivers and guest tools; the starter matches the
    // hypervisor's network card and the architecture, and nothing of Linux's is taken.
    void windowsProfilesBootWinPe()
    {
        const auto parse = [](const std::string& json, std::string* why)
        {
            Netboot netboot;

            return ProfilesFile::parse(json, ".", &netboot, why) ? std::optional(netboot) : std::nullopt;
        };

        std::string why;
        const auto qemu = ProfilesFile::example("windows", "arm64", "qemu");
        const auto parsed = parse(base::Text::replaceAll(qemu.profiles, "@lab01.autounattend.xml", "x"), &why);

        REQUIRE_MESSAGE(parsed, why);

        const BootProfile& profile = parsed->profiles[0];

        REQUIRE(profile.windows());
        UPDRAFT_COMPARE(profile.bootWim.name, std::string("win11-24h2-arm64-boot.wim"));
        UPDRAFT_COMPARE(profile.drivers.size(), std::size_t(5));
        UPDRAFT_COMPARE(profile.drivers[0].name, std::string("netkvm.inf"));
        UPDRAFT_COMPARE(profile.tools.name, std::string("updraft-tools-arm64-qemu.zip"));
        REQUIRE(profile.kernel.empty());
        REQUIRE(profile.initrd.empty());

        Netboot back;

        REQUIRE_MESSAGE(Netboot::read(Netboot::toJson(*parsed), &back, &why), why);
        UPDRAFT_COMPARE(Netboot::toJson(back).dump(), Netboot::toJson(*parsed).dump());

        for (const char* placeholder :
             { "{{disk}}", "{{hostname}}", "{{guest_tools}}", "{{agent_install}}", "{{done_url}}", "REPLACE-ME" })
        {
            REQUIRE_MESSAGE(base::Text::contains(qemu.config, placeholder), placeholder);
        }

        REQUIRE(base::Text::contains(qemu.config, "processorArchitecture=\"arm64\""));

        const auto amd = ProfilesFile::example("windows", "amd64", "vmware");

        REQUIRE(!base::Text::contains(amd.config, "\"arm64\""));
        REQUIRE(base::Text::contains(amd.profiles, "vmxnet3.inf"));
        REQUIRE(base::Text::contains(amd.profiles, "win11-24h2-amd64-boot.wim"));
        REQUIRE(!base::Text::contains(ProfilesFile::example("windows").profiles,
                                      "drivers")); // no hypervisor, no driver to guess

        // what windows refuses, and what Linux kinds refuse of windows
        const std::string good = base::Text::replaceAll(qemu.profiles, "@lab01.autounattend.xml", "x");
        const std::string zeros(64, '0');

        const auto file = [&](const std::string& name)
        {
            return "{\"name\":\"" + name + "\",\"sha256\":\"" + zeros + "\"}";
        };

        const std::vector<std::pair<std::string, std::string>> bad =
        {
            {
                base::Text::replaceAll(good, "\"kind\": \"windows\"", "\"kind\": \"windows\", \"kernel\": " + file("k")),
                "kernel is not used by windows"
            },
            {
                base::Text::replaceAll(good, "\"boot_wim\"", "\"boot_wimx\""),
                "windows needs bcd, boot_sdi and boot_wim"
            },
            {
                base::Text::replaceAll(good, "netkvm.cat", "readme.txt"),
                "drivers must list"
            },
            {
                base::Text::replaceAll(good, "netkvm.cat", "netkvm.INF"),
                "drivers must list"
            }, // two names WinPE sees as one
            {
                base::Text::replaceAll(good, "updraft-tools-arm64-qemu.zip", "tools.exe"),
                "tools must name a .zip"
            },
            {
                base::Text::replaceAll(good, "\"kind\": \"windows\"",
                                       "\"kind\": \"windows\", \"agent\": " + file("updraft-agent.deb")),
                "agent's .zip"
            },
            {
                base::Text::replaceAll(ProfilesFile::example("debian").profiles, "\"kind\": \"debian\"",
                                       "\"kind\": \"debian\", \"bcd\": " + file("b")),
                "bcd is for windows only"
            },
        };

        for (const auto& [json, reason] : bad)
        {
            REQUIRE_MESSAGE(!parse(base::Text::replaceAll(json, "@lab01.preseed", "x"), &why), json);
            REQUIRE_MESSAGE(base::Text::contains(why, reason), why);
        }

        REQUIRE(Netboot::agentPackage("updraft-agent-windows-arm64.zip", BootProfile::Kind::Windows));
        REQUIRE(Netboot::agentPackage("UpdraftAgent-0.1.0-windows-arm64.msi", BootProfile::Kind::Windows));
        REQUIRE(!Netboot::agentPackage("UpdraftAgent.msi")); // not for Linux
        REQUIRE(!Netboot::agentPackage("UpdraftSetup.exe", BootProfile::Kind::Windows));
        REQUIRE(!Netboot::agentPackage("updraft-agent.zip"));
        REQUIRE(Netboot::driverFile("vmxnet3.SYS"));
        REQUIRE(!Netboot::driverFile("x.ps1"));
        REQUIRE(!Netboot::driverFile("../a.inf"));
    }

    void aRuleCarriesAdvice()
    {
        const auto with = [](const base::Json& notice)
        {
            return base::Json()
                .set("id", "r")
                .set("title", "T")
                .set("fact", "disk.free_gb")
                .set("op", "ge")
                .set("value", 1)
                .set("notice", notice);
        };

        for (const char* good : { "", "Empty the bin.", "Leere den M\xC3\xBCll." })
        {
            const auto one = fromQ(with(good));

            REQUIRE((one && one->notice && *one->notice == good));
            UPDRAFT_COMPARE(toQ(*one)["notice"].asString(), std::string(good));
        }

        for (const base::Json& bad :
             { base::Json(5), base::Json("a\nb"), base::Json(std::string(201, 'x')), base::Json() })
        {
            REQUIRE(!fromQ(with(bad)));
        }

        REQUIRE(
            !fromQ(*base::Json::parse(R"({"id":"r","title":"T","fact":"disk.free_gb","op":"ge","value":1})"))->notice);
    }
};

UPDRAFT_CASE(TstFleetLib, presenceUsesIntervalMultiples)
UPDRAFT_CASE(TstFleetLib, ruleParserRefusesBadRules)
UPDRAFT_CASE(TstFleetLib, ruleRoundTripsThroughJson)
UPDRAFT_CASE(TstFleetLib, aRuleCarriesAFix)
UPDRAFT_CASE(TstFleetLib, aFixCanBeAPackagesOperation)
UPDRAFT_CASE(TstFleetLib, versionRuleComparesSemver)
UPDRAFT_CASE(TstFleetLib, missingFactIsUnknownNotPass)
UPDRAFT_CASE(TstFleetLib, numericAndBoolComparisons)
UPDRAFT_CASE(TstFleetLib, presentAndAbsent)
UPDRAFT_CASE(TstFleetLib, hostGroupScopeAndPassRate)
UPDRAFT_CASE(TstFleetLib, commandCodecRoundTrips)
UPDRAFT_CASE(TstFleetLib, anApprovedCommandCarriesTheAcceptedLicence)
UPDRAFT_CASE(TstFleetLib, commandCodecRefusesBadCommands)
UPDRAFT_CASE(TstFleetLib, targetingByMachineGroupAndAll)
UPDRAFT_CASE(TstFleetLib, approvedCommandVerifies)
UPDRAFT_CASE(TstFleetLib, aSentCommandIsReadAndMadeAnew)
UPDRAFT_CASE(TstFleetLib, wrongKeyOrTamperedPayloadIsRefused)
UPDRAFT_CASE(TstFleetLib, expiredReplayedFutureAndForeignCommandsAreRefused)
UPDRAFT_CASE(TstFleetLib, malformedEnvelopesAreRefusedWithoutCrashing)
UPDRAFT_CASE(TstFleetLib, runScriptRoundTrips)
UPDRAFT_CASE(TstFleetLib, runScriptRefusesBadScripts)
UPDRAFT_CASE(TstFleetLib, builderMakesScriptCommands)
UPDRAFT_CASE(TstFleetLib, fetchRoundTripsAndIsApproved)
UPDRAFT_CASE(TstFleetLib, fetchRefusesBadFiles)
UPDRAFT_CASE(TstFleetLib, builderMakesFetchCommands)
UPDRAFT_CASE(TstFleetLib, netbootRoundTripsAndIsApproved)
UPDRAFT_CASE(TstFleetLib, netbootRefusesBadProfiles)
UPDRAFT_CASE(TstFleetLib, netbootProfilesCarryTheGuest)
UPDRAFT_CASE(TstFleetLib, packagesCommandsAreChecked)
UPDRAFT_CASE(TstFleetLib, builderMakesNetbootCommands)
UPDRAFT_CASE(TstFleetLib, profilesFilesReadAnswerFilesNextToThem)
UPDRAFT_CASE(TstFleetLib, windowsProfilesBootWinPe)
UPDRAFT_CASE(TstFleetLib, aProfileIsCheckedFieldByField)
UPDRAFT_CASE(TstFleetLib, placeholdersAreKnownOrNamed)
UPDRAFT_CASE(TstFleetLib, aVirtualMachineIsCheckedFieldByField)
UPDRAFT_CASE(TstFleetLib, exceptionsHaveAReasonAndAnEnd)
UPDRAFT_CASE(TstFleetLib, wakeCommandsAreChecked)
UPDRAFT_CASE(TstFleetLib, jobCommandsAreChecked)
UPDRAFT_CASE(TstFleetLib, aRuleCarriesAdvice)
