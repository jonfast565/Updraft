// The agent's helper for a screen nobody sits at, against the agent's own broker and socket and a real relay: from the
// signed command to the lock.
#include "Whole.h"

#include "Borrowed.h"
#include "support/Joined.h"
#include "support/Operators.h"
#include "support/RootText.h"
#include "support/Test.h"
#include "support/TestLoop.h"
#include "support/TestUtil.h"
#include "updraft/agent/DeskBroker.h"
#include "updraft/agent/DeskEndpoint.h"
#include "updraft/base/AppPaths.h"
#include "updraft/desk_helper/DeskHelper.h"
#include "updraft/fleet/CommandBuilder.h"

using namespace updraft;
using namespace updraft::desk;

Whole::Whole()
{
    me = test::Joined::in(dir.path(), rig.machineId, rig.machine);
    rig.desktop.setSession(SessionState::NoUser);
    REQUIRE(rig.startRelay());
    agent::DeskBroker::Options o;
    o.config = { true, true, false, true, 60, 60, true };
    o.reportUrl = "http://127.0.0.1";
    o.machineId = rig.machineId;
    o.identity = me.get();
    o.ticket = [](const std::string& session)
    {
        return fleet::RelayTicket::agent("report", session);
    };

    agent::DeskBroker::Host h;
    h.result = [this](const std::string&, const std::string& outcome, const std::string& code)
    {
        result = { outcome, code };
    };

    h.chunk = [](const std::string&, const agent::ScriptChunk&) {};
    h.log = [this](const std::string&, const std::string& m)
    {
        history += m + "\n";
    };

    h.changed = [this]
    {
        if (socket)
        {
            socket->announce();
        }
    };

    h.trust = [this](const fleet::ApprovedBy&)
    {
        return *base::Json::parse(test::Operators::fleet({ &alex }).json());
    };

    h.openHelper = [this](const std::string& pass)
    {
        return start(pass);
    };

    h.lockScreen = [this]
    {
        ++locks;
    };

    broker = std::make_unique<agent::DeskBroker>(test::TestLoop::loop(), std::move(o), std::move(h));
    socket = std::make_unique<agent::DeskEndpoint>(test::TestLoop::loop(), *broker, base::AppPaths::Scope::User);
    std::string why;
    REQUIRE_MESSAGE(socket->listen(name(), &why), why);
}

std::string Whole::start(const std::string& pass)
{
    desk_helper::DeskHelper::Options o;
    o.agent = name();
    o.pass = pass;
    o.every = std::chrono::milliseconds(100);
    o.desktop = [this]
    {
        return std::make_unique<Borrowed>(rig.desktop);
    };

    o.systemCheck = [this](const std::string&, const ipc::Peer&)
    {
        return system;
    };

    const auto onLeft = [this]
    {
        ++left;
    };

    helper = std::make_unique<desk_helper::DeskHelper>(test::TestLoop::loop(), std::move(o), onLeft);
    helper->start();
    return {};
}

void Whole::ask()
{
    fleet::DesktopGrant g;
    g.session = rig.session;
    g.scope = desk::Scope::Control;
    g.minutes = 20;
    g.viewerKey = rig.viewer.keys.publicKey;
    g.relay = rig.url();
    const auto built = fleet::CommandBuilder::buildDesktop(g, rig.machineId, base::Time::now(), 0, 15);
    REQUIRE_MESSAGE(built.command, built.error);
    command = *built.command;
    command.account = alex.id();
    UPDRAFT_COMPARE(broker->start(command, test::Operators::sign(command, alex)), std::string());
}

void Whole::live()
{
    ask();
    rig.startViewer();
    const auto done = [&]
    {
        return rig.pictures > 1;
    };

    UPDRAFT_TRY_MESSAGE(rig.waitFor(done, 1), (history + rig.said()), 15000);
}
