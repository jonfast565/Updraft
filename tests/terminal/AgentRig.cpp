#include "AgentRig.h"

#include "support/Joined.h"
#include "support/TestLoop.h"
#include "support/TestUtil.h"
#include "updraft/agent_sessions/TerminalBroker.h"
#include "updraft/fleet/CommandBuilder.h"

using namespace updraft;
using namespace updraft::agent;

void AgentRig::make(bool canJoin)
{
    TerminalBroker::Options options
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

    if (canJoin)
    {
        options.access.connect = [this](const std::string&, const std::string&, const std::string& ticket)
        {
            REQUIRE(ticket == fleet::RelayTicket::agent("report", session));
            return link(true);
        };
    }

    TerminalBroker::Host host;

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

    broker = std::make_unique<TerminalBroker>(test::TestLoop::loop(), std::move(options), std::move(host));
}

fleet::Command AgentRig::command() const
{
    fleet::TerminalGrant grant;
    grant.session = session;
    grant.viewerKey = viewer.keys.publicKey;
    grant.relay = relay->scheme() + "://127.0.0.1:" + std::to_string(relay->port());
    const auto built = fleet::CommandBuilder::buildTerminal(grant, machineId, base::Time::now(), 0, 10);

    REQUIRE_MESSAGE(built.command, built.error);

    fleet::Command command = *built.command;
    command.account = "jon";

    return command;
}
