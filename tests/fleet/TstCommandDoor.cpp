// The door signed commands come in by, on the agent and on the clients for old systems: none runs twice, and a refusal
// is told once.
#include "support/Operator.h"
#include "support/Operators.h"
#include "support/Test.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/Abilities.h"
#include "updraft/fleet/CommandDoor.h"
#include "updraft/fleet/Rights.h"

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
        World world;
        const std::string five = Operators::sign(Operators::script(5, kMe), world.alex);

        CHECK(world.admit(five).command);
        CHECK_EQ(world.savedSerial, 5); // the record is there before the command is
        CHECK(!world.admit(five).command);
        CHECK(!world.admit(Operators::sign(Operators::script(4, kMe), world.alex)).command);
        CHECK(world.admit(Operators::sign(Operators::script(4, kMe), world.sam)).command); // everybody counts their own
        CHECK(world.admit(Operators::envelope(Operators::script(3, kMe), { &world.alex, &world.sam })).command);
        CHECK_EQ(world.byTwoPeople.at(world.alex.id()), 3);
        CHECK_EQ(world.single.at(world.alex.id()), 5);
        CHECK_EQ(world.kept.size(), 3u);
    }

    void whatIsNotKeptDoesNotRun()
    {
        World world;
        world.full = true;
        const std::string five = Operators::sign(Operators::script(5, kMe), world.alex);
        const auto admit = world.admit(five);

        CHECK(!admit.command);
        CHECK(Text::contains(admit.error, "could run twice"));
        CHECK(world.single.empty());
        CHECK(!world.door.refusal(admit, kMe, five, world.now)); // it is good, and may come again
        world.full = false;
        CHECK(world.admit(five).command);
    }

    // Turning the switch on later runs nothing that was refused, and only what was signed well uses a serial up.
    void whatTheOwnerKeepsOutStaysOut()
    {
        World world;
        test::TestFleet fleet = Operators::fleet({ &world.alex });
        const std::string bot = fleet.automation("bot", { "command:run-script" }, { kMe });
        world.trust = fleet.trust();

        const auto sign = [&](std::int64_t serial, CommandAction action = CommandAction::RunScript)
        {
            Command command = Operators::script(serial, kMe);
            command.account = "bot";

            if (action != CommandAction::RunScript)
            {
                command.action = action;
                command.script = {};
            }

            return CommandSigner::sign(command, bot);
        };

        CHECK_EQ(world.admit(sign(9, CommandAction::Restart)).code, "not-allowed");
        CHECK(world.single.empty());
        world.full = true;
        CHECK(world.admit(sign(5)).code.empty()); // it comes again: nothing was kept
        CHECK(world.single.empty());
        world.full = false;
        CHECK_EQ((*world.refused(sign(5)))["code"].asString(), "automation-off");
        CHECK((world.single.at("bot") == 5 && world.kept.empty()));
        world.automation = true;
        CHECK(!world.admit(sign(5)).command);
        CHECK(world.admit(sign(6)).command);
    }

    void aRefusalIsToldOnce()
    {
        World world;

        const auto junk = [&](int i)
        {
            return Operators::sign(Operators::script(i, kMe), world.stranger);
        };

        const std::string first = junk(1);
        const auto told = world.refused(first);

        REQUIRE(told);
        CHECK_EQ((*told)["code"].asString(), "unknown-key");
        CHECK(!world.refused(first));

        const std::string good = Operators::sign(Operators::script(5, kMe), world.alex);

        world.admit(good);
        CHECK(!world.refused(good)); // seen before: only logged

        std::size_t answers = 1;

        for (int i = 2; i < 80; ++i)
        {
            answers += world.refused(junk(i)) ? 1 : 0;
        }

        CHECK_EQ(answers, CommandDoor::kMaxRefusals);
        world.now += std::chrono::minutes(61);
        CHECK(world.refused(junk(100)));

        Json report = Json(Json::Object{});

        world.door.describe(&report, world.single, world.byTwoPeople);
        CHECK_EQ(report["refused"].size(), CommandDoor::kMaxRefusals);
        CHECK_EQ(report["after"][world.alex.id()].asInt(), 5);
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

    // Only what is said counts: a word from a newer agent, or nonsense, is as if nothing had been said.
    void whatASystemCanNotDo()
    {
        using Why = Abilities::Why;
        Abilities all;

        CHECK(!all.lacks(CommandAction::Terminal));

        for (const auto& entry : Rights::table())
        {
            all.lack(entry.action, Why::OldSystem);
        }

        all.lack(CommandAction::Desktop, Why::NoWindow);
        all.lack(CommandAction::Macro, Why::NoScreen);
        all.lack(CommandAction::Packages, Why::NoManager);
        all.lack(CommandAction::Netboot, Why::System);
        CHECK(Abilities::read(all.toJson()) == all);
        CHECK_EQ(all.toJson()["desktop"].asString(), "no-window");

        const Abilities odd =
            Abilities::read(*Json::parse(R"({"terminal":"system","fly":"system","desktop":"tired","vm":7})"));

        CHECK_EQ(odd.toJson().dump(), R"({"terminal":"system"})");
        CHECK(Abilities::read(Json("terminal")).empty());
        CHECK(Abilities::read(Json()).empty());

        for (const Why why : { Why::OldSystem, Why::System, Why::NoScreen, Why::NoWindow, Why::NoManager })
        {
            CHECK(!Abilities::words(why).empty());
        }
    }
};

UPDRAFT_CASE(TstCommandDoor, whatASystemCanNotDo)
UPDRAFT_CASE(TstCommandDoor, noneRunsTwice)
UPDRAFT_CASE(TstCommandDoor, whatIsNotKeptDoesNotRun)
UPDRAFT_CASE(TstCommandDoor, whatTheOwnerKeepsOutStaysOut)
UPDRAFT_CASE(TstCommandDoor, aRefusalIsToldOnce)
UPDRAFT_CASE(TstCommandDoor, whatAScriptsChecksSay)
