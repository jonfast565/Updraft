// +--------------------------------------------------------------------------------------------------+
// | File:        ReleaseHost.h                                                                       |
// | Description: What a ReleaseDesk needs of the agent: its products, somebody who installs, and     |
// |              where to write things down.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent_config/ProductConfig.h"
#include "updraft/agent_install/InstallSpec.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"

#include <string>
#include <vector>

namespace updraft::agent
{

// What a ReleaseDesk needs of the agent: its products, somebody who installs, and where to write things down.
class UPDRAFT_AGENT_EXPORT ReleaseHost
{
public:
    virtual ~ReleaseHost() = default;

    virtual std::string machineHash() const = 0;
    virtual base::TimePoint now() const = 0;
    virtual const ProductConfig* productConfig(const std::string& product) const = 0;
    virtual std::vector<ProductConfig> products() const = 0;
    virtual bool mayChange(const std::string& product) const = 0; // the owner's own, or granted
    virtual bool enqueue(const InstallSpec& spec, std::string* err) = 0;
    virtual bool install(const std::string& product, const std::string& version, std::string* err) = 0; // a person's
    virtual void reevaluate() = 0; // look at the stored policy again

    // record: always kept in the history. log: from the owner's log level up.
    virtual void record(const std::string& level, const std::string& product, const std::string& message) = 0;
    virtual void log(const std::string& level, const std::string& product, const std::string& message) = 0;
    virtual void event(const std::string& name, const base::Json& params) = 0;
    virtual void changed() = 0; // the event with the whole state
};

} // namespace updraft::agent
