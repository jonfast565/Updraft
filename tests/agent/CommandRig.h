// +--------------------------------------------------------------------------------------------------+
// | File:        CommandRig.h                                                                        |
// | Description: An agent that reports to `server` and takes commands: each check (checkNow) asks    |
// |              the relay for new ones.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../../libs/fleet_server/src/FleetServer.h"
#include "Fixture.h"
#include "Http.h"
#include "support/TestAdmin.h"
#include "support/Url.h"
#include "updraft/agent/AgentEngine.h"
#include "updraft/agent_config/AgentConfig.h"

#include <cstdint>
#include <functional>
#include <string>

using namespace updraft;
using namespace updraft::agent;
using namespace agenttest;

// An agent that reports to `server` and takes commands: each check (checkNow) asks the relay for new ones.
struct CommandRig
{
    static FleetServer::Options serverOptions(std::uint16_t port = 0);

    // A command for the fixture's one machine (its hashed id, as the agent computes it)
    static std::string machineHashOf(const AgentConfig& cfg)
    {
        return std::string(agenttest::Fixture::machineHash(cfg));
    }

    static updraft::fleet::Command approvedFor(std::int64_t serial, const std::string& machine,
                                               updraft::fleet::CommandAction action);

    // One machine's answer to a command, as the relay has it: {outcome, code, final, ...}.
    static ::updraft::base::Json machineResult(const ::updraft::test::Url& base, const std::string& id)
    {
        return Http::request("GET", base.resolved(::updraft::test::Url("/admin/commands/" + id + "/machines")),
                             ::updraft::test::TestAdmin::kToken)
            .body["machines"][0];
    }

    static updraft::fleet::Command jobCommand(std::int64_t serial, const std::string& machine,
                                              updraft::fleet::JobControl::Op op, const std::string& target)
    {
        auto approved = approvedFor(serial, machine, updraft::fleet::CommandAction::Job);
        approved.job = { op, target };

        return approved;
    }

    explicit CommandRig(const FleetServer::Options& options = serverOptions())
        : server(options)
    {}

    FleetServer server;
    Fixture f;
    AgentConfig cfg;
    std::string me;
    std::unique_ptr<::updraft::test::Url> base;
    std::int64_t serial = 10;

    bool init();

    // Signs and relays it (the next serial); its id.
    std::string send(updraft::fleet::Command c);

    std::string job(updraft::fleet::JobControl::Op op, const std::string& target)
    {
        return send(jobCommand(0, me, op, target));
    }

    // Asks the relay again every 200 ms until `done`, as the agent would at each report.
    bool until(AgentEngine& e, const std::function<bool()>& done, int ms = 20000);

    ::updraft::base::Json result(const std::string& id) const { return machineResult(*base, id); }
};
