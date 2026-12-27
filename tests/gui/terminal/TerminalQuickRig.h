// +--------------------------------------------------------------------------------------------------+
// | File:        TerminalQuickRig.h                                                                  |
// | Description: A remote terminal end to end: console, real server and agent, with keys typed and   |
// |              the screen read.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../../../apps/updraft-fleet-server/FleetServer.h"
#include "../support/GuiTestNetwork.h"
#include "../support/SessionConsole.h"
#include "support/Test.h"
#include "support/TestMachines.h"
#include "support/Wait.h"
#include "updraft/agent/AgentService.h"
#include "updraft/fleet_ui/TerminalDesk.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QSignalSpy>
#include <QTimer>

using namespace updraft;

class TerminalQuickRig
{
public:
    test::TempDir dir;
    test::TempDir home;
    test::Me me;
    std::unique_ptr<FleetServer> server;
    std::unique_ptr<test::TestNetwork> net;
    std::unique_ptr<agent::AgentService> agent;
    std::unique_ptr<test::SessionConsole> c;
    QTimer poll;

    explicit TerminalQuickRig(bool allowed = true, bool vouched = true, bool savedKey = true);

    ~TerminalQuickRig()
    {
        poll.stop();
        c.reset();
    }

    fleet_ui::TerminalDesk* desk() const { return static_cast<fleet_ui::TerminalDesk*>(c->desk()); }

    fleet_ui::TerminalPane* pane() const { return desk()->pane(); }

    QQuickItem* item() const { return test::QuickLook::item(c->w(), "terminal"); }

    std::string key() const { return test::TestMachines::keyOf(*server, agent->engine().machineId()); }

    bool shows(const QString& text, int ms = 10000) const
    {
        const auto done = [&]
        {
            return pane()->screenText().contains(text);
        };

        return test::Wait::waitFor(done, ms);
    }

    void start() const
    {
        REQUIRE_MESSAGE(c->click("start"), qPrintable(desk()->whyNot()));
        UPDRAFT_TRY(desk()->live() || !c->problem().isEmpty(), 15000);
        REQUIRE_MESSAGE(desk()->live(), qPrintable(c->problem()));
        UPDRAFT_TRY(item() && item()->hasActiveFocus(), 3000); // it has the keyboard at once
    }

    void press(int k, Qt::KeyboardModifiers m = {}) const { QTest::keyClick(c->w(), Qt::Key(k), m); }

    void type(const QString& line) const
    {
        c->type(line);
        press(Qt::Key_Return);
    }

    std::string history() const;
};
