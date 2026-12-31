// +--------------------------------------------------------------------------------------------------+
// | File:        CommandIntake.h                                                                     |
// | Description: The agent's door for signed commands (fleet::CommandDoor), with the serials in the  |
// |              state database.                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent/TrustKeeper.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/fleet/CommandDoor.h"
#include "updraft/state/StateDb.h"

#include <optional>
#include <string>

namespace updraft::agent
{

// The agent's door for signed commands (fleet::CommandDoor), with the serials in the state database.
class UPDRAFT_AGENT_EXPORT CommandIntake
{
public:
    CommandIntake(StateDb& db, const AgentConfig& config, const TrustKeeper& trust)
        : m_db(db),
          m_config(config),
          m_trust(trust)
    {}

    // False when a serial in the database cannot be read: nothing may come in, or an old command could run again.
    bool readable() const;
    // The command, when it may run now: its serial is recorded first, so a crash in the middle can never replay it.
    fleet::VerifiedCommand take(const std::string& envelope, base::TimePoint now);
    std::optional<base::Json> refusal(const fleet::VerifiedCommand& v, const std::string& envelope,
                                      base::TimePoint now);
    void describe(base::Json* report) const;

private:
    std::optional<fleet::Serials> serials(const char* setting) const;

    StateDb& m_db;
    const AgentConfig& m_config;
    const TrustKeeper& m_trust;
    fleet::CommandDoor m_door;
};

} // namespace updraft::agent
