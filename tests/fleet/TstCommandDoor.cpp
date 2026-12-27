// The door signed commands come in by, on the agent and on the clients for old systems: none runs twice, and a refusal
// is told once.
#include "support/Operator.h"
#include "support/Operators.h"
#include "support/Test.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/CommandDoor.h"

using namespace updraft;
using namespace updraft::fleet;
using base::Json;
using base::Text;
using test::Operator;
using test::Operators;

class TstCommandDoor
{
    inline static const std::string kMe = "00112233aabbccdd";

    struct World
    {
        VerifiedCommand admit(const std::string& envelope)
        {
            const auto save = [this](const Command& c, bool runs)
            {
                if (!full && runs)
                {
                    kept.push_back(c.id), savedSerial = (c.needsTwo ? byTwoPeople : single).at(c.account);
                }

                return !full;
            };

            return CommandDoor::admit(envelope, trust, { kMe, {}, now, single, byTwoPeople, automation }, &single,
                                      &byTwoPeople, save);
        }

        std::optional<Json> refused(const std::string& envelope)
        {
            return door.refusal(admit(envelope), kMe, envelope, now);
        }

        Operator alex
        {
            "Alex",
            { "run-script" }
        };
        Operator sam
        {
            "Sam",
            { "run-script" }
        };
        Operator stranger
        {
            "Stranger",
            { "run-script" }
        };
        Trust trust = Operators::trust({ &alex, &sam });
        base::TimePoint now = base::Time::now();
        Serials single;
        Serials byTwoPeople;
        CommandDoor door;
        std::vector<std::string> kept;
        std::int64_t savedSerial = 0;
        bool full = false;
        bool automation = false;
    };

public:
    void noneRunsTwice()
    {
        World w;
        const std::string five = Operators::sign(Operators::script(5, kMe), w.alex);
        CHECK(w.admit(five).command);
        CHECK_EQ(w.savedSerial, 5); // the record is there before the command is
        CHECK(!w.admit(five).command);
        CHECK(!w.admit(Operators::sign(Operators::script(4, kMe), w.alex)).command);
        CHECK(w.admit(Operators::sign(Operators::script(4, kMe), w.sam)).command); // everybody counts their own
        CHECK(w.admit(Operators::envelope(Operators::script(3, kMe), { &w.alex, &w.sam })).command);
        CHECK_EQ(w.byTwoPeople.at(w.alex.id()), 3);
        CHECK_EQ(w.single.at(w.alex.id()), 5);
        CHECK_EQ(w.kept.size(), 3u);
    }

    void whatIsNotKeptDoesNotRun()
    {
        World w;
        w.full = true;
        const std::string five = Operators::sign(Operators::script(5, kMe), w.alex);
        const auto v = w.admit(five);
        CHECK(!v.command);
        CHECK(Text::contains(v.error, "could run twice"));
        CHECK(w.single.empty());
        CHECK(!w.door.refusal(v, kMe, five, w.now)); // it is good, and may come again
        w.full = false;
        CHECK(w.admit(five).command);
    }

    // Turning the switch on later runs nothing that was refused, and only what was signed well uses a serial up.
    void whatTheOwnerKeepsOutStaysOut()
    {
        World w;
        test::TestFleet f = Operators::fleet({ &w.alex });
        const std::string bot = f.automation("bot", { "command:run-script" }, { kMe });
        w.trust = f.trust();
        const auto sign = [&](std::int64_t serial, CommandAction action = CommandAction::RunScript)
        {
            Command c = Operators::script(serial, kMe);
            c.account = "bot";

            if (action != CommandAction::RunScript)
            {
                c.action = action;
                c.script = {};
            }

            return CommandSigner::sign(c, bot);
        };

        CHECK_EQ(w.admit(sign(9, CommandAction::Restart)).code, "not-allowed");
        CHECK(w.single.empty());
        w.full = true;
        CHECK(w.admit(sign(5)).code.empty()); // it comes again: nothing was kept
        CHECK(w.single.empty());
        w.full = false;
        CHECK_EQ((*w.refused(sign(5)))["code"].asString(), "automation-off");
        CHECK((w.single.at("bot") == 5 && w.kept.empty()));
        w.automation = true;
        CHECK(!w.admit(sign(5)).command);
        CHECK(w.admit(sign(6)).command);
    }

    void aRefusalIsToldOnce()
    {
        World w;
        const auto junk = [&](int i)
        {
            return Operators::sign(Operators::script(i, kMe), w.stranger);
        };

        const std::string first = junk(1);
        const auto told = w.refused(first);
        REQUIRE(told);
        CHECK_EQ((*told)["code"].asString(), "unknown-key");
        CHECK(!w.refused(first));
        const std::string good = Operators::sign(Operators::script(5, kMe), w.alex);
        w.admit(good);
        CHECK(!w.refused(good)); // seen before: only logged

        std::size_t answers = 1;

        for (int i = 2; i < 80; ++i)
        {
            answers += w.refused(junk(i)) ? 1 : 0;
        }

        CHECK_EQ(answers, CommandDoor::kMaxRefusals);
        w.now += std::chrono::minutes(61);
        CHECK(w.refused(junk(100)));
        Json report = Json(Json::Object{});
        w.door.describe(&report, w.single, w.byTwoPeople);
        CHECK_EQ(report["refused"].size(), CommandDoor::kMaxRefusals);
        CHECK_EQ(report["after"][w.alex.id()].asInt(), 5);
        CHECK(report["after_cosigned"].isObject());
        Json quiet = Json(Json::Object{});
        CommandDoor().describe(&quiet, {}, {});
        CHECK(!quiet.contains("refused"));
    }

    // Unknown is never yes: the code of a script that was ended says nothing.
    void whatAScriptsChecksSay()
    {
        const auto there = [](const std::string& path)
        {
            return path == "/there";
        };

        const auto holds = [&](ScriptCheck::Kind kind, const std::string& value, bool ended, int code)
        {
            return ScriptCheck{ "a", kind, value, {} }.holds(ended, code, "all done", there);
        };

        using Kind = ScriptCheck::Kind;
        CHECK_EQ(holds(Kind::ExitCode, "3", true, 3), std::optional<bool>(true));
        CHECK_EQ(holds(Kind::ExitCode, "3", true, 0), std::optional<bool>(false));
        CHECK_EQ(holds(Kind::ExitCode, "3", false, 3), std::optional<bool>(false));
        CHECK_EQ(holds(Kind::ExitCode, "three", true, 3), std::optional<bool>(false));
        CHECK_EQ(holds(Kind::OutputContains, "done", false, 1), std::optional<bool>(true));
        CHECK_EQ(holds(Kind::FileExists, "/there", true, 0), std::optional<bool>(true));
        CHECK_EQ(holds(Kind::FileExists, "/gone", true, 0), std::optional<bool>(false));
        CHECK_EQ(holds(Kind::Program, "/there", true, 0), std::nullopt);
    }
};

UPDRAFT_CASE(TstCommandDoor, noneRunsTwice)
UPDRAFT_CASE(TstCommandDoor, whatIsNotKeptDoesNotRun)
UPDRAFT_CASE(TstCommandDoor, whatTheOwnerKeepsOutStaysOut)
UPDRAFT_CASE(TstCommandDoor, aRefusalIsToldOnce)
UPDRAFT_CASE(TstCommandDoor, whatAScriptsChecksSay)
