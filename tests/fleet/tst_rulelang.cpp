// The rule language: strict parsing with positions, the type/operator matrix from the schema, printing that round-trips,
// evaluation of and/or/not with Unknown, and the generated reference doc staying in step with the schema.
#include "updraft/fleet/RuleCompletion.h"
#include "updraft/fleet/RuleEngine.h"
#include "updraft/fleet/RuleLanguage.h"
#include "updraft/fleet/RuleSchema.h"

#include "Test.h"
#include "ContainerOps.h"
#include "Files.h"
#include "JsonOps.h"
#include "TextOps.h"
#include "Utility.h"
#include "updraft/base/Text.h"
#include <algorithm>
#include <cassert>
#include <iterator>
#include <map>
#include <string>
#include <vector>

using namespace updraft::fleet;

// Qt-side helpers for the std rule API.
[[maybe_unused]] static updraft::base::Json F(const ::updraft::test::JsonMap& m)
{
    return ::updraft::base::Json(m);
}

[[maybe_unused]] static std::optional<updraft::fleet::ComplianceRule> fromQ(const ::updraft::base::Json& o,
                                                                            std::string* why = nullptr)
{
    std::string w;
    auto r = updraft::fleet::RuleParser::fromJson(o, &w);

    if (why)
    {
        *why = w;
    }

    return r;
}

[[maybe_unused]] static ::updraft::base::Json toQ(const updraft::fleet::ComplianceRule& r)
{
    return updraft::fleet::RuleParser::toJson(r);
}

// The test speaks Qt; these wrap the std rule-language API (UTF-8 text, UTF-16 positions) without changing what it checks.
struct Diag
{
    int offset = 0, length = 0, line = 1, column = 1;
    std::string message;
};

struct Tok
{
    Token::Kind kind;
    int offset, length;
    std::string text;
};

struct Parsed
{
    std::vector<ComplianceRule> rules;
    std::vector<Diag> errors;

    bool ok() const { return errors.empty(); }
};

struct Compl
{
    std::vector<std::string> items;
    int prefixLength = 0;
};

class Lang
{
public:
    static Diag diag(const Diagnostic& d) { return { d.offset, d.length, d.line, d.column, d.message }; }

    static Parsed parse(const std::string& t)
    {
        const auto r = RuleLanguage::parse(t);
        Parsed p;
        p.rules = std::vector<ComplianceRule>(r.rules.begin(), r.rules.end());

        for (const Diagnostic& d : r.errors)
        {
            ::updraft::test::ListOps::append(p.errors, { diag(d) });
        }

        return p;
    }

    static std::vector<Tok> tokenize(const std::string& t)
    {
        std::vector<Tok> out;

        for (const Token& k : RuleLanguage::tokenize(t))
        {
            ::updraft::test::ListOps::append(out,
            {
                Tok
                {
                k.kind,
                k.offset,
                k.length,
                k.text
                }
            });
        }

        return out;
    }

    static std::string print(const std::vector<ComplianceRule>& rules, std::vector<std::string>* unwritable = nullptr)
    {
        std::vector<std::string> skipped;
        const std::string s = RuleLanguage::print(std::vector<ComplianceRule>(rules.begin(), rules.end()), &skipped);

        if (unwritable)
        {
            for (const auto& id : skipped)
            {
                ::updraft::test::ListOps::append(*unwritable, { id });
            }
        }

        return s;
    }

    static std::optional<std::string> printRule(const ComplianceRule& r)
    {
        const auto s = RuleLanguage::printRule(r);
        return s ? std::optional<std::string>(*s) : std::nullopt;
    }

    static Compl complete(const std::string& before)
    {
        const Completion c = RuleCompletion::at(before);
        Compl out;

        for (const auto& i : c.items)
        {
            ::updraft::test::ListOps::append(out.items, { i });
        }

        out.prefixLength = c.prefixLength;
        return out;
    }

    static std::string markdown() { return RuleSchema::markdown(); }

    static std::vector<std::string> keywords()
    {
        std::vector<std::string> l;

        for (const auto& k : RuleSchema::keywords())
        {
            ::updraft::test::ListOps::append(l, { k });
        }

        return l;
    }

    static bool allows(FieldType t, const std::string& op) { return RuleSchema::allows(t, op); }
};

namespace
{

::updraft::base::Json json(const std::string& text)
{
    const auto r = Lang::parse(text);
    return r.rules.size() == 1
               ? toQ(r.rules.front())
               : ::updraft::test::JsonOps::object(
                     { { "error", r.errors.empty() ? std::string("not one rule") : r.errors.front().message } });
}

Diag firstError(const std::string& text)
{
    const auto r = Lang::parse(text);
    return r.errors.empty() ? Diag{ -1, 0, 0, 0, "no error" } : r.errors.front();
}

}

