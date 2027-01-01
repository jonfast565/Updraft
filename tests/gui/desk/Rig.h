// +--------------------------------------------------------------------------------------------------+
// | File:        Rig.h                                                                               |
// | Description: Everything between the operator and the person at the machine.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../../../libs/fleet_server/src/FleetServer.h"
#include "../support/GuiTestNetwork.h"
#include "../support/SessionConsole.h"
#include "DeskQuickSink.h"
#include "support/Test.h"
#include "support/TestMachines.h"
#include "support/Wait.h"
#include "updraft/agent/AgentService.h"
#include "updraft/desk/TestDesktop.h"
#include "updraft/session_ui/DesktopDesk.h"
#include "updraft/sound/TestSoundDevices.h"
#include "updraft/ui/DeskController.h"

#include <QTimer>

using namespace updraft;

// Everything between the operator and the person at the machine.
class Rig
{
public:
    test::TempDir dir;
    test::Me me;
    QSettings traySettings{ QString::fromStdString(dir.filePath("tray.ini")), QSettings::IniFormat };
    DeskQuickSink sink;
    notify::Notifier notifier{ &sink, &traySettings };
    // made up, both: nothing of this computer is heard
    std::shared_ptr<sound::TestSoundDevices> soundThere = std::make_shared<sound::TestSoundDevices>();
    std::shared_ptr<sound::TestSoundDevices> soundHere = std::make_shared<sound::TestSoundDevices>();
    std::unique_ptr<FleetServer> server;
    std::unique_ptr<test::TestNetwork> net;
    std::unique_ptr<agent::AgentService> agent;
    std::unique_ptr<ui::DeskController> tray;
    std::unique_ptr<test::SessionConsole> c;
    desk::TestDesktop screen
    {
        desk::TestDesktop::Options
        {
            960,
            540,
            2,
            60,
            true
        }
    }; // outlives the controller, to be looked at afterwards
    std::atomic<bool> prepared{ true };                 // false: the desktop lacks what screen sharing needs
    std::atomic<desk::TestDesktop*> desktop{ nullptr }; // set once the controller has it
    QTimer poll;

    // `system`: the tray app is told that the system serves the agent's socket, as it does a machine-wide agent's.
    explicit Rig(const std::string& desktopSettings, bool relay = true, bool system = true, bool vouched = true,
                 bool ready = true);

    void vouchAs(const std::string& name)
    {
        test::Vouching::by(me.fleet, me.who, *server, agent->engine().machineId(), name);
    }

    ~Rig()
    {
        poll.stop();
        c.reset();
        tray.reset();
    }

    fleet_ui::DesktopDesk* desk() const { return static_cast<fleet_ui::DesktopDesk*>(c->desk()); }

    fleet_ui::DeskPane* pane() const { return desk()->pane(); }

    QQuickItem* item() const { return test::QuickLook::item(c->w(), "desk"); }

    QPoint middle() const { return item()->mapToScene({ item()->width() / 2, item()->height() / 2 }).toPoint(); }

    std::string key() const { return test::TestMachines::keyOf(*server, agent->engine().machineId()); }

    void ask() const { REQUIRE_MESSAGE(c->click("start"), qPrintable(desk()->whyNot())); }

    void live(bool control); // asked and allowed, and control is taken where it can be
    void take() const;       // control, with the button

    void clickScreen() const { QTest::mouseClick(c->w(), Qt::LeftButton, {}, middle()); }

    void key(int k) const { QTest::keyClick(c->w(), Qt::Key(k)); }

    void consent(bool allow) { consent(allow ? "allow" : "deny"); }

    void consent(const char* button)
    {
        UPDRAFT_TRY_MESSAGE(tray->consent() != nullptr,
                            qPrintable(desk()->problem() + "\n" + QString::fromStdString(history())), 10000);
        test::Wait::wait(50);
        REQUIRE(test::QuickLook::click(tray->consent()->window(), button));
        c->w()->requestActivate(); // both people are at the same screen here
    }

    std::string history() const;
};
