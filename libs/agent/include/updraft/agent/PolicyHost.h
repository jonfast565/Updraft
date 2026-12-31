// +--------------------------------------------------------------------------------------------------+
// | File:        PolicyHost.h                                                                        |
// | Description: What a PolicyDesk needs of the agent: who this machine is, where to write things    |
// |              down, and what follows from an answer of the update source.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/model/Policy.h"

#include <string>

namespace updraft::agent
{

// What a PolicyDesk needs of the agent: who this machine is, where to write things down, and what follows from an
// answer of the update source.
class UPDRAFT_AGENT_EXPORT PolicyHost
{
public:
    virtual ~PolicyHost() = default;

    virtual std::string machineHash() const = 0;
    virtual base::TimePoint now() const = 0;

    // record: always kept in the history. log: from the owner's log level up.
    virtual void record(const std::string& level, const std::string& message) = 0;
    virtual void log(const std::string& level, const std::string& message) = 0;
    virtual void event(const std::string& name, const base::Json& params) = 0;

    virtual void trustTaken() = 0;     // whose signatures count may have changed
    virtual void catalogueTaken() = 0; // there is a new one
    virtual void apply(const Policy& policy) = 0;

    virtual void checkAgain() = 0;  // soon: something was published while a check was under way
    virtual void checkEnding() = 0; // whatever came of it, and before the desk is free again
    virtual void checkEnded() = 0;
};

} // namespace updraft::agent