class TstRuleLang
{
public:
    void parsesEachFieldTypeIntoTheSameJsonTheFormUses()
    {
        UPDRAFT_COMPARE(json("rule disk \"10 GB free\": disk.free >= 10 GB"),
                        (::updraft::test::JsonOps::object(
                        {
                            { "id", "disk" },
                            { "title", "10 GB free" },
                            { "fact", "disk.free_gb" },
                            { "op", "ge" },
                            { "value", 10.0 }
                        })));
        UPDRAFT_COMPARE(json("rule d: disk.free < 512 MB")["value"].asNumber(), 0.5);
        UPDRAFT_COMPARE(json("rule d: disk.free > 1 TB")["value"].asNumber(), 1024.0);
        UPDRAFT_COMPARE(json("rule d: disk.free > 10GB")["value"].asNumber(), 10.0);      // unit may touch the number
        UPDRAFT_COMPARE(json("rule u: agent.uptime > 1 d")["value"].asNumber(), 86400.0); // reported in seconds
        UPDRAFT_COMPARE(json("rule c: agent.check_interval <= 2 h")["value"].asNumber(), 120.0); // reported in minutes
        UPDRAFT_COMPARE(json("rule v: agent.version >= 1.2.0")["op"].asString(), std::string("version_ge"));
        UPDRAFT_COMPARE(json("rule v: agent.version > 1.2.0-beta.1")["op"].asString(), std::string("version_gt"));
        UPDRAFT_COMPARE(json("rule v: agent.version <= 1.2.0")["op"].asString(), std::string("version_le"));
        UPDRAFT_COMPARE(json("rule v: product.acme-app.installed < 2.0.0")["fact"].asString(),
                        std::string("product.acme-app.installed"));
        UPDRAFT_COMPARE(json("rule t: os.version contains \"macOS\"")["op"].asString(), std::string("contains"));
        UPDRAFT_COMPARE(json("rule t: machine.platform == \"macos-arm64\"")["fact"].asString(),
                        std::string("platform"));
        UPDRAFT_COMPARE(json("rule n: reports.queued < 50")["value"].asNumber(), 50.0);
        UPDRAFT_COMPARE(json("rule e: product.acme.ready exists")["op"].asString(), std::string("present"));
        UPDRAFT_COMPARE(json("rule e: os.kernel missing")["op"].asString(), std::string("absent"));
        UPDRAFT_COMPARE(json("rule g \"Lab\" for group \"lab\": disk.free > 1 GB")["host_group"].asString(),
                        std::string("lab"));
        UPDRAFT_COMPARE(json("# comment\nrule c: disk.free > 1 GB  # trailing\n")["id"].asString(), std::string("c"));
    }

    void combinatorsBuildOneTreeWithUsualPrecedence()
    {
        const ::updraft::base::Json o =
            json("rule r: disk.free > 1 GB and agent.version >= 1.0.0 or not os.kernel exists");
        const ::updraft::base::Json any = o["expr"]["any"];
        UPDRAFT_COMPARE(any.size(), 2);
        UPDRAFT_COMPARE(any[0]["all"].size(), 2); // and binds tighter than or
        REQUIRE(any[1].contains("not"));
        const ::updraft::base::Json p =
            json("rule r: disk.free > 1 GB and (agent.version >= 1.0.0 or os.kernel exists)");
        REQUIRE(p["expr"]["all"][1].contains("any"));
    }

    void everyFieldAcceptsExactlyItsOperators()
    {
        const std::vector<std::string> all{ "==", "!=", "<", "<=", ">", ">=", "contains", "startswith" };

        const std::map<FieldType, std::string> sample
        {
            {
                FieldType::Text,
                "\"x\""
            },
            {
                FieldType::Number,
                "1"
            },
            {
                FieldType::Bool,
                "true"
            },
            {
                FieldType::Version,
                "1.0.0"
            },
            {
                FieldType::Size,
                "1 GB"
            },
            {
                FieldType::Duration,
                "1 s"
            },
            {
                FieldType::Package,
                "\"1.0-1\""
            }
        };

        int checked = 0;

        for (const ObjectDef& o : RuleSchema::objects())
        {
            for (const FieldDef& f : o.fields)
            {
                const std::string path =
                    o.keyed ? ::updraft::base::Text::qtArg(::updraft::base::Text::qtArg(std::string("%1.x.%2"), o.name),
                                                           f.name)
                            : ::updraft::base::Text::qtArg(::updraft::base::Text::qtArg(std::string("%1.%2"), o.name),
                                                           f.name);

                for (const std::string& op : all)
                {
                    const auto r = Lang::parse(::updraft::base::Text::qtArg(
                        ::updraft::base::Text::qtArg(
                            ::updraft::base::Text::qtArg(std::string("rule r: %1 %2 %3"), path), op),
                        f.choices.empty() ? ::updraft::test::MapOps::value(sample, f.type)
                                          : '"' + f.choices.front() + '"'));
                    UPDRAFT_COMPARE(r.ok(), Lang::allows(f.type, op));

                    if (!r.ok())
                    {
                        REQUIRE_MESSAGE(::updraft::base::Text::contains(r.errors.front().message, "does not apply"),
                                        (path + " " + op + ": " + r.errors.front().message).c_str());
                    }

                    ++checked;
                }

                REQUIRE(Lang::parse(::updraft::base::Text::qtArg(std::string("rule r: %1 exists"), path)).ok());
                REQUIRE(Lang::parse(::updraft::base::Text::qtArg(std::string("rule r: %1 missing"), path)).ok());
            }
        }

        REQUIRE(checked > 60);
    }

