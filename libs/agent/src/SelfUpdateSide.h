// +--------------------------------------------------------------------------------------------------+
// | File:        SelfUpdateSide.h                                                                    |
// | Description: The agent as its SelfUpdate sees it.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Rounds.h"
#include "software/OwnWindow.h"
#include "updraft/agent/SoftwareDesk.h"
#include "updraft/agent/Voice.h"
#include "updraft/agent_install/InstallDesk.h"
#include "updraft/agent_install/SelfUpdate.h"

#include <memory>
#include <string>
#include <utility>

namespace updraft::agent
{

// The agent as its SelfUpdate sees it.
class SelfUpdateSide : public SelfUpdate::Host
{
public:
    struct Around
    {
        Voice& voice;
        Rounds& rounds;
        const std::unique_ptr<InstallDesk>& installs;
    };

    explicit SelfUpdateSide(const Around& around)
        : m_around(around)
    {}

    void selfUpdateLog(const std::string& level, const std::string& product, const std::string& message) override
    {
        m_around.voice.record(level, product, message);
    }

    void selfUpdateEvent(const std::string& name, const base::Json& params) override
    {
        m_around.voice.event(name, params);
    }

    void selfUpdateBadVersion(const std::string& product, const std::string& version) override
    {
        if (version.empty())
        {
            m_around.installs->forgetFailure(product);
        }
        else
        {
            m_around.installs->noteFailure(product, version);
        }
    }

    void selfUpdateSettled() override
    {
        m_around.voice.changed();
        m_around.rounds.settled();
    }

private:
    const Around m_around;
};

} // namespace updraft::agent
