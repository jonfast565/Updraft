// +--------------------------------------------------------------------------------------------------+
// | File:        AgentScreens.h                                                                      |
// | Description: What the agent's app shows, connected with each other: the tray icon, the window,   |
// |              screen sharing, restarts and messages.                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "EmbeddedAgent.h"
#include "updraft/ui/AgentWindow.h"
#include "updraft/ui/AppLife.h"
#include "updraft/ui/DeskController.h"
#include "updraft/ui/MakesRoom.h"
#include "updraft/ui/MessageController.h"
#include "updraft/ui/QuitSignals.h"
#include "updraft/ui/RestartController.h"
#include "updraft/ui/SingleInstance.h"
#include "updraft/ui/TrayController.h"
#include "updraft/ui_style/DockIcon.h"

#include <QApplication>
#include <QStringList>

// What the agent's app shows, connected with each other: the tray icon, the window, screen sharing, restarts and
// messages.
class AgentScreens
{
public:
    // "embedded" is the agent inside this process, or null.
    AgentScreens(QApplication& app, updraft::ui::SingleInstance& instance, const QStringList& agents,
                 EmbeddedAgent* embedded);
    void start(bool showWindow);

private:
    void showInTray();
    void openFromTray();
    void open(void (updraft::ui::TrayController::*request)(), updraft::ui::AgentDesk::Place place);
    void quitWithApp();
    void startAgain();
    bool isNeeded() const;
    updraft::ui::MakesRoom::Facts room() const;

    QApplication& m_app;
    updraft::ui::SingleInstance& m_instance;
    EmbeddedAgent* m_embedded;
    updraft::ui_style::DockIcon m_dockIcon;
    updraft::ui::QtAgentClient m_client;
    updraft::ui::TrayController m_tray;
    updraft::ui::AgentWindow m_window;
    updraft::ui::DeskController m_desk; // screen sharing, when an agent's owner turned it on
    updraft::ui::RestartController m_restarts;
    updraft::ui::MessageController m_messages;
    updraft::ui::AppLife m_life;
    updraft::ui::MakesRoom m_makesRoom;
    updraft::ui::QuitSignals m_quitSignals; // a kill lets go of the keyboard and mouse first
};
