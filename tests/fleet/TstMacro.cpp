// The macro parser, and the signed desktop and macro commands.
#include "support/Dir.h"
#include "support/DirIterator.h"
#include "support/File.h"
#include "support/FileInfo.h"
#include "support/Operator.h"
#include "support/Operators.h"
#include "support/Path.h"
#include "support/Perm.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "support/Wait.h"
#include "updraft/base/Crypto.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/CommandContext.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/fleet/DesktopGrant.h"
#include "updraft/fleet/Keys.h"
#include "updraft/fleet/Macro.h"
#include "updraft/fleet/MacroStep.h"
#include "updraft/fleet/RelayTicket.h"
#include "updraft/fleet/SessionProof.h"
#include "updraft/model/DocumentKind.h"
#include "updraft/model/Signature.h"

#include <cmath>
#include <cstdlib>

using namespace updraft;
using namespace updraft::fleet;

namespace
{

const std::string kPlan = R"({"name": "Open the licence page", "display": 0, "repeat": 1, "steps": [
  {"move": [0.5, 0.42], "ms": 200}, {"click": "left", "count": 2}, {"wait": 500}, {"key": "ctrl+shift+p"}, {"text": "licence"},
  {"press": "shift"}, {"scroll": [0, -3]}, {"release": "shift"}, {"drag": [[0.2, 0.2], [0.6, 0.6]], "ms": 400}]})";

std::string refusal(const std::string& steps, const std::string& head = R"("name":"m",)")
{
    std::string why;

    REQUIRE_MESSAGE(!Macro::parse("{" + head + "\"steps\":" + steps + "}", &why), steps);
    return why;
}

DesktopGrant grant(DesktopGrant::Scope scope = DesktopGrant::Scope::View)
{
    DesktopGrant desktopGrant;
    desktopGrant.session = DesktopGrant::newSession();
    desktopGrant.scope = scope;
    desktopGrant.minutes = 20;
    desktopGrant.viewerKey = base::Crypto::randomBytes(32);
    desktopGrant.relay = "wss://fleet.example.com:8445";

    return desktopGrant;
}

}

class TstMacro
{
public:
    void readsThePlansExample()
    {
        std::string why;
        const auto macro = Macro::parse(kPlan, &why);

        REQUIRE_MESSAGE(macro, why);
        UPDRAFT_COMPARE(macro->steps.size(), std::size_t(9));
        UPDRAFT_COMPARE(macro->steps[3].keys.text(), std::string("ctrl+shift+p"));
        UPDRAFT_COMPARE(macro->characters(), 7);
        UPDRAFT_COMPARE(macro->durationMs(), std::int64_t(200 + 140 + 500 + 40 + 7 * fleet::Macro::kCharMs + 30 + 460));

        const auto again = Macro::parse(Macro::pretty(*macro), &why);

        REQUIRE_MESSAGE(again, why);
        UPDRAFT_COMPARE(Macro::toJson(*again).dump(), Macro::toJson(*macro).dump());
    }

