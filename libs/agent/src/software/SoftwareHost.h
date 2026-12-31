// +--------------------------------------------------------------------------------------------------+
// | File:        SoftwareHost.h                                                                      |
// | Description: What the software classes ask of the agent as a whole.                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Chosen.h"
#include "updraft/agent_install/InstallSpec.h"
#include "updraft/base/Json.h"

#include <string>

namespace updraft::agent
{

// What the software classes ask of the agent as a whole.
class SoftwareHost
{
public:
    virtual ~SoftwareHost() = default;
    virtual bool paused() const = 0;
    virtual std::string deferralReason() const = 0; // "" = automatic work may run now
    virtual bool busy() const = 0;
    virtual bool install(Chosen::By by, const std::string& product, const std::string& version, std::string* err) = 0;
    virtual bool enqueue(const InstallSpec& spec, std::string* err) = 0;
    virtual std::string machine() const = 0;         // what reports call this machine
    virtual void send(const base::Json& record) = 0; // to the fleet
};

} // namespace updraft::agent
