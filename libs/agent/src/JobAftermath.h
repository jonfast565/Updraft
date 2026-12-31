// +--------------------------------------------------------------------------------------------------+
// | File:        JobAftermath.h                                                                      |
// | Description: What follows once the InstallDesk is done with a job: what was chosen is settled,   |
// |              windows and the fleet hear of it, and the next one gets its turn.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Chosen.h"
#include "updraft/agent/ReleaseDesk.h"
#include "updraft/agent/SoftwareDesk.h"
#include "updraft/agent/Voice.h"
#include "updraft/agent/WorkControl.h"
#include "updraft/agent_install/InstallDesk.h"
#include "updraft/agent_install/InstallHost.h"

#include <functional>
#include <memory>
#include <string>
#include <utility>

namespace updraft::agent
{

class FleetSide;
class Rounds;

// What follows once the InstallDesk is done with a job: what was chosen is settled, windows and the fleet hear of it,
// and the next one gets its turn.
class JobAftermath
{
public:
    // Pointers: the engine makes these parts after this one.
    struct Around
    {
        Voice& voice;
        SoftwareDesk& software;
        Chosen& chosen;
        Rounds& rounds;
        FleetSide& fleet;
        const std::unique_ptr<WorkControl>& work;
        const std::unique_ptr<InstallDesk>& installs;
        const std::unique_ptr<ReleaseDesk>& releases;
    };

    explicit JobAftermath(const Around& around)
        : m_voice(around.voice),
          m_software(around.software),
          m_chosen(around.chosen),
          m_rounds(around.rounds),
          m_fleet(around.fleet),
          m_work(around.work),
          m_installs(around.installs),
          m_releases(around.releases)
    {}

    void ended(const InstallHost::Ended& end);
    void held(const std::string& reason);
    void removed(const InstallHost::Ended& end);
    void handedOff(const std::string& product); // to a restart

    void setRestartHook(std::function<void(const std::string& product)> hook) { m_restartHook = std::move(hook); }

private:
    void requestRestart(const std::string& product);

    Voice& m_voice;
    SoftwareDesk& m_software;
    Chosen& m_chosen;
    Rounds& m_rounds;
    FleetSide& m_fleet;
    const std::unique_ptr<WorkControl>& m_work;
    const std::unique_ptr<InstallDesk>& m_installs;
    const std::unique_ptr<ReleaseDesk>& m_releases;
    std::function<void(const std::string&)> m_restartHook;
};

} // namespace updraft::agent
