// +--------------------------------------------------------------------------------------------------+
// | File:        CommandHost.h                                                                       |
// | Description: What commands ask of the agent as a whole: its own public operations, so that every |
// |              normal safeguard stays.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/CommandOrder.h"

#include <string>
#include <vector>

namespace updraft::agent
{

// What commands ask of the agent as a whole: its own public operations, so that every normal safeguard stays. `command`
// is the id of the one that asks, under which an install's log goes.
class CommandHost
{
public:
    virtual ~CommandHost() = default;
    virtual void checkNow() = 0;
    virtual void setPaused(bool paused) = 0;
    virtual std::string deferralReason() const = 0; // "" = automatic work may run now
    virtual std::vector<std::string> productNames() const = 0;
    virtual void acceptLicense(const std::string& product, const std::string& licence) = 0;
    virtual bool install(const std::string& product, const std::string& version, const std::string& command) = 0;
    virtual bool rollback(const std::string& product, const std::string& version, const std::string& command) = 0;

    // A product this machine does not have: "" when the catalogue lets it in (an install then chooses it), else
    // no-product, not-granted or system-package. installLater() looks at the update source first and then runs the
    // install again.
    virtual std::string offerRefusal(const std::string& product) const = 0;
    virtual bool installLater(const CommandOrder& order) = 0;

    // "" when it is under way, else why not. *later: its result follows.
    virtual std::string uninstall(const std::string& product, const std::string& command, bool* later) = 0;
};

} // namespace updraft::agent