    void errorsNameTheProblemAndWhereItIs()
    {
        struct Case
        {
            std::string text;
            int line, column;
            std::string needle;
        };

        const std::vector<Case> cases =
        {
            {
                "rule r: dsk.free > 1 GB",
                1,
                9,
                "did you mean 'disk'"
            },
            {
                "rule r: disk.fre > 1 GB",
                1,
                9,
                "did you mean 'free'"
            },
            {
                "rule r: disk > 1 GB",
                1,
                9,
                "is not a field"
            },
            {
                "rule r: product.free > 1",
                1,
                9,
                "needs a name"
            },
            {
                "rule r: disk.free >= 10",
                1,
                24,
                "expected a unit"
            },
            {
                "rule r: disk.free >= 10 parsecs",
                1,
                25,
                "expected a unit"
            },
            {
                "rule r: disk.free >= \"10 GB\"",
                1,
                22,
                "expected a size such as 10 GB"
            },
            {
                "rule r: os.version > \"a\"",
                1,
                20,
                "does not apply to text"
            },
            {
                "rule r: os.version == 5",
                1,
                23,
                "text is written in quotes"
            },
            {
                "rule r: security.firewall == \"enabled\"",
                1,
                30,
                "expected \"on\" or \"off\""
            },
            {
                "rule r: security.firewall == \"unknown\"",
                1,
                30,
                "expected \"on\" or \"off\""
            },
            {
                "rule r: security.firewall == on",
                1,
                30,
                "expected \"on\" or \"off\""
            },
            {
                "rule r: security.firewall contains \"on\"",
                1,
                27,
                "does not apply to choice"
            },
            {
                "rule r: agent.version >= 1.2",
                1,
                26,
                "expected a version like 1.2.0"
            },
            {
                "rule r: agent.version >= v1.2.0",
                1,
                26,
                "expected a version"
            },
            {
                "rule r: agent.version = 1.2.0",
                1,
                23,
                "use == to compare"
            },
            {
                "rule r: agent.version != 1.2.0 &",
                1,
                32,
                "unexpected character"
            },
            {
                "rule r: disk.free > 1 GB and",
                1,
                29,
                "expected a field"
            },
            {
                "rule r: (disk.free > 1 GB",
                1,
                26,
                "expected ')'"
            },
            {
                "rule r: disk.free > 1 GB )",
                1,
                26,
                "expected 'and', 'or'"
            },
            {
                "rule r disk.free > 1 GB",
                1,
                8,
                "expected ':'"
            },
            {
                "rule: disk.free > 1 GB",
                1,
                5,
                "needs an id"
            },
            {
                "rule R: disk.free > 1 GB",
                1,
                6,
                "needs an id"
            },
            {
                "rule r \"\": disk.free > 1 GB",
                1,
                8,
                "title"
            },
            {
                "rule r \"a: disk.free > 1 GB",
                1,
                8,
                "closing quote"
            },
            {
                "rule r for lab: disk.free > 1 GB",
                1,
                12,
                "expected 'group'"
            },
            {
                "rule r: os.version contains \"\"",
                1,
                29,
                "needs some text"
            },
            {
                "disk.free > 1 GB",
                1,
                1,
                "expected 'rule'"
            },
            {
                "rule a: disk.free > 1 GB\nrule a: disk.free > 2 GB",
                2,
                6,
                "already a rule 'a'"
            },
            {
                "rule a: disk.free > 1 GB\nrule b: disk.free >",
                2,
                20,
                "expected a size"
            },
            {
                "rule r: agent.uptime > 1 GB",
                1,
                26,
                "expected a unit (s, m, h, d)"
            },
            {
                "rule r: disk.free > 1 GB and not",
                1,
                33,
                "expected a field"
            },
        };

        for (const Case& c : cases)
        {
            const Diag d = firstError(c.text);
            REQUIRE_MESSAGE(d.offset >= 0, ("no error for: " + c.text).c_str());
            REQUIRE_MESSAGE(::updraft::base::Text::contains(d.message, c.needle),
                            (c.text + " -> " + d.message).c_str());
            UPDRAFT_COMPARE(d.line, c.line);
            REQUIRE_MESSAGE(
                d.column == c.column,
                (::updraft::base::Text::qtArg(
                     ::updraft::base::Text::qtArg(
                         ::updraft::base::Text::qtArg(
                             ::updraft::base::Text::qtArg(std::string("%1 -> column %2, wanted %3 (%4)"), c.text),
                             std::to_string(d.column)),
                         std::to_string(c.column)),
                     d.message))
                    .c_str());
        }
    }

    void allOrNothingAndEveryBadRuleIsReported()
    {
        const auto r = Lang::parse(
            "rule a: disk.free > 1 GB\nrule b: disk.fre > 1 GB\nrule c: nope.x == 1\nrule d: disk.free > 2 GB");
        REQUIRE(!r.ok());
        REQUIRE(r.rules.empty());            // one bad rule withholds the file
        UPDRAFT_COMPARE(r.errors.size(), 2); // but the parser carries on to report the next one
        UPDRAFT_COMPARE(r.errors[0].line, 2);
        UPDRAFT_COMPARE(r.errors[1].line, 3);
        REQUIRE(Lang::parse("").ok());
        REQUIRE(Lang::parse("# nothing here\n").rules.empty());
    }

    void limitsHold()
    {
        REQUIRE(
            !Lang::parse(std::string("rule r: ") + std::string(100, '(') + "disk.free > 1 GB" + std::string(100, ')'))
                 .ok());
        std::string many = "rule r: disk.free > 1 GB";

        for (int i = 0; i < 40; ++i)
        {
            many += " and disk.free > 1 GB";
        }

        UPDRAFT_COMPARE(firstError(many).message, std::string("rule has too many conditions"));
        std::string rules;

        for (int i = 0; i < 201; ++i)
        {
            rules += ::updraft::base::Text::qtArg(std::string("rule r%1: disk.free > 1 GB\n"), std::to_string(i));
        }

        REQUIRE(::updraft::base::Text::contains(firstError(rules).message, "more than 200 rules"));
        REQUIRE(!Lang::parse(std::string(70000, ' ')).ok());
        REQUIRE(!Lang::parse(
                     ::updraft::base::Text::qtArg(std::string("rule r: os.version == \"%1\""), std::string(201, 'a')))
                     .ok());
    }

