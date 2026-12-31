// +--------------------------------------------------------------------------------------------------+
// | File:        VendorInstalls.h                                                                    |
// | Description: What vendors' installers put on this machine, as this agent wrote it down: which    |
// |              version, and how to take it off again.                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/ProductConfig.h"
#include "updraft/agent_install/Export.h"
#include "updraft/agent_install/InstallJob.h"
#include "updraft/agent_run/ExternalInstaller.h"
#include "updraft/agent_run/ExternalResult.h"
#include "updraft/base/Json.h"
#include "updraft/state/StateDb.h"

#include <string>

namespace updraft::agent
{

struct AgentConfig;

// What vendors' installers put on this machine, as this agent wrote it down: which version, and how to take it off
// again.
class UPDRAFT_AGENT_INSTALL_EXPORT VendorInstalls
{
public:
    VendorInstalls(const AgentConfig& config, StateDb& db)
        : m_config(config),
          m_db(db)
    {}

    base::Json record(const std::string& product) const;                // empty when none is here
    void note(const std::string& product, const InstallJob* job) const; // null: it is no vendor's install
    void forget(const std::string& product) const;                      // its uninstaller removed it
    std::string rollbackRefusal(const std::string& product) const;      // "" = the installed one can be taken off
    ExternalInstaller::Applications applications(const std::string& product, const ProductConfig* config) const;

    // Takes off what `record` describes.
    static ExternalResult remove(const base::Json& record, const std::string& os, const ExternalInstaller::Host& host);

private:
    static base::Json recordOf(const InstallJob& job);

    const AgentConfig& m_config;
    StateDb& m_db;
};

} // namespace updraft::agent
