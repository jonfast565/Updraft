// The agent's side of a manage command: what the owner's settings refuse, a session from command to history, and its
// settings.
#include "AgentRig.h"
#include "FakeMachine.h"
#include "support/RootText.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandCodec.h"

using namespace managetest;
using namespace updraft::agent;
using base::Json;
using base::Text;
using fleet::CommandAction;

class TstManageBroker
{
public:
    void ownersSettingsDecide()
    {
        const auto said = [](auto change)
        {
            AgentRig rig;

            change(rig);
            return rig.begin();
        };

        const auto text = [](AgentRig& r)
        {
            r.config = {};
        };

        UPDRAFT_COMPARE(said(text), std::string("manage-off"));

        const auto lockControl = [](AgentRig& r)
        {
            r.config.control = false;
        };

        UPDRAFT_COMPARE(said(lockControl),
                        std::string("manage-control-off")); // never quietly less

        const auto dropControl = [](AgentRig& r)
        {
            r.config.control = r.control = false;
        };

        UPDRAFT_COMPARE(said(dropControl), std::string());

        const auto needTwo = [](AgentRig& r)
        {
            r.twoPeople = true;
        };

        UPDRAFT_COMPARE(said(needTwo), std::string("cosign"));

        const auto needTwoWithoutControl = [](AgentRig& r)
        {
            r.twoPeople = true;
            r.control = false;
        };

        UPDRAFT_COMPARE(said(needTwoWithoutControl), std::string());

        const auto setReportUrl = [](AgentRig& r)
        {
            r.reportUrl = "https://fleet.example.com/";
        };

        UPDRAFT_COMPARE(said(setReportUrl), std::string("relay-host"));
    }

    void aSessionFromCommandToHistory()
    {
        AgentRig rig;

        rig.world.past =
        {
            {
                1,
                LogLevel::Info,
                "app",
                "token=secretword"
            }
        };

        UPDRAFT_COMPARE(rig.begin(), std::string());
        UPDRAFT_COMPARE(rig.broker->start(rig.command(), AgentRig::kJon), std::string("busy"));
        rig.startViewer();

        const auto done = [&]
        {
            return rig.welcome.has_value();
        };

        REQUIRE_MESSAGE(rig.waitFor(done), rig.said());
        rig.v->list(What::Processes);
        rig.answer(rig.v->readLog({ 60, LogLevel::Info, {}, "secretword", 200, true }));
        UPDRAFT_COMPARE(rig.answer(rig.v->act(ServiceOp::Restart, "ssh.service")), std::string());
        UPDRAFT_COMPARE(rig.answer(rig.v->endProcess(42, 1000, false)), std::string());
        rig.v->end();

        const auto hasEnded = [&]
        {
            return !rig.broker->active();
        };

        REQUIRE(test::Wait::waitFor(hasEnded, 10000));
        REQUIRE((rig.results.size() == 1 && rig.results.begin()->second == "applied/ended-by-viewer"));

        for (const char* line :
        {
            "Jon opened them", "Jon: Restart ssh.service\n", "Jon: End process 42 (worker)\n", "the operator closed it",
            "2 actions"
        })
        {
            REQUIRE_MESSAGE(Text::contains(rig.history, line), rig.history);
        }

        UPDRAFT_COMPARE(
            rig.notices,
            std::string(
                "Jon opened this computer's services and logs\nJon closed this computer's services and logs\n"));
        REQUIRE(!Text::contains(rig.history, "secretword")); // neither arguments nor lines nor what was looked for
    }

    void theCommandIsForOneMachineAndWhole()
    {
        AgentRig rig;
        const std::string good = fleet::CommandCodec::encode(rig.command());
        std::string why;
        const auto back = fleet::CommandCodec::decode(good, &why);

        REQUIRE_MESSAGE(back, why);
        REQUIRE((back->manage.control && back->sessionGrant() == &back->manage));

        const auto refused = [&](auto change, const std::string& words)
        {
            Json parsed = *Json::parse(good);

            change(parsed);
            REQUIRE(!fleet::CommandCodec::decode(parsed.dump(), &why));
            REQUIRE_MESSAGE(Text::contains(why, words), why);
        };

        const auto archive = [](Json& j)
        {
            j.set("machines", Json(Json::Array{}).push(std::string(64, 'a')).push(std::string(64, 'b')));
        };

        refused(archive, "exactly one machine");

        const auto askForAll = [](Json& j)
        {
            j.set("all", true);
        };

        refused(askForAll, "exactly one machine");

        const auto setTerminalAction = [](Json& j)
        {
            j.set("action", "terminal");
        };

        refused(setTerminalAction, "terminal needs its grant");

        const auto setCheckAction = [](Json& j)
        {
            j.set("action", "check-now");
        };

        refused(setCheckAction, "belongs to the manage action");

        const auto setScopeAll = [](Json& j)
        {
            Json manage = j["manage"];

            j.set("manage", manage.set("scope", "all"));
        };

        refused(setScopeAll, "manage.scope");

        const auto addShell = [](Json& j)
        {
            Json manage = j["manage"];

            j.set("manage", manage.set("shell", "sh"));
        };

        refused(addShell, "unknown field");
        REQUIRE(
            !fleet::CommandBuilder::build(CommandAction::Manage, {}, {}, { true, {}, {} }, false, base::Time::now(), 0)
                 .command);
    }

    void settingsAreRead()
    {
        const auto read = [](const std::string& m)
        {
            return AgentConfig::fromJson(R"({"policy_repo":"a/b","root_certificate":")" UPDRAFT_TEST_ROOT
                                         R"(","products":[],"manage":)" +
                                             m + "}",
                                         nullptr);
        };

        const auto none = read("{}");
        const auto on = read(R"({"enabled":true,"max_minutes":5})");

        REQUIRE((none && !none->manage.enabled && !none->manage.control && none->manage.maxMinutes == 60));
        REQUIRE((on && on->manage.enabled && !on->manage.control && on->manage.maxMinutes == 5));
        REQUIRE((!read(R"({"max_minutes":0})") && !read(R"({"max_minutes":99999999})")));
    }
};

UPDRAFT_CASE(TstManageBroker, ownersSettingsDecide)
UPDRAFT_CASE(TstManageBroker, aSessionFromCommandToHistory)
UPDRAFT_CASE(TstManageBroker, theCommandIsForOneMachineAndWhole)
UPDRAFT_CASE(TstManageBroker, settingsAreRead)
