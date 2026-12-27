// +--------------------------------------------------------------------------------------------------+
// | File:        EmbeddedAgent.h                                                                     |
// | Description: The agent inside the window's own process (--embedded-agent): for one user, started |
// |              again when its settings change.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/AgentService.h"
#include "updraft/io/QtNetwork.h"
#include "updraft/io/QtReactor.h"

#include <memory>
#include <string>

// The agent inside the window's own process (--embedded-agent): for one user, started again when its settings change.
class EmbeddedAgent
{
public:
    EmbeddedAgent(updraft::io::QtReactor& reactor, std::string configFile)
        : m_reactor(reactor),
          m_file(std::move(configFile))
    {}

    bool start(std::string* why) { return begin(false, {}, why); }

    bool busy() { return m_service && m_service->engine().busy(); }

    const std::string& name() const { return m_name; }

private:
    bool begin(bool ownFile, const std::string& undone, std::string* why);
    void again(bool ownFile);
    updraft::io::QtReactor& m_reactor;
    // m_good: the file it last ran with
    std::string m_file;
    std::string m_name;
    std::string m_good;
    std::unique_ptr<updraft::io::QtNetwork> m_network; // a new one each time: another proxy
    std::unique_ptr<updraft::agent::AgentService> m_service;
};
