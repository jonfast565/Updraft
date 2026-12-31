// +--------------------------------------------------------------------------------------------------+
// | File:        ReleaseCheck.h                                                                      |
// | Description: Whether a job may go on with the release it found: "" or why not.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_install/Export.h"
#include "updraft/agent_install/InstallHost.h"
#include "updraft/agent_install/InstallJob.h"
#include "updraft/base/Version.h"
#include "updraft/model/Manifest.h"
#include "updraft/state/StateDb.h"

#include <string>

namespace updraft::agent
{

// Whether a job may go on with the release it found: "" or why not. The signature is checked already; here it is about
// what the signed manifest says, this machine, and the version that is installed.
class UPDRAFT_AGENT_INSTALL_EXPORT ReleaseCheck
{
public:
    ReleaseCheck(const AgentConfig& config, StateDb& db, InstallHost& host)
        : m_config(config),
          m_db(db),
          m_host(host)
    {}

    std::string manifest(const InstallJob& job, const Manifest& manifest) const;
    std::string recalled(const std::string& product, const base::Version& version) const; // by the policy
    static std::string mode(const std::string& from,
                            const base::Version& target); // install, upgrade, downgrade or repair

private:
    std::string version(const InstallJob& job, const Manifest& manifest) const;
    // Empty when going from `from` back to `to` is undoing a recent update (see AgentConfig::undoWindowHours), else why
    // not.
    std::string undo(const std::string& product, const base::Version& from, const base::Version& to) const;

    const AgentConfig& m_config;
    StateDb& m_db;
    InstallHost& m_host;
};

} // namespace updraft::agent