    void printingRoundTripsThroughTheParser()
    {
        const std::vector<std::string> texts =
        {
            "rule disk \"10 GB free\": disk.free >= 10 GB", "rule half: disk.free > 512 MB",
            "rule up: agent.uptime >= 1 d", "rule up2: agent.uptime < 90 s", "rule iv: agent.check_interval <= 90 m",
            "rule v \"Agent is current\" for group \"lab\": agent.version >= 1.2.0 and not os.kernel startswith \"20.\"",
            "rule o: (disk.free > 1 GB or reports.queued < 5) and product.acme-app.installed >= 2.0.0-rc.1",
            "rule q: os.version == \"a \\\"quoted\\\" \\\\ name\"", "rule n: not not product.x.ready exists",
            "rule p: security.firewall == \"on\" and os.reboot_pending != \"yes\" and os.last_boot <= 30 d and os.updates_pending == 0",
            "rule x: not (disk.free > 1 GB and os.kernel missing)",
        };

        for (const std::string& t : texts)
        {
            const auto first = Lang::parse(t);
            REQUIRE_MESSAGE(first.ok(),
                            (t + ": " + (first.errors.empty() ? std::string() : first.errors.front().message)).c_str());
            const std::string printed = Lang::print(first.rules);
            UPDRAFT_COMPARE(::updraft::base::Text::trimmed(printed), t); // canonical text prints as itself
            const auto again = Lang::parse(printed);
            REQUIRE(again.ok());
            UPDRAFT_COMPARE(toQ(again.rules.front()), toQ(first.rules.front()));
        }

        // JSON -> text -> JSON for a rule the form made
        std::string why;
        const auto form =
            fromQ(::updraft::test::JsonOps::object(
                      { { "id", "f" }, { "title", "F" }, { "fact", "disk.free_gb" }, { "op", "ge" }, { "value", 10 } }),
                  &why);
        REQUIRE_MESSAGE(form, (why).c_str());
        const auto back = Lang::parse(*Lang::printRule(*form));
        REQUIRE(back.ok());
        UPDRAFT_COMPARE(toQ(back.rules.front())["value"].asNumber(), 10.0);
        // a rule about a fact the language has no name for stays JSON-only
        const auto odd = fromQ(::updraft::test::JsonOps::object(
            { { "id", "o" }, { "title", "O" }, { "fact", "custom.thing" }, { "op", "eq" }, { "value", "x" } }));
        REQUIRE(odd);
        REQUIRE(!Lang::printRule(*odd));
        std::vector<std::string> skipped;
        Lang::print({ *odd }, &skipped);
        UPDRAFT_COMPARE(skipped, std::vector<std::string>{ "o" });
    }

    void mutatedTextNeverCrashesAndAcceptedTextAlwaysRoundTrips()
    {
        const std::string seed =
            "rule a \"T\" for group \"lab\": disk.free >= 10 GB and (agent.version < 2.0.0 or not os.version contains \"x\")\n# c\nrule b: product.p.ready exists";
        const std::string alphabet = "ab1.:\"()<>=! #\n-_GBdsmxX\\";
        ::updraft::test::Random rng(1234);
        int accepted = 0;

        for (int i = 0; i < 4000; ++i)
        {
            std::string t = seed;

            for (int k = rng.bounded(1, 4); k > 0; --k)
            {
                const int at = rng.bounded(int(std::ssize(t) + 1));
                switch (rng.bounded(3))
                {
                case 0:
                    t.insert(at, 1, alphabet[rng.bounded(alphabet.size())]);
                    break;
                case 1:
                    if (at < std::ssize(t))
                    {
                        t.erase(at, 1);
                    }

                    break;
                default:
                    if (at < std::ssize(t))
                    {
                        t[at] = alphabet[rng.bounded(alphabet.size())];
                    }

                    break;
                }
            }

            const auto r = Lang::parse(t);

            for (const Diag& d : r.errors)
            {
                REQUIRE((d.offset >= 0 && d.offset <= std::ssize(t)));
                REQUIRE((d.line >= 1 && d.column >= 1));
            }

            if (!r.ok())
            {
                REQUIRE(r.rules.empty());
                continue;
            }

            ++accepted;
            const auto again = Lang::parse(Lang::print(r.rules));
            REQUIRE_MESSAGE(again.ok(), (t).c_str());
            UPDRAFT_COMPARE(again.rules.size(), r.rules.size());

            for (int j = 0; j < std::ssize(r.rules); ++j)
            {
                UPDRAFT_COMPARE(toQ(again.rules[j]), toQ(r.rules[j]));
            }
        }

        REQUIRE(accepted > 20); // the mutations do reach valid text, so the round-trip check ran
    }

