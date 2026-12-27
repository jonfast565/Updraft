// The agent's side of a manage command: what the owner's settings refuse, a session from command to history, and its settings.
#include "RootText.h"
#include "updraft/agent/ManageBroker.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/CommandBuilder.h"

#include "../support/Joined.h"
#include "ManageRig.h"
#include "TestLoop.h"
#include "TestUtil.h"
#include "Files.h"

#include <map>

using namespace managetest;
using namespace updraft::agent;
using base::Json;
using base::Text;
using fleet::Command;
using fleet::CommandAction;

namespace
{

const fleet::ApprovedBy kJon
{
    {
        { "jon", "Jon", std::string(64, '0') }
    }
};

struct AgentRig : Rig
{
    test::TempDir home;
    std::map<std::string, std::string> results;
    std::string history, notices;
    AgentConfig::Manage config
    {
        true,
        true,
        60
    };
    bool twoPeople = false, control = true;
    std::string reportUrl = "http://127.0.0.1:1/v1/report";
    std::unique_ptr<MachineIdentity> me;
    std::unique_ptr<ManageBroker> broker;

    void make()
    {
        ManageBroker::Options o
        {
            config,
            reportUrl,
            machineId,
            (me = test::Joined::in(home.filePath("state"), machineId, machine)).get(),
            [](const std::string& s)
            {
                return fleet::RelayTicket::agent("report", s);
            },
            [this]
            {
                return twoPeople;
            }
        };

        o.connect = [this](const std::string&, const std::string&, const std::string&)
        {
            return link(true);
        };

        o.machine = fake();
        ManageBroker::Host h;
        h.result = [this](const std::string& id, const std::string& outcome, const std::string& code)
        {
            results[id] = outcome + "/" + code;
        };

        h.chunk = [this](const std::string&, const ScriptChunk& c)
        {
            history += c.data;
        };

        h.log = [this](const std::string&, const std::string& m)
        {
            history += m + "\n";
        };

        h.notice = [this](const std::string& t)
        {
            notices += t + "\n";
        };

        broker = std::make_unique<ManageBroker>(test::TestLoop::loop(), std::move(o), std::move(h));
    }

    Command command() const
    {
        fleet::ManageGrant g;
        g.session = session;
        g.viewerKey = viewer.keys.publicKey;
        g.relay = relay->scheme() + "://127.0.0.1:" + std::to_string(relay->port());
        g.control = control;
        const auto built = fleet::CommandBuilder::buildManage(g, machineId, base::Time::now(), 0, 10);
        REQUIRE_MESSAGE(built.command, built.error);
        Command c = *built.command;
        c.account = "jon";
        return c;
    }

    std::string begin()
    {
        make();
        return broker->start(command(), kJon);
    }
};

} // namespace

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

        UPDRAFT_COMPARE(said(
                            [](AgentRig& r)
                            {
                                r.config = {};
                            }),
                        std::string("manage-off"));
        UPDRAFT_COMPARE(said(
                            [](AgentRig& r)
                            {
                                r.config.control = false;
                            }),
                        std::string("manage-control-off")); // never quietly less
        UPDRAFT_COMPARE(said(
                            [](AgentRig& r)
                            {
                                r.config.control = r.control = false;
                            }),
                        std::string());
        UPDRAFT_COMPARE(said(
                            [](AgentRig& r)
                            {
                                r.twoPeople = true;
                            }),
                        std::string("cosign"));
        UPDRAFT_COMPARE(said(
                            [](AgentRig& r)
                            {
                                r.twoPeople = true;
                                r.control = false;
                            }),
                        std::string());
        UPDRAFT_COMPARE(said(
                            [](AgentRig& r)
                            {
                                r.reportUrl = "https://fleet.example.com/";
                            }),
                        std::string("relay-host"));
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
        UPDRAFT_COMPARE(r.broker->start(r.command(), kJon), std::string("busy"));
        r.startViewer();
        REQUIRE_MESSAGE(r.waitFor(
                            [&]
                            {
                                return r.welcome.has_value();
                            }),
                        r.said());
        r.v->list(What::Processes);
        r.answer(r.v->readLog({ 60, LogLevel::Info, {}, "secretword", 200, true }));
        UPDRAFT_COMPARE(r.answer(r.v->act(ServiceOp::Restart, "ssh.service")), std::string());
        UPDRAFT_COMPARE(r.answer(r.v->endProcess(42, 1000, false)), std::string());
        r.v->end();
        REQUIRE(test::Wait::waitFor(
            [&]
            {
                return !r.broker->active();
            },
            10000));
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

        refused(
            [](Json& j)
            {
                j.set("machines", Json(Json::Array{}).push(std::string(64, 'a')).push(std::string(64, 'b')));
            },
            "exactly one machine");
        refused(
            [](Json& j)
            {
                j.set("all", true);
            },
            "exactly one machine");
        refused(
            [](Json& j)
            {
                j.set("action", "terminal");
            },
            "terminal needs its grant");
        refused(
            [](Json& j)
            {
                j.set("action", "check-now");
            },
            "belongs to the manage action");
        refused(
            [](Json& j)
            {
                Json m = j["manage"];
                j.set("manage", m.set("scope", "all"));
            },
            "manage.scope");
        refused(
            [](Json& j)
            {
                Json m = j["manage"];
                j.set("manage", m.set("shell", "sh"));
            },
            "unknown field");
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

        const auto none = read("{}"), on = read(R"({"enabled":true,"max_minutes":5})");
        REQUIRE((none && !none->manage.enabled && !none->manage.control && none->manage.maxMinutes == 60));
        REQUIRE((on && on->manage.enabled && !on->manage.control && on->manage.maxMinutes == 5));
        REQUIRE((!read(R"({"max_minutes":0})") && !read(R"({"max_minutes":99999999})")));
    }
};

UPDRAFT_CASE(TstManageBroker, ownersSettingsDecide)
UPDRAFT_CASE(TstManageBroker, aSessionFromCommandToHistory)
UPDRAFT_CASE(TstManageBroker, theCommandIsForOneMachineAndWhole)
UPDRAFT_CASE(TstManageBroker, settingsAreRead)
