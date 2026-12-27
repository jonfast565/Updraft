// +--------------------------------------------------------------------------------------------------+
// | File:        AgentApp.h                                                                          |
// | Description: The agent's window and tray icon as an app: its command line, which agents it talks |
// |              to, and the agent inside itself with --embedded-agent.                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "EmbeddedAgent.h"
#include "updraft/io/QtReactor.h"
#include "updraft/ui/SingleInstance.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QStringList>

#include <memory>

// The agent's window and tray icon as an app: its command line, which agents it talks to, and the agent inside itself
// with --embedded-agent.
class AgentApp
{
public:
    explicit AgentApp(QApplication& app);
    int run();

private:
    void readOptions();
    bool startEmbedded();
    QStringList agents() const;

    QApplication& m_app;
    QCommandLineParser m_parser;
    std::unique_ptr<updraft::ui::SingleInstance> m_instance; // called after the app, so made once that has its name
    updraft::io::QtReactor m_reactor;                        // the embedded agent's loop (before it, so it goes last)
    std::unique_ptr<EmbeddedAgent> m_embedded;
};