    void evaluationUsesThreeValuedLogic()
    {
        const auto rule = [](const std::string& text)
        {
            const auto r = Lang::parse(text);
            assert(r.ok());
            return r.rules.front();
        };

        const ::updraft::test::JsonMap facts
        {
            {
                "disk.free_gb",
                3.0
            },
            {
                "agent.version",
                "1.4.0"
            },
            {
                "os.version",
                "macOS 27.2"
            }
        };

        const auto verdict = [&](const std::string& text)
        {
            return RuleEngine::evaluate(rule(text), F(facts), {}).verdict;
        };

        UPDRAFT_COMPARE(verdict("rule r: disk.free >= 10 GB"), Verdict::Fail);
        UPDRAFT_COMPARE(verdict("rule r: disk.free >= 1 GB and agent.version >= 1.4.0"), Verdict::Pass);
        UPDRAFT_COMPARE(verdict("rule r: disk.free >= 10 GB or agent.version >= 1.4.0"), Verdict::Pass);
        UPDRAFT_COMPARE(verdict("rule r: not disk.free >= 10 GB"), Verdict::Pass);
        UPDRAFT_COMPARE(verdict("rule r: agent.version > 1.4.0"), Verdict::Fail);
        UPDRAFT_COMPARE(verdict("rule r: agent.version <= 1.4.0"), Verdict::Pass);
        UPDRAFT_COMPARE(verdict("rule r: os.version contains \"macos\""), Verdict::Pass); // text search ignores case
        UPDRAFT_COMPARE(verdict("rule r: os.version startswith \"Windows\""), Verdict::Fail);
        UPDRAFT_COMPARE(verdict("rule r: os.kernel == \"x\""), Verdict::Unknown); // never reported
        UPDRAFT_COMPARE(verdict("rule r: os.kernel == \"x\" and disk.free >= 10 GB"),
                        Verdict::Fail); // a Fail decides "and"
        UPDRAFT_COMPARE(verdict("rule r: os.kernel == \"x\" and disk.free >= 1 GB"), Verdict::Unknown);
        UPDRAFT_COMPARE(verdict("rule r: os.kernel == \"x\" or disk.free >= 1 GB"),
                        Verdict::Pass); // a Pass decides "or"
        UPDRAFT_COMPARE(verdict("rule r: os.kernel == \"x\" or disk.free >= 10 GB"), Verdict::Unknown);
        UPDRAFT_COMPARE(verdict("rule r: not os.kernel == \"x\""), Verdict::Unknown);
        UPDRAFT_COMPARE(verdict("rule r: os.kernel missing"), Verdict::Pass);
        UPDRAFT_COMPARE(
            RuleEngine::evaluate(rule("rule r for group \"lab\": disk.free >= 1 GB"), F(facts), { "office" }).verdict,
            Verdict::NotApplicable);
        const Finding f =
            RuleEngine::evaluate(rule("rule r: disk.free >= 10 GB and agent.version >= 9.0.0"), F(facts), {});
        REQUIRE((::updraft::base::Text::contains(f.evidence, "disk.free_gb = 3") &&
                 ::updraft::base::Text::contains(f.evidence, "agent.version = 1.4.0")));
    }

    // A fact the agent could not find out is Unknown whatever the rule asks, in the text and in the form's JSON.
    void aFactReportedAsUnknownNeverPasses()
    {
        const auto verdict = [](const std::string& condition, const ::updraft::test::JsonMap& facts)
        {
            const auto r = Lang::parse("rule r: " + condition);
            REQUIRE_MESSAGE(r.ok(), condition.c_str());
            return RuleEngine::evaluate(r.rules.front(), F(facts), {}).verdict;
        };

        const ::updraft::test::JsonMap unknown
        {
            {
                "security.firewall",
                "unknown"
            },
            {
                "security.firewall.reason",
                "permission"
            },
            {
                "os.reboot_pending",
                "unknown"
            },
            {
                "os.updates_pending",
                "unknown"
            },
            {
                "os.last_boot",
                "unknown"
            },
            {
                "disk.free_gb",
                3.0
            },
            {
                "machine.hypervisor",
                "unknown"
            }
        };

        for (const char* c :
        {
            "security.firewall == \"on\"", "security.firewall != \"off\"", "security.firewall == \"off\"",
            "not security.firewall == \"off\"", "security.firewall exists", "security.firewall missing",
            "not security.firewall missing", "os.reboot_pending != \"yes\"", "os.updates_pending == 0",
            "os.updates_pending != 5", "os.updates_pending < 5", "os.updates_pending <= 5", "os.updates_pending > 0",
            "os.updates_pending >= 0", "os.updates_pending exists", "os.last_boot <= 30 d", "os.last_boot > 1 d",
            "os.last_boot != 1 d", "security.firewall != \"off\" and disk.free > 1 GB",
            "security.firewall != \"off\" or disk.free > 5 GB"
        })
        {
            REQUIRE_MESSAGE(verdict(c, unknown) == Verdict::Unknown, c);
        }

        UPDRAFT_COMPARE(verdict("security.firewall != \"off\" and disk.free > 5 GB", unknown), Verdict::Fail);
        UPDRAFT_COMPARE(verdict("machine.hypervisor == \"unknown\"", unknown),
                        Verdict::Pass); // there it is one of the answers
        UPDRAFT_COMPARE(verdict("security.sip != \"off\"", unknown), Verdict::Unknown); // never sent
        UPDRAFT_COMPARE(verdict("security.sip missing", unknown), Verdict::Pass);

        const ::updraft::test::JsonMap known
        {
            {
                "security.firewall",
                "off"
            },
            {
                "os.updates_pending",
                3
            },
            {
                "os.last_boot",
                86400.0 * 10
            },
            {
                "os.reboot_pending",
                "no"
            }
        };

        UPDRAFT_COMPARE(verdict("security.firewall == \"on\"", known), Verdict::Fail);
        UPDRAFT_COMPARE(verdict("security.firewall exists", known), Verdict::Pass);
        UPDRAFT_COMPARE(verdict("os.updates_pending < 5", known), Verdict::Pass);
        UPDRAFT_COMPARE(verdict("os.updates_pending == 0", known), Verdict::Fail);
        UPDRAFT_COMPARE(verdict("os.last_boot <= 30 d", known), Verdict::Pass);
        UPDRAFT_COMPARE(verdict("os.last_boot <= 7 d", known), Verdict::Fail);

        // anything that is not one of a fact's answers counts as unknown, whatever an agent sends
        const std::vector<::updraft::base::Json> odd{ "Unknown", "", "enabled", "ON", true, 1, "on " };
        for (const ::updraft::base::Json& v : odd)
        {
            UPDRAFT_COMPARE(verdict("security.firewall != \"off\"", { { "security.firewall", v } }), Verdict::Unknown);
        }

        UPDRAFT_COMPARE(verdict("os.updates_pending == 0", { { "os.updates_pending", "0" } }), Verdict::Unknown);

        const auto form = fromQ(::updraft::test::JsonOps::object(
        {
            { "id", "f" },
            { "title", "F" },
            { "fact", "security.firewall" },
            { "op", "eq" },
            { "value", "unknown" }
        }));
        REQUIRE(form);
        const Finding f = RuleEngine::evaluate(*form, F(unknown), {});
        UPDRAFT_COMPARE(f.verdict, Verdict::Unknown);
        UPDRAFT_COMPARE(f.evidence, std::string("security.firewall = unknown (permission)"));
        REQUIRE(!Lang::printRule(*form)); // the text form has no such answer
    }

