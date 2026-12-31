// +--------------------------------------------------------------------------------------------------+
// | File:        DeskBrokerRig.h                                                                     |
// | Description: A test setup for remote desktop sessions that plays the agent's surroundings and    |
// |              the unattended helper.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/Joined.h"
#include "support/TempDir.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_sessions/DeskBroker.h"
#include "updraft/base/Crypto.h"

#include <map>

using namespace updraft;
using namespace updraft::agent;

struct DeskBrokerRig
{
    test::TempDir dir;
    DeskBroker::Clock::time_point clock = DeskBroker::Clock::now();
    base::TimePoint now = base::Time::now();
    std::map<std::string, std::pair<std::string, std::string>> results;
    std::vector<std::string> history;
    std::string output;
    bool nobody = false;
    int opened = 0;
    std::string openProblem = "not here";
    std::string pass;
    std::string helperProblem;
    int helpers = 0;
    int locks = 0;
    int attentions = 0;
    int able = 0;       // how often what it can do was said to be different
    bool window = true; // the app is installed
    base::Crypto::KeyPair machine = base::Crypto::generateKeyPair();
    std::unique_ptr<MachineIdentity> me = test::Joined::in(dir.path(), std::string(64, 'a'), machine);
    std::unique_ptr<DeskBroker> broker;

    explicit DeskBrokerRig(AgentConfig::Desktop config = { true, true, true, true, 60, 60 });

    base::Json hello(const std::string& state = "active", const std::string& view = {}, const std::string& control = {})
    {
        base::Json json;
        const auto handle =
            broker->handle("deskHello", json.set("state", state).set("view", view).set("control", control));

        REQUIRE(!handle.failed());
        return handle.result;
    }

    // The helper's side, with the pass it was started with.
    ipc::Reply helper(const std::string& method, base::Json p)
    {
        return broker->handle(method, p.set("id", "cmd-1").set("helper", pass));
    }

    base::Json helperHello(const std::string& state)
    {
        const auto currentHelper =
            helper("deskHello", base::Json().set("state", state).set("view", "").set("control", ""));

        REQUIRE_MESSAGE(!currentHelper.failed(), currentHelper.error);
        return currentHelper.result;
    }

    // From the command to a session that runs.
    void unattended(const std::string& state);

    ipc::Reply call(const std::string& method, base::Json p) { return broker->handle(method, p.set("id", "cmd-1")); }

    fleet::Command session(fleet::DesktopGrant::Scope scope = fleet::DesktopGrant::Scope::Control) const;

    fleet::Command macro() const
    {
        fleet::Command command = session();
        command.action = fleet::CommandAction::Macro;
        command.macro = *fleet::Macro::parse(R"({"name":"Hi","steps":[{"text":"secret words"}]})", nullptr);

        return command;
    }

    std::string all() const;
};
