#include "DeskBrokerRig.h"

#include "support/Test.h"
#include "support/TestLoop.h"
#include "support/TestUtil.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_sessions/DeskBroker.h"
#include "updraft/base/Crypto.h"

using namespace updraft;
using namespace updraft::agent;

DeskBrokerRig::DeskBrokerRig(AgentConfig::Desktop config)
{
    DeskBroker::Options options
    {
        config,
        "https://fleet.example.com/",
        std::string(64, 'a'),
        me.get(),
        {},
        [](const std::string& session)
        {
            return "pass-" + session;
        }
    };

    DeskBroker::Host host;

    host.result = [this](const std::string& id, const std::string& outcome, const std::string& code)
    {
        results[id] = { outcome, code };
    };

    host.chunk = [this](const std::string&, const ScriptChunk& c)
    {
        output += c.data;
    };

    host.log = [this](const std::string&, const std::string& m)
    {
        history.push_back(m);
    };

    host.changed = [] {};

    host.able = [this]
    {
        ++able;
    };

    host.window = [this]
    {
        return window;
    };

    host.openApp = [this]
    {
        ++opened;
        return openProblem;
    };

    host.openHelper = [this](const std::string& p)
    {
        ++helpers;
        pass = p;
        return helperProblem;
    };

    host.lockScreen = [this]
    {
        ++locks;
    };

    host.attention = [this]
    {
        ++attentions;
        return std::string();
    };

    host.nobody = [this]
    {
        return nobody;
    };

    host.clock = [this]
    {
        return clock;
    };

    host.now = [this]
    {
        return now;
    };

    broker = std::make_unique<DeskBroker>(test::TestLoop::loop(), std::move(options), std::move(host));
}

void DeskBrokerRig::unattended(const std::string& state)
{
    UPDRAFT_COMPARE(broker->start(session(), "the envelope"), std::string());
    REQUIRE(helperHello(state)["offer"].isObject());
    REQUIRE(!helper("deskAnswer", base::Json().set("allow", true)).failed());
    REQUIRE(
        !helper("deskSign", base::Json().set("key", base::Crypto::toBase64(std::string(32, 'h'))).set("code", "123456"))
             .failed());
    REQUIRE(!helper("deskStarted", base::Json::Object()).failed());
}

fleet::Command DeskBrokerRig::session(fleet::DesktopGrant::Scope scope) const
{
    fleet::Command command;
    command.id = "cmd-1";
    command.action = fleet::CommandAction::Desktop;
    command.expires = now + std::chrono::minutes(10);
    command.desktop.session = std::string(32, '1');
    command.desktop.scope = scope;
    command.desktop.minutes = 480;
    command.desktop.viewerKey = std::string(32, 'v');
    command.desktop.relay = "wss://fleet.example.com:8445";

    return command;
}

std::string DeskBrokerRig::all() const
{
    std::string text = output;

    for (const std::string& h : history)
    {
        text += h + "\n";
    }

    return text;
}
