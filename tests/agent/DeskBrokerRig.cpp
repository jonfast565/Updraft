#include "DeskBrokerRig.h"

#include "support/Test.h"
#include "support/TestLoop.h"
#include "support/TestUtil.h"
#include "updraft/agent/AgentConfig.h"
#include "updraft/agent/DeskBroker.h"
#include "updraft/base/Crypto.h"

using namespace updraft;
using namespace updraft::agent;

DeskBrokerRig::DeskBrokerRig(AgentConfig::Desktop config)
{
    DeskBroker::Options o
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

    DeskBroker::Host h;
    h.result = [this](const std::string& id, const std::string& outcome, const std::string& code)
    {
        results[id] = { outcome, code };
    };

    h.chunk = [this](const std::string&, const ScriptChunk& c)
    {
        output += c.data;
    };

    h.log = [this](const std::string&, const std::string& m)
    {
        history.push_back(m);
    };

    h.changed = [] {};
    h.openApp = [this]
    {
        ++opened;
        return openProblem;
    };

    h.openHelper = [this](const std::string& p)
    {
        ++helpers;
        pass = p;
        return helperProblem;
    };

    h.lockScreen = [this]
    {
        ++locks;
    };

    h.attention = [this]
    {
        ++attentions;
        return std::string();
    };

    h.nobody = [this]
    {
        return nobody;
    };

    h.clock = [this]
    {
        return clock;
    };

    h.now = [this]
    {
        return now;
    };

    broker = std::make_unique<DeskBroker>(test::TestLoop::loop(), std::move(o), std::move(h));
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
    fleet::Command c;
    c.id = "cmd-1";
    c.action = fleet::CommandAction::Desktop;
    c.expires = now + std::chrono::minutes(10);
    c.desktop.session = std::string(32, '1');
    c.desktop.scope = scope;
    c.desktop.minutes = 480;
    c.desktop.viewerKey = std::string(32, 'v');
    c.desktop.relay = "wss://fleet.example.com:8445";
    return c;
}

std::string DeskBrokerRig::all() const
{
    std::string s = output;

    for (const std::string& h : history)
    {
        s += h + "\n";
    }

    return s;
}