    // examples/rules/security.rules: valid, and each rule passes, fails and stays unknown as its title says.
    void exampleSecurityRules()
    {
        ::updraft::test::File file(std::string(EXAMPLE_RULES_PATH));
        REQUIRE(file.open(::updraft::test::File::ReadOnly));
        const auto r = Lang::parse(std::string(file.readAll()));
        REQUIRE_MESSAGE(r.ok(), (r.errors.empty() ? "" : r.errors.front().message.c_str()));
        UPDRAFT_COMPARE(r.rules.size(), 8);
        const auto count = [&](const ::updraft::test::JsonMap& facts, Verdict v)
        {
            const auto all = RuleEngine::evaluateAll(r.rules, F(facts), {});
            return std::count_if(all.begin(), all.end(),
                                 [&](const Finding& f)
                                 {
                                     return f.verdict == v;
                                 });
        };

        const ::updraft::test::JsonMap goodMac
        {
            {
                "platform",
                "macos-arm64"
            },
            {
                "security.disk_encryption",
                "on"
            },
            {
                "security.firewall",
                "on"
            },
            {
                "security.secure_boot",
                "unknown"
            },
            {
                "security.sip",
                "on"
            },
            {
                "security.gatekeeper",
                "on"
            },
            {
                "os.reboot_pending",
                "unknown"
            },
            {
                "os.updates_pending",
                "unknown"
            },
            {
                "os.last_boot",
                60
            }
        };

        UPDRAFT_COMPARE(count(goodMac, Verdict::Pass), 5);
        UPDRAFT_COMPARE(count(goodMac, Verdict::Unknown), 3); // what macOS agents cannot read

        const ::updraft::test::JsonMap goodLinux
        {
            {
                "platform",
                "linux-x64"
            },
            {
                "security.disk_encryption",
                "on"
            },
            {
                "security.firewall",
                "on"
            },
            {
                "security.secure_boot",
                "on"
            },
            {
                "os.reboot_pending",
                "no"
            },
            {
                "os.updates_pending",
                0
            },
            {
                "os.last_boot",
                60
            }
        };

        UPDRAFT_COMPARE(count(goodLinux, Verdict::Pass), 8);

        const ::updraft::test::JsonMap badLinux
        {
            {
                "platform",
                "linux-x64"
            },
            {
                "security.disk_encryption",
                "off"
            },
            {
                "security.firewall",
                "off"
            },
            {
                "security.secure_boot",
                "off"
            },
            {
                "os.reboot_pending",
                "yes"
            },
            {
                "os.updates_pending",
                12
            },
            {
                "os.last_boot",
                86400.0 * 90
            }
        };

        UPDRAFT_COMPARE(count(badLinux, Verdict::Fail), 6); // the two Mac rules do not concern it
        UPDRAFT_COMPARE(count({ { "platform", "macos-arm64" } }, Verdict::Unknown), 8); // report.posture off
    }

    void jsonFormValidatesTrees()
    {
        const ::updraft::base::Json leaf =
            ::updraft::test::JsonOps::object({ { "fact", "disk.free_gb" }, { "op", "ge" }, { "value", 1 } });
        REQUIRE(fromQ(::updraft::test::JsonOps::object(
            {
                { "id", "t" },
                { "title", "T" },
                {
                    "expr",
                    ::updraft::test::JsonOps::object({ { "all", ::updraft::test::JsonOps::array({ leaf, leaf }) } })
                }
            })));
        REQUIRE(!fromQ(::updraft::test::JsonOps::object(
            {
                { "id", "t" },
                { "title", "T" },
                {
                    "expr", ::updraft::test::JsonOps::object(
                                { { "all", ::updraft::test::JsonOps::array({ leaf }) } })
                }
            }))); // one-armed
        REQUIRE(!fromQ(::updraft::test::JsonOps::object(
            {
                { "id", "t" },
                { "title", "T" },
                {
                    "expr",
                    ::updraft::test::JsonOps::object(
                    {
                        { "all", ::updraft::test::JsonOps::array({ leaf, leaf }) },
                        { "any", ::updraft::test::JsonOps::array({ leaf, leaf }) }
                    })
                }
            })));
        REQUIRE(!fromQ(::updraft::test::JsonOps::object(
            {
                { "id", "t" },
                { "title", "T" },
                {
                    "expr", ::updraft::test::JsonOps::object(
                                { { "fact", "x y" }, { "op", "eq" }, { "value", 1 } })
                }
            }))); // leaf checked too
        REQUIRE(!fromQ(::updraft::test::JsonOps::object(
            { { "id", "t" }, { "title", "T" }, { "fact", "os.version" }, { "op", "contains" }, { "value", "" } })));
        ::updraft::base::Json deep = leaf;

        for (int i = 0; i < 12; ++i)
        {
            deep = ::updraft::test::JsonOps::object({ { "not", deep } });
        }

        REQUIRE(!fromQ(::updraft::test::JsonOps::object({ { "id", "t" }, { "title", "T" }, { "expr", deep } })));
    }

