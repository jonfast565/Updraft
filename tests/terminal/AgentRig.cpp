#include "AgentRig.h"

#include "support/Joined.h"
#include "support/TestLoop.h"
#include "support/TestUtil.h"
#include "updraft/agent/TerminalBroker.h"
#include "updraft/fleet/CommandBuilder.h"

using namespace updraft;
using namespace updraft::agent;

void AgentRig::make(bool canJoin)
{
    TerminalBroker::Options o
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

    if (canJoin)
    {
        o.connect = [this](const std::string&, const std::string&, const std::string& ticket)
        {
            REQUIRE(ticket == fleet::RelayTicket::agent("report", session));
            return link(true);
        };
    }

    TerminalBroker::Host h;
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

    broker = std::make_unique<TerminalBroker>(test::TestLoop::loop(), std::move(o), std::move(h));
}

fleet::Command AgentRig::command() const
{
    fleet::TerminalGrant g;
    g.session = session;
    g.viewerKey = viewer.keys.publicKey;
    g.relay = relay->scheme() + "://127.0.0.1:" + std::to_string(relay->port());
    const auto built = fleet::CommandBuilder::buildTerminal(g, machineId, base::Time::now(), 0, 10);
    REQUIRE_MESSAGE(built.command, built.error);
    fleet::Command c = *built.command;
    c.account = "jon";
    return c;
}
