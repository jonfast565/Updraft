// +--------------------------------------------------------------------------------------------------+
// | File:        PolicySide.h                                                                        |
// | Description: The agent as the PolicyDesk sees it.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "fleet/FleetSide.h"
#include "Rounds.h"
#include "start/RunningParts.h"
#include "updraft/agent/Catalogue.h"
#include "updraft/agent/PolicyHost.h"
#include "updraft/agent/SoftwareDesk.h"
#include "updraft/agent/SoftwareIcons.h"
#include "updraft/agent/TrustKeeper.h"
#include "updraft/agent/Voice.h"
#include "updraft/agent_install/InstallDesk.h"

#include <memory>

namespace updraft::agent
{

// The agent as the PolicyDesk sees it.
class PolicySide : public PolicyHost
{
public:
    struct Around
    {
        Voice& voice;
        TrustKeeper& trust;
        Catalogue& catalogue;
        SoftwareIcons& icons;
        SoftwareDesk& software;
        FleetSide& fleet;
        Rounds& rounds;
        const RunningParts& parts;
        const std::unique_ptr<InstallDesk>& installs;
    };

    explicit PolicySide(const Around& around)
        : m_around(around)
    {}

    std::string machineHash() const override { return m_around.trust.machineHash(); }

    base::TimePoint now() const override { return m_around.voice.now(); }

    void record(const std::string& level, const std::string& message) override
    {
        m_around.voice.record(level, {}, message);
    }

    void log(const std::string& level, const std::string& message) override { m_around.voice.log(level, {}, message); }

    void event(const std::string& name, const base::Json& params) override { m_around.voice.event(name, params); }

    void trustTaken() override
    {
        m_around.fleet.nearby().share();
        m_around.fleet.link().trustChanged();

        if (m_around.parts.files)
        {
            m_around.parts.files->trustChanged();
        }
    }

    void catalogueTaken() override
    {
        m_around.software.refresh();
        m_around.icons.keepOnly(m_around.catalogue.icons());
    }

    void apply(const Policy& policy) override { m_around.rounds.apply(policy); }

    void checkAgain() override { m_around.rounds.checkSoon(); }

    // After a check that failed, too: a fleet with nothing published yet still sees its machines, and what was queued
    // while the server was unreachable goes out.
    void checkEnding() override
    {
        m_around.fleet.report();
        m_around.fleet.link().flush();
    }

    void checkEnded() override
    {
        m_around.fleet.inbox().settle();
        m_around.voice.event("checkFinished", base::Json::Object{});
        m_around.voice.changed();
        m_around.installs->pump();
        m_around.rounds.idleWhenDone();
    }

private:
    const Around m_around;
};

} // namespace updraft::agent
