// +--------------------------------------------------------------------------------------------------+
// | File:        MacAccounts.h                                                                       |
// | Description: On a Mac, reads and changes the local accounts and their administrator rights.      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/machine_care/AccountSystem.h"
#include "updraft/machine_care/Export.h"
#include "updraft/model/AccountReport.h"

#include <functional>
#include <string>
#include <string_view>

namespace updraft::agent
{

class UPDRAFT_MACHINE_CARE_EXPORT MacAccounts : public AccountSystem
{
public:
    using Last = std::function<std::string(const std::string& name)>; // as AccountReport::Account::last

    MacAccounts(Exec exec, Last last, unsigned ownUid)
        : m_exec(std::move(exec)),
          m_last(std::move(last)),
          m_own(ownUid)
    {}

    AccountReport read() override;
    std::string apply(const Change& c) override;
    static Is enabledFrom(std::string_view pwpolicy);   // pwpolicy -u NAME authentication-allowed
    static Is adminFrom(std::string_view dsmemberutil); // dsmemberutil checkmembership -U NAME -G admin

private:
    Exec m_exec;
    Last m_last;
    unsigned m_own;
};

} // namespace updraft::agent
