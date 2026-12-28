// +--------------------------------------------------------------------------------------------------+
// | File:        ManageQuickRig.h                                                                    |
// | Description: The console managing a machine's services and processes through a real server and   |
// |              agent.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../../../apps/updraft-fleet-server/FleetServer.h"
#include "../../manage/World.h"
#include "../support/GuiTestNetwork.h"
#include "../support/SessionConsole.h"
#include "updraft/agent/AgentService.h"
#include "updraft/fleet_ui/ManageDesk.h"

#include <QGuiApplication>
#include <QTimer>

using namespace updraft;

class ManageQuickRig
{
public:
    test::TempDir dir;
    test::Me me;
    managetest::World world;
    std::unique_ptr<FleetServer> server;
    std::unique_ptr<test::TestNetwork> net;
    std::unique_ptr<agent::AgentService> agent;
    std::unique_ptr<test::SessionConsole> c;
    QTimer poll;

    explicit ManageQuickRig(bool allowed = true, bool control = true);

    ~ManageQuickRig()
    {
        poll.stop();
        c.reset();
    }

    void fill();

    fleet_ui::ManageDesk* desk() const { return static_cast<fleet_ui::ManageDesk*>(c->desk()); }

    void start(bool control) const;

    std::string history() const;

    std::vector<std::string> told()
    {
        const std::lock_guard guard(world.lock);

        return world.told;
    }

    static QStringList column(const fleet_ui::RowsModel* rows, int at);
};
