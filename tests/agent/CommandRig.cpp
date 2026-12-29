#include "CommandRig.h"

#include "support/TestAdmin.h"

#include "../../apps/updraft-fleet-server/FleetServer.h"
#include "../../apps/updraft-fleet-server/FleetSummary.h"
#include "Http.h"
#include "support/FleetServerTest.h"
#include "support/SealedScripts.h"
#include "support/Time.h"
#include "support/Url.h"
#include "updraft/agent/AgentEngine.h"
#include "updraft/agent/ReportFacts.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/CommandContext.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/fleet/SentCommand.h"
#include "updraft/fleet/SerialsJson.h"
#include "updraft/fleet/VerifiedCommand.h"

#include <cstdint>
#include <functional>
#include <string>

using namespace updraft;
using namespace updraft::agent;

FleetServer::Options CommandRig::serverOptions(std::uint16_t port)
{
    FleetServer::Options options;
    options.http.port = port;
    options.http.maxRequest = 256 * 1024;
    options.keepBodies = true;

    return options;
}

updraft::fleet::Command CommandRig::approvedFor(std::int64_t serial, const std::string& machine,
                                                updraft::fleet::CommandAction action)
{
    updraft::fleet::Command command;
    command.id = "cmd-" + std::to_string(serial);
    command.serial = serial;
    command.issued = updraft::base::Time::now() - std::chrono::seconds(30);
    command.expires = command.issued + std::chrono::hours(1);
    command.action = action;
    command.machines = { machine };

    return command;
}

bool CommandRig::init()
{
    std::string err;
    std::string why;

    if (!FleetServerTest::start(server, &err) || !f.init())
    {
        return false;
    }

    f.publish("1.0.0", f.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
    f.setPolicy(1, "1.0.0");
    cfg = f.config();
    cfg.report.url = "http://127.0.0.1:" + std::to_string(server.port()) + "/v1/report";
    ::updraft::test::TestMachines::letIn(server, cfg.stateDir);
    cfg.report.state = false;
    cfg.report.commands = true;
    me = machineHashOf(cfg);
    base = std::make_unique<::updraft::test::Url>("http://127.0.0.1:" + std::to_string(server.port()));
    return true;
}

std::string CommandRig::send(updraft::fleet::Command c)
{
    c.serial = ++serial;
    c.id = "cmd-" + std::to_string(c.serial);

    if (c.action == updraft::fleet::CommandAction::RunScript)
    {
        c.account = f.publisher.id();
        c = ::updraft::test::SealedScripts::of(c, { { me, ::updraft::test::TestMachines::keyOf(server, me) } },
                                               f.keys.secretKey);
    }

    const auto answer = Http::request("POST", base->resolved(::updraft::test::Url("/admin/commands")),
                                      ::updraft::test::TestAdmin::kToken, f.sign(c));

    return answer.status == 200 ? c.id : std::string();
}

bool CommandRig::until(AgentEngine& e, const std::function<bool()>& done, int ms)
{
    auto last = std::chrono::steady_clock::now() - std::chrono::seconds(1);

    const auto isDoneOrChecks = [&]
    {
        if (std::chrono::steady_clock::now() - last > std::chrono::milliseconds(200))
        {
            e.checkNow();
            last = std::chrono::steady_clock::now();
        }

        return done();
    };

    return ::updraft::test::Wait::waitFor(isDoneOrChecks, ms);
}