    void refusesWithAReason()
    {
        const std::pair<const char*, const char*> bad[] =
        {
            {
                R"([{"jump":1}])",
                "step 1: unknown step"
            },
            {
                R"([{"wait":1},{"key":"ctrl+nope"}])",
                "step 2: unknown key"
            },
            {
                R"([{"key":"p+ctrl"}])",
                "unknown key"
            },
            {
                R"([{"key":"ctrl+ctrl+p"}])",
                "unknown key"
            },
            {
                R"([{"move":[0.5,1.01]}])",
                "both from 0 to 1"
            },
            {
                R"([{"move":[0.5]}])",
                "both from 0 to 1"
            },
            {
                R"([{"move":[0.5,0.5],"count":2}])",
                "unknown field"
            },
            {
                R"([{"move":[0.5,0.5],"":2}])",
                "unknown field"
            },
            {
                R"([{"click":"left","count":4}])",
                "count must be 1 to 3"
            },
            {
                R"([{"press":"shift"}])",
                "shift is pressed but never released"
            },
            {
                R"([{"press":"a"},{"press":"a"},{"release":"a"}])",
                "already pressed"
            },
            {
                R"([{"release":"a"}])",
                "not pressed"
            },
            {
                R"([{"text":""}])",
                "text must be"
            },
            {
                R"([{"text":"a\u0007"}])",
                "control characters"
            },
            {
                R"([{"scroll":[0,1.5]}])",
                "whole lines"
            },
            {
                R"([{"scroll":[0,101]}])",
                "whole lines"
            },
            {
                R"([{"drag":[[0,0],[2,0]]}])",
                "drag must be"
            },
            {
                R"([{"wait":600001}])",
                "wait must be"
            },
            {
                R"([{"wait":600000},{"wait":1}])",
                "at most 10 minutes"
            },
            {
                R"([])",
                "at least one step"
            },
            {
                R"({})",
                "at least one step"
            },
        };

        for (const auto& [steps, expect] : bad)
        {
            const std::string why = refusal(steps);

            REQUIRE_MESSAGE(why.find(expect) != std::string::npos, steps << " -> " << why);
        }

        const std::string wait = R"([{"wait":1}])";

        REQUIRE(refusal(wait, "").find("name") != std::string::npos);
        REQUIRE(refusal(wait, R"("name":"a\nb",)").find("one line") != std::string::npos);
        REQUIRE(refusal(wait, R"("name":"m","display":16,)").find("display") != std::string::npos);
        REQUIRE(refusal(wait, R"("name":"m","repeat":0,)").find("repeat") != std::string::npos);
        REQUIRE(refusal(wait, R"("name":"m","extra":0,)").find("only name") != std::string::npos);
        REQUIRE(refusal(R"([{"wait":1000}])", R"("name":"m","repeat":1000,)").find("10 minutes") != std::string::npos);

        std::string many = "[";

        for (int i = 0; i < 2001; ++i)
        {
            many += i ? R"(,{"wait":0})" : R"({"wait":0})";
        }

        REQUIRE(refusal(many + "]").find("2000 steps") != std::string::npos);
    }

    // A form asks field by field and has to come to the same answer as reading the whole.
    void eachFieldIsCheckedLikeTheWhole()
    {
        using N = Macro::Number;

        const auto reads = [](const std::string& steps, const std::string& head = R"("name":"m",)")
        {
            return Macro::parse("{" + head + "\"steps\":" + steps + "}", nullptr).has_value();
        };

        const std::string wait = R"([{"wait":1}])";

        for (const int v : { -1, 0, 15, 16 })
        {
            UPDRAFT_COMPARE(Macro::range(N::Display).holds(v),
                            reads(wait, R"("name":"m","display":)" + std::to_string(v) + ","));
        }

        for (const int v : { 0, 1, 1000, 1001 })
        {
            UPDRAFT_COMPARE(Macro::range(N::Repeat).holds(v),
                            reads(wait, R"("name":"m","repeat":)" + std::to_string(v) + ","));
        }

        for (const int v : { -1, 0, 600000, 600001 })
        {
            UPDRAFT_COMPARE(Macro::range(N::Wait).holds(v), reads(R"([{"wait":)" + std::to_string(v) + "}]"));
        }

        for (const int v : { -1, 0, 60000, 60001 })
        {
            UPDRAFT_COMPARE(Macro::range(N::Duration).holds(v),
                            reads(R"([{"move":[0,0],"ms":)" + std::to_string(v) + "}]"));
        }

        for (const int v : { 0, 1, 3, 4 })
        {
            UPDRAFT_COMPARE(Macro::range(N::Clicks).holds(v),
                            reads(R"([{"click":"left","count":)" + std::to_string(v) + "}]"));
        }

        for (const char* v : { "-101", "-100", "100", "101", "0.5" })
        {
            UPDRAFT_COMPARE(Macro::range(N::Lines).holds(std::atof(v)),
                            reads(std::string(R"([{"scroll":[0,)") + v + "]}]"));
        }

        for (const char* v : { "-0.1", "0", "0.25", "1", "1.1" })
        {
            UPDRAFT_COMPARE(Macro::range(N::Position).holds(std::atof(v)),
                            reads(std::string(R"([{"move":[)") + v + ",0]}]"));
        }

        REQUIRE(!Macro::range(N::Position).holds(std::nan("")));

        for (const std::string& name :
             { std::string(), std::string("a"), std::string("a\nb"), std::string(80, 'x'), std::string(81, 'x') })
        {
            UPDRAFT_COMPARE(Macro::goodName(name), reads(wait, "\"name\":" + base::Json(name).dump() + ","));
        }

        for (const std::string& text :
        {
            std::string(), std::string("a\n\tb"), std::string("a\x07"), std::string(2000, 'x'), std::string(2001, 'x')
        })
        {
            UPDRAFT_COMPARE(Macro::goodText(text), reads("[{\"text\":" + base::Json(text).dump() + "}]"));
        }
    }

