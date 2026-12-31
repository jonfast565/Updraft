// +--------------------------------------------------------------------------------------------------+
// | File:        TrustKeeper.h                                                                       |
// | Description: The one place in the agent that says whose signatures count: the root in the        |
// |              owner's agent.json, which is never written, and the newest trust file of that root, |
// |              or of one that followed it, which is kept in the state database.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/base/Json.h"
#include "updraft/fleet/ApprovedBy.h"
#include "updraft/model/Trust.h"
#include "updraft/state/StateDb.h"

#include <functional>
#include <string>

namespace updraft::agent
{

// The one place in the agent that says whose signatures count: the root in the owner's agent.json, which is never
// written, and the newest trust file of that root, or of one that followed it, which is kept in the state database.
class UPDRAFT_AGENT_EXPORT TrustKeeper
{
public:
    using Log = std::function<void(const std::string& level, const std::string& message)>;
    TrustKeeper(StateDb& db, const AgentConfig& config, Log log);
    void load(); // once the database is open; until then nobody is trusted

    const Trust& trust() const { return m_trust; }

    // For the tray app, to check one command again: the accounts that signed it, as this machine knows them.
    base::Json trustFor(const fleet::ApprovedBy& by) const;
    std::string machineHash() const; // from the root in agent.json: the id stays when the fleet's root changes

    // Takes over a trust file, from wherever it came. Nothing changes unless it could be saved; false when it has to
    // come again.
    bool take(const std::string& json, const std::string& sigFile, const std::string& roots);
    std::string etag() const; // of the last one the update source sent
    void setEtag(const std::string& etag);
    std::string seen() const; // SHA-256 of the last one looked at: nobody needs to send it again

    base::Json report() const; // {"root": fingerprint, "serial"[, "problem"]}

private:
    static Trust rooted(const AgentConfig& c);

    StateDb& m_db;
    const AgentConfig& m_config;
    Log m_log;
    Trust m_trust;
    std::string m_problem; // of the last file: refused, and why in one word
};

} // namespace updraft::agent
