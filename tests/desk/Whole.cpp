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
#include "updraft/agent/DeskEndpoint.h"
#include "updraft/agent_sessions/DeskBroker.h"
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

    agent::DeskBroker::Options options;
    options.config = { true, true, false, true, 60, 60, true };
    options.reportUrl = "http://127.0.0.1";
    options.machineId = rig.machineId;
    options.identity = me.get();

    options.ticket = [](const std::string& session)
    {
        return fleet::RelayTicket::agent("report", session);
    };

    agent::DeskBroker::Host host;

    host.result = [this](const std::string&, const std::string& outcome, const std::string& code)
    {
        result = { outcome, code };
    };

    host.chunk = [](const std::string&, const agent::ScriptChunk&) {};

    host.log = [this](const std::string&, const std::string& m)
    {
        history += m + "\n";
    };

    host.changed = [this]
    {
        if (socket)
        {
            socket->announce();
        }
    };

    host.trust = [this](const fleet::ApprovedBy&)
    {
        return *base::Json::parse(test::Operators::fleet({ &alex }).json());
    };

    host.openHelper = [this](const std::string& pass)
    {
        return start(pass);
    };

    host.lockScreen = [this]
    {
        ++locks;
    };

    broker = std::make_unique<agent::DeskBroker>(test::TestLoop::loop(), std::move(options), std::move(host));
    socket = std::make_unique<agent::DeskEndpoint>(test::TestLoop::loop(), *broker, base::AppPaths::Scope::User);

    std::string why;

    REQUIRE_MESSAGE(socket->listen(name(), &why), why);
}

std::string Whole::start(const std::string& pass)
{
    desk_helper::DeskHelper::Options options;
    options.agent = name();
    options.pass = pass;
    options.every = std::chrono::milliseconds(100);

    options.desktop = [this]
    {
        return std::make_unique<Borrowed>(rig.desktop);
    };

    options.systemCheck = [this](const std::string&, const ipc::Peer&)
    {
        return system;
    };

    const auto onLeft = [this]
    {
        ++left;
    };

    helper = std::make_unique<desk_helper::DeskHelper>(test::TestLoop::loop(), std::move(options), onLeft);
    helper->start();
    return {};
}

void Whole::ask()
{
    fleet::DesktopGrant grant;
    grant.session = rig.session;
    grant.scope = desk::Scope::Control;
    grant.minutes = 20;
    grant.viewerKey = rig.viewer.keys.publicKey;
    grant.relay = rig.url();
    const auto built = fleet::CommandBuilder::buildDesktop(grant, rig.machineId, base::Time::now(), 0, 15);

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