    void aStepAndTheKeysHeldAreCheckedAlone()
    {
        MacroStep key;
        key.kind = MacroStep::Kind::Key;

        REQUIRE(!Macro::stepProblem(key).empty()); // none chosen yet
        key.keys = *KeyCombo::parse("ctrl+s");
        UPDRAFT_COMPARE(Macro::stepProblem(key), std::string());

        MacroStep press;
        MacroStep release;
        press.kind = MacroStep::Kind::Press;
        release.kind = MacroStep::Kind::Release;
        press.keys.key = release.keys.key = Keys::kShift;

        REQUIRE(!Macro::heldWrongly({ press, key, release }));

        const auto open = Macro::heldWrongly({ key, press, key });

        REQUIRE(open);
        UPDRAFT_COMPARE(open->step, std::size_t(1));
        REQUIRE(open->why.find("never released") != std::string::npos);
        UPDRAFT_COMPARE(Macro::heldWrongly({ release })->step, std::size_t(0));
        UPDRAFT_COMPARE(Macro::heldWrongly({ press, press, release })->step, std::size_t(1));
    }

    void everyKeyNameReadsBack()
    {
        for (const std::uint16_t u : Keys::all())
        {
            UPDRAFT_COMPARE(*Keys::usage(Keys::name(u)), u);
        }

        UPDRAFT_COMPARE(*Keys::usage("cmd"), Keys::kMeta);
        REQUIRE(!Keys::usage("CTRL"));
    }

    void desktopCommandNamesOneMachine()
    {
        const auto now = base::Time::now();
        const std::string machine(64, 'a');
        const auto built = CommandBuilder::buildDesktop(grant(DesktopGrant::Scope::Control), machine, now, 0, 10);

        REQUIRE_MESSAGE(built.command, built.error);

        std::string why;
        Command approvedBy = *built.command;
        approvedBy.account = "alex";
        const std::string wire = CommandCodec::encode(approvedBy);
        const auto back = CommandCodec::decode(wire, &why);

        REQUIRE_MESSAGE(back, why);
        UPDRAFT_COMPARE(back->desktop.viewerKey, built.command->desktop.viewerKey);
        REQUIRE(back->desktop.scope == DesktopGrant::Scope::Control);

        Command wide = approvedBy;

        wide.machines.push_back(std::string(64, 'b'));
        REQUIRE(!CommandCodec::decode(CommandCodec::encode(wide), &why));
        UPDRAFT_COMPARE(why, std::string("desktop needs exactly one machine"));
        wide.machines.clear();
        wide.allMachines = true;
        REQUIRE(!CommandCodec::decode(CommandCodec::encode(wide), &why));
        REQUIRE(!CommandBuilder::build(CommandAction::Desktop, {}, {}, { true, {}, {} }, false, now, 0).command);
    }

    void grantFieldsAreChecked()
    {
        const base::Json good = DesktopGrant::toJson(grant());

        const std::pair<const char*, base::Json> bad[] =
        {
            {
                "session",
                "ABC"
            },
            {
                "scope",
                "admin"
            },
            {
                "minutes",
                0
            },
            {
                "minutes",
                DesktopGrant::kMaxMinutes + 1
            },
            {
                "key",
                "AAAA"
            },
            {
                "relay",
                "https://x"
            },
            {
                "relay",
                "ws://fleet.example.com"
            },
            {
                "relay",
                "wss://u:p@fleet.example.com"
            },
            {
                "relay",
                "wss://x/?a=1"
            },
            {
                "extra",
                1
            }
        };

        for (const auto& [key, value] : bad)
        {
            base::Json json = good;

            json.set(key, value);

            DesktopGrant grant;
            std::string why;

            REQUIRE_MESSAGE(!DesktopGrant::read(json, &grant, &why), key);
            REQUIRE(!why.empty());
        }

        REQUIRE(DesktopGrant::validRelay("ws://127.0.0.1:8445"));
    }

