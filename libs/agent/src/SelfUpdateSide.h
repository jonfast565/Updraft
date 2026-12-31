// +--------------------------------------------------------------------------------------------------+
// | File:        SelfUpdateSide.h                                                                    |
// | Description: The engine, as its SelfUpdate sees it.                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "software/OwnWindow.h"
#include "updraft/agent/AgentEngine.h"
#include "updraft/agent/SoftwareDesk.h"
#include "updraft/agent_install/InstallDesk.h"
#include "updraft/agent_install/SelfUpdate.h"

#include <string>
#include <utility>

namespace updraft::agent
{

// The engine, as its SelfUpdate sees it.
class AgentEngine::SelfUpdateSide : public SelfUpdate::Host
{
public:
    explicit SelfUpdateSide(AgentEngine& engine)
        : m_engine(engine)
    {}

    void selfUpdateLog(const std::string& level, const std::string& product, const std::string& message) override
    {
        m_engine.record(level, product, message);
    }

    void selfUpdateEvent(const std::string& name, const base::Json& params) override
    {
        m_engine.emitEvent(name, params);
    }

    void selfUpdateBadVersion(const std::string& product, const std::string& version) override
    {
        if (version.empty())
        {
            m_engine.m_installs->forgetFailure(product);
        }
        else
        {
            m_engine.m_installs->noteFailure(product, version);
        }
    }

    void selfUpdateSettled() override
    {
        m_engine.m_voice.changed();

        if (m_engine.m_software->window().due())
        {
            m_engine.m_openTimer.start(
                m_engine.m_software->window().checkEvery()); // it closed for the version that runs now
        }

        if (m_engine.m_started)
        {
            m_engine.m_installs->pump();
        }

        if (std::exchange(m_engine.m_checkWhenSettled, false))
        {
            m_engine.checkNow();
        }
    }

private:
    AgentEngine& m_engine;
};

} // namespace updraft::agent