    // Positions after non-ASCII text: the editor highlights and replaces by these, so they must land on the right characters.
    void positionsSurviveNonAsciiText()
    {
        const std::string text = std::string("rule a \"Über 😀 café\": dsk.free >= 1 GB");
        const Diag d = firstError(text);
        UPDRAFT_COMPARE(::updraft::test::TextOps::mid16(text, d.offset, d.length), std::string("dsk.free"));
        UPDRAFT_COMPARE(d.line, 1);
        UPDRAFT_COMPARE(d.column, 24); // UTF-16 units, as the editor counts them: the emoji is two
        const auto tokens = Lang::tokenize(text);
        REQUIRE(tokens.size() > 3);
        UPDRAFT_COMPARE(::updraft::test::TextOps::mid16(text, tokens[2].offset, tokens[2].length),
                        std::string("\"Über 😀 café\""));
        UPDRAFT_COMPARE(tokens[2].text, std::string("Über 😀 café"));
        const std::string partial = std::string("rule a \"Ü😀\": disk.fr");
        const Compl c = Lang::complete(partial);
        UPDRAFT_COMPARE(c.prefixLength, 7);
        UPDRAFT_COMPARE(::updraft::base::Text::rightUtf16(partial, std::size_t(c.prefixLength)),
                        std::string("disk.fr"));
        REQUIRE((std::find(c.items.begin(), c.items.end(), "disk.free") != c.items.end()));
        const std::string second = std::string("rule a \"é\": disk.free >= 1 GB\nrule b \"😀\": x");
        UPDRAFT_COMPARE(firstError(second).line, 2);
        UPDRAFT_COMPARE(firstError(second).column, 14);
    }

    // Digits outside ASCII used to stop the lexer from advancing (an endless loop); they are now an ordinary error.
    // A character outside the BMP is one error spanning both of its UTF-16 units.
    void nonAsciiDigitsAndEmojiAreSingleErrors()
    {
        const std::string digit = std::string("rule a: reports.queued >= \u0663");
        const auto r = Lang::parse(digit);
        UPDRAFT_COMPARE(r.errors.size(), 1);
        UPDRAFT_COMPARE(::updraft::test::TextOps::mid16(digit, r.errors.front().offset, r.errors.front().length),
                        std::string("\u0663"));
        const std::string emoji = std::string("rule a: 😀");
        const auto e = Lang::parse(emoji);
        UPDRAFT_COMPARE(e.errors.size(), 1);
        UPDRAFT_COMPARE(::updraft::test::TextOps::mid16(emoji, e.errors.front().offset, e.errors.front().length),
                        std::string("😀"));
        UPDRAFT_COMPARE(e.errors.front().message, std::string("unexpected character '😀'"));
    }

    void completionFollowsTheGrammarAndTheFieldType()
    {
        const auto at = [](const std::string& t)
        {
            return Lang::complete(t).items;
        };

        UPDRAFT_COMPARE(at(""), std::vector<std::string>{ "rule" });
        REQUIRE((std::find(at("rule r: ").begin(), at("rule r: ").end(), "disk.") != at("rule r: ").end()));
        REQUIRE((std::find(at("rule r: ").begin(), at("rule r: ").end(), "not") != at("rule r: ").end()));
        UPDRAFT_COMPARE(at("rule r: di"), (std::vector<std::string>{ "disk.", "disks." }));
        UPDRAFT_COMPARE(at("rule r: disk."), (std::vector<std::string>{ "disk.free", "disk.used", "disk.total" }));
        UPDRAFT_COMPARE(at("rule r: cpu."), std::vector<std::string>{ "cpu.percent" });
        UPDRAFT_COMPARE(at("rule r: product."), std::vector<std::string>{}); // the product name is free text
        UPDRAFT_COMPARE(
            at("rule r: product.acme."),
            (std::vector<std::string>{ "product.acme.installed", "product.acme.channel", "product.acme.ready" }));
        UPDRAFT_COMPARE(at("rule r: os.version "),
                        (std::vector<std::string>{ "==", "!=", "contains", "startswith", "exists", "missing" }));
        UPDRAFT_COMPARE(at("rule r: disk.free "),
                        (std::vector<std::string>{ "==", "!=", "<", "<=", ">", ">=", "exists", "missing" }));
        UPDRAFT_COMPARE(at("rule r: disk.free >= "), std::vector<std::string>{}); // a number goes here
        UPDRAFT_COMPARE(at("rule r: disk.free >= 10 "), (std::vector<std::string>{ "B", "KB", "MB", "GB", "TB" }));
        UPDRAFT_COMPARE(at("rule r: agent.uptime > 1 "), (std::vector<std::string>{ "s", "m", "h", "d" }));
        UPDRAFT_COMPARE(at("rule r: disk.free >= 10 G"), (std::vector<std::string>{ "GB" }));
        UPDRAFT_COMPARE(at("rule r: disk.free >= 10 GB "), (std::vector<std::string>{ "and", "or", "rule" }));
        UPDRAFT_COMPARE(at("rule r: os.kernel exists a"), (std::vector<std::string>{ "and" }));
        UPDRAFT_COMPARE(at("rule r: disk.free >= 10 GB and "), at("rule r: "));
        UPDRAFT_COMPARE(at("rule r: sec"), std::vector<std::string>{ "security." });
        UPDRAFT_COMPARE(at("rule r: security.s"), (std::vector<std::string>{ "security.secure_boot", "security.sip" }));
        UPDRAFT_COMPARE(at("rule r: security.firewall "),
                        (std::vector<std::string>{ "==", "!=", "exists", "missing" }));
        UPDRAFT_COMPARE(at("rule r: security.firewall == "),
                        (std::vector<std::string>{ "\"on\"", "\"off\"" })); // the answers there are
        UPDRAFT_COMPARE(at("rule r: os.reboot_pending == "), (std::vector<std::string>{ "\"yes\"", "\"no\"" }));
        UPDRAFT_COMPARE(at("rule r: security.firewall == \"on\" "), (std::vector<std::string>{ "and", "or", "rule" }));
        UPDRAFT_COMPARE(at("rule r: os.version == \"x"), std::vector<std::string>{}); // inside a string
        UPDRAFT_COMPARE(at("rule r "), std::vector<std::string>{ "for" });
        UPDRAFT_COMPARE(at("rule r \"t\" for "), std::vector<std::string>{ "group" });
        UPDRAFT_COMPARE(at("rule a: os.kernel exists\nrule b: d"),
                        (std::vector<std::string>{ "disk.", "disks." })); // a second rule starts fresh
        UPDRAFT_COMPARE(Lang::complete("rule r: di").prefixLength, 2);
    }