    void macroCommandIsApprovedWhole()
    {
        const auto me = test::Operator::everything();
        std::string why;
        const auto macro = Macro::parse(kPlan, &why);
        auto built = CommandBuilder::buildMacro(*macro, { true, {}, {} }, base::Time::now(), 0);

        REQUIRE_MESSAGE(built.command, built.error);
        REQUIRE(built.command->expires - built.command->issued <=
                std::chrono::minutes(16)); // it is for what is in front now

        const std::string envelope = test::Operators::sign(*built.command, me);

        const CommandContext ctx
        {
            std::string(64, 'a'),
            {},
            base::Time::now(),
            {},
            {}
        };

        const auto verified = CommandVerifier::verify(envelope, test::Operators::trust({ &me }), ctx);

        REQUIRE_MESSAGE(verified.command, verified.error);
        UPDRAFT_COMPARE(Macro::toJson(verified.command->macro).dump(), Macro::toJson(*macro).dump());

        built.command->account = me.id();

        base::Json parsed = *base::Json::parse(CommandCodec::encode(*built.command));

        parsed.set("action", "pause");
        REQUIRE(!CommandCodec::decode(parsed.dump(), &why)); // a macro only with its own action
    }

    void ticketsDifferBySideSessionAndKey()
    {
        const std::string session = DesktopGrant::newSession();

        UPDRAFT_COMPARE(RelayTicket::agent("k", session), RelayTicket::agent("k", session));
        REQUIRE(RelayTicket::agent("k", session) != RelayTicket::viewer("k", session));
        REQUIRE(RelayTicket::agent("k", session) != RelayTicket::agent("k2", session));
        REQUIRE(RelayTicket::agent("k", session) != RelayTicket::agent("k", DesktopGrant::newSession()));
        UPDRAFT_COMPARE(RelayTicket::agent(std::string(200, 'k'), session).size(), std::size_t(64));
    }

    // What a machine signs for a session holds for that session, its two keys, that machine and that kind of session.
    void aMachinesProofIsForOneSession()
    {
        const auto me = base::Crypto::generateKeyPair();
        const auto other = base::Crypto::generateKeyPair();
        const std::string text = SessionProof::text("s", "v", "h", "m");
        const std::string signature = Signature::make(DocumentKind::Session, text, me.secretKey)->signature;

        REQUIRE(SessionProof::approvedBy(me.publicKey, signature, text));
        REQUIRE(!SessionProof::approvedBy(other.publicKey, signature, text));

        for (const std::string& no :
        {
            SessionProof::text("sv", "", "h", "m"), SessionProof::text("s", "v", "h", "n"),
            SessionProof::text("s", "v", "h", "m", SessionProof::Use::Terminal)
        })
        {
            REQUIRE(!SessionProof::approvedBy(me.publicKey, signature, no));
        }

        REQUIRE(!SessionProof::approvedBy(me.publicKey, base::Crypto::sign(text, me.secretKey),
                                          text)); // no word on what it is for
        REQUIRE(!SessionProof::approvedBy(me.publicKey,
                                          Signature::make(DocumentKind::Machine, text, me.secretKey)->signature,
                                          text)); // a report's signature
    }
};

UPDRAFT_CASE(TstMacro, readsThePlansExample)
UPDRAFT_CASE(TstMacro, refusesWithAReason)
UPDRAFT_CASE(TstMacro, eachFieldIsCheckedLikeTheWhole)
UPDRAFT_CASE(TstMacro, aStepAndTheKeysHeldAreCheckedAlone)
UPDRAFT_CASE(TstMacro, everyKeyNameReadsBack)
UPDRAFT_CASE(TstMacro, desktopCommandNamesOneMachine)
UPDRAFT_CASE(TstMacro, grantFieldsAreChecked)
UPDRAFT_CASE(TstMacro, macroCommandIsApprovedWhole)
UPDRAFT_CASE(TstMacro, ticketsDifferBySideSessionAndKey)
UPDRAFT_CASE(TstMacro, aMachinesProofIsForOneSession)
