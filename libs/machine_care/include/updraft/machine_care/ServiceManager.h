// +--------------------------------------------------------------------------------------------------+
// | File:        ServiceManager.h                                                                    |
// | Description: What a system calls a service, for the agent's own: its definition, where that      |
// |              goes, and the commands.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Os.h"
#include "updraft/machine_care/Export.h"
#include "updraft/machine_care/ServiceSpec.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace updraft::agent
{

// What a system calls a service, for the agent's own: its definition, where that goes, and the commands. A class for
// each system. They only put text together and run nothing, so all of them are tested everywhere.
class UPDRAFT_MACHINE_CARE_EXPORT ServiceManager
{
public:
    using Command = std::vector<std::string>; // the program and its arguments; empty: there is none

    struct Account
    {
        std::string home;
        std::int64_t user = -1;
    };

    explicit ServiceManager(Account account);
    ServiceManager(const ServiceManager&) = delete;
    ServiceManager& operator=(const ServiceManager&) = delete;
    virtual ~ServiceManager();

    static std::unique_ptr<ServiceManager> forSystem(base::Os os, Account account);
    static std::unique_ptr<ServiceManager> here();

    virtual std::string definition(const ServiceSpec& s) const = 0; // "" when a path can't go in

    virtual std::string file(Scope) const { return {}; } // where the definition goes; "" where it is no file

    virtual std::string log(Scope) const { return {}; } // where it writes, when the definition has to say it

    virtual Command start(Scope) const { return {}; } // one that was just written, from now on

    virtual Command restart(Scope scope) const = 0;

    virtual Command stop(Scope) const { return {}; } // and not started again; empty: the file is all

    // Before the agent's files are replaced. POSIX needs none: that can be done under a running process, and the
    // restart replaces it.
    virtual Command stopForUpdate(Scope) const { return {}; }

    virtual std::string howToStart(Scope) const { return {}; } // for whoever installed it by hand

protected:
    const Account& account() const { return m_account; }

private:
    Account m_account;
};

} // namespace updraft::agent