    // A search condition: one expression to the end, the same tree a rule would get, and nothing else.
    void oneConditionParsesOnItsOwn()
    {
        const auto r =
            updraft::fleet::RuleLanguage::parse("rule r: disk.free < 10 GB and os.reboot_pending == \"yes\"");
        REQUIRE(r.errors.empty());
        const auto c =
            updraft::fleet::RuleLanguage::parseCondition("  disk.free < 10 GB and os.reboot_pending == \"yes\"  ");
        REQUIRE_MESSAGE(c.ok(), c.problem().c_str());
        UPDRAFT_COMPARE(c.expr.dump(), r.rules.at(0).expr.dump());
        REQUIRE(updraft::fleet::RuleLanguage::parseCondition("disk.free < 10 GB").expr.isObject()); // a single leaf

        for (const char* bad :
             {
                 "", "   ", "disk.free", "disk.free < 10", "disk.fre < 10 GB", "disk.free < 10 GB disk.used > 1 GB",
                 "rule r: disk.free < 10 GB", "(disk.free < 10 GB", "disk.free < 10 GB)", "disk.free < 10 GB and"
             })
        {
            const auto b = updraft::fleet::RuleLanguage::parseCondition(bad);
            REQUIRE_MESSAGE((!b.ok() && b.expr.isNull()), bad);
            REQUIRE_MESSAGE(b.problem().starts_with("column "), b.problem().c_str());
        }

        REQUIRE(!updraft::fleet::RuleLanguage::parseCondition(std::string(3000, ' ')).ok());
        const auto at = [](const std::string& text)
        {
            return updraft::fleet::RuleCompletion::inCondition(text).items;
        };

        UPDRAFT_COMPARE(at("di"), (std::vector<std::string>{ "disk.", "disks." }));
        UPDRAFT_COMPARE(at("disk.free < 10 "), (std::vector<std::string>{ "B", "KB", "MB", "GB", "TB" }));
        UPDRAFT_COMPARE(at("disk.free < 10 GB "), (std::vector<std::string>{ "and", "or" })); // no second rule here
    }

    void referenceDocIsGeneratedFromTheSchema()
    {
        ::updraft::test::File f(std::string(RULE_DOC_PATH));
        REQUIRE_MESSAGE(f.open(::updraft::test::File::ReadOnly), "docs/rule-language.md is missing");
        const std::string doc = std::string(f.readAll());
        REQUIRE_MESSAGE(::updraft::base::Text::contains(doc, Lang::markdown()),
                        "docs/rule-language.md is out of date: regenerate its reference table from Lang::markdown()");

        for (const std::string& kw : Lang::keywords())
        {
            REQUIRE_MESSAGE(::updraft::base::Text::contains(doc, '`' + kw + '`'),
                            ("keyword not documented: " + kw).c_str());
        }
    }
};

UPDRAFT_CASE(TstRuleLang, parsesEachFieldTypeIntoTheSameJsonTheFormUses)
UPDRAFT_CASE(TstRuleLang, combinatorsBuildOneTreeWithUsualPrecedence)
UPDRAFT_CASE(TstRuleLang, everyFieldAcceptsExactlyItsOperators)
UPDRAFT_CASE(TstRuleLang, errorsNameTheProblemAndWhereItIs)
UPDRAFT_CASE(TstRuleLang, allOrNothingAndEveryBadRuleIsReported)
UPDRAFT_CASE(TstRuleLang, limitsHold)
UPDRAFT_CASE(TstRuleLang, printingRoundTripsThroughTheParser)
UPDRAFT_CASE(TstRuleLang, mutatedTextNeverCrashesAndAcceptedTextAlwaysRoundTrips)
UPDRAFT_CASE(TstRuleLang, evaluationUsesThreeValuedLogic)
UPDRAFT_CASE(TstRuleLang, aFactReportedAsUnknownNeverPasses)
UPDRAFT_CASE(TstRuleLang, exampleSecurityRules)
UPDRAFT_CASE(TstRuleLang, jsonFormValidatesTrees)
UPDRAFT_CASE(TstRuleLang, positionsSurviveNonAsciiText)
UPDRAFT_CASE(TstRuleLang, nonAsciiDigitsAndEmojiAreSingleErrors)
UPDRAFT_CASE(TstRuleLang, completionFollowsTheGrammarAndTheFieldType)
UPDRAFT_CASE(TstRuleLang, oneConditionParsesOnItsOwn)
UPDRAFT_CASE(TstRuleLang, referenceDocIsGeneratedFromTheSchema)
