// The agent's side of a manage command: what the owner's settings refuse, a session from command to history, and its
// settings.
#include "AgentRig.h"
#include "FakeMachine.h"
#include "support/RootText.h"
#include "support/Test.h"
#include "support/TestUtil.h"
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
            AgentRig r;
            change(r);
            return r.begin();
        };

        const auto text = [](AgentRig& r)
        {
            r.config = {};
        };

        UPDRAFT_COMPARE(said(text), std::string("manage-off"));
        const auto l1 = [](AgentRig& r)
        {
            r.config.control = false;
        };

        UPDRAFT_COMPARE(said(l1),
                        std::string("manage-control-off")); // never quietly less
        const auto l2 = [](AgentRig& r)
        {
            r.config.control = r.control = false;
        };

        UPDRAFT_COMPARE(said(l2), std::string());
        const auto l3 = [](AgentRig& r)
        {
            r.twoPeople = true;
        };

        UPDRAFT_COMPARE(said(l3), std::string("cosign"));
        const auto l4 = [](AgentRig& r)
        {
            r.twoPeople = true;
            r.control = false;
        };

        UPDRAFT_COMPARE(said(l4), std::string());
        const auto l5 = [](AgentRig& r)
        {
            r.reportUrl = "https://fleet.example.com/";
        };

        UPDRAFT_COMPARE(said(l5), std::string("relay-host"));
    }

    void aSessionFromCommandToHistory()
    {
        AgentRig r;

        r.world.past =
        {
            {
                1,
                LogLevel::Info,
                "app",
                "token=secretword"
            }
        };

        UPDRAFT_COMPARE(r.begin(), std::string());
        UPDRAFT_COMPARE(r.broker->start(r.command(), AgentRig::kJon), std::string("busy"));
        r.startViewer();
        const auto done = [&]
        {
            return r.welcome.has_value();
        };

        REQUIRE_MESSAGE(r.waitFor(done), r.said());
        r.v->list(What::Processes);
        r.answer(r.v->readLog({ 60, LogLevel::Info, {}, "secretword", 200, true }));
        UPDRAFT_COMPARE(r.answer(r.v->act(ServiceOp::Restart, "ssh.service")), std::string());
        UPDRAFT_COMPARE(r.answer(r.v->endProcess(42, 1000, false)), std::string());
        r.v->end();
        const auto l1 = [&]
        {
            return !r.broker->active();
        };

        REQUIRE(test::Wait::waitFor(l1, 10000));
        REQUIRE((r.results.size() == 1 && r.results.begin()->second == "applied/ended-by-viewer"));

        for (const char* line :
        {
            "Jon opened them", "Jon: Restart ssh.service\n", "Jon: End process 42 (worker)\n", "the operator closed it",
            "2 actions"
        })
        {
            REQUIRE_MESSAGE(Text::contains(r.history, line), r.history);
        }

        UPDRAFT_COMPARE(
            r.notices,
            std::string(
                "Jon opened this computer's services and logs\nJon closed this computer's services and logs\n"));
        REQUIRE(!Text::contains(r.history, "secretword")); // neither arguments nor lines nor what was looked for
    }

    void theCommandIsForOneMachineAndWhole()
    {
        AgentRig r;
        const std::string good = fleet::CommandCodec::encode(r.command());
        std::string why;
        const auto back = fleet::CommandCodec::decode(good, &why);
        REQUIRE_MESSAGE(back, why);
        REQUIRE((back->manage.control && back->sessionGrant() == &back->manage));
        const auto refused = [&](auto change, const std::string& words)
        {
            Json j = *Json::parse(good);
            change(j);
            REQUIRE(!fleet::CommandCodec::decode(j.dump(), &why));
            REQUIRE_MESSAGE(Text::contains(why, words), why);
        };

        const auto archive = [](Json& j)
        {
            j.set("machines", Json(Json::Array{}).push(std::string(64, 'a')).push(std::string(64, 'b')));
        };

        refused(archive, "exactly one machine");
        const auto l1 = [](Json& j)
        {
            j.set("all", true);
        };

        refused(l1, "exactly one machine");
        const auto l2 = [](Json& j)
        {
            j.set("action", "terminal");
        };

        refused(l2, "terminal needs its grant");
        const auto l3 = [](Json& j)
        {
            j.set("action", "check-now");
        };

        refused(l3, "belongs to the manage action");
        const auto l4 = [](Json& j)
        {
            Json m = j["manage"];
            j.set("manage", m.set("scope", "all"));
        };

        refused(l4, "manage.scope");
        const auto l5 = [](Json& j)
        {
            Json m = j["manage"];
            j.set("manage", m.set("shell", "sh"));
        };

        refused(l5, "unknown field");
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
