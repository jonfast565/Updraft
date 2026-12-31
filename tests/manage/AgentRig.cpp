#include "AgentRig.h"

#include "support/Joined.h"
#include "support/TestLoop.h"
#include "support/TestUtil.h"
#include "updraft/agent_sessions/ManageBroker.h"
#include "updraft/fleet/CommandBuilder.h"

using namespace updraft;
using namespace updraft::agent;

void AgentRig::make()
{
    ManageBroker::Options options
    {
        config,
        {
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
        }
    };

    options.access.connect = [this](const std::string&, const std::string&, const std::string&)
    {
        return link(true);
    };

    options.machine = fake();

    ManageBroker::Host host;

    host.result = [this](const std::string& id, const std::string& outcome, const std::string& code)
    {
        results[id] = outcome + "/" + code;
    };

    host.chunk = [this](const std::string&, const ScriptChunk& c)
    {
        history += c.data;
    };

    host.log = [this](const std::string&, const std::string& m)
    {
        history += m + "\n";
    };

    host.notice = [this](const std::string& t)
    {
        notices += t + "\n";
    };

    broker = std::make_unique<ManageBroker>(test::TestLoop::loop(), std::move(options), std::move(host));
}

fleet::Command AgentRig::command() const
{
    fleet::ManageGrant grant;
    grant.session = session;
    grant.viewerKey = viewer.keys.publicKey;
    grant.relay = relay->scheme() + "://127.0.0.1:" + std::to_string(relay->port());
    grant.control = control;
    const auto built = fleet::CommandBuilder::buildManage(grant, machineId, base::Time::now(), 0, 10);

    REQUIRE_MESSAGE(built.command, built.error);

    fleet::Command command = *built.command;
    command.account = "jon";

    return command;
}
