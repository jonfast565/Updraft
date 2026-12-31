// +--------------------------------------------------------------------------------------------------+
// | File:        AccountStart.h                                                                      |
// | Description: The accounts of this machine, and administrator rights for a time.                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PartContext.h"
#include "updraft/machine_care/AccountKeeper.h"

#include <functional>
#include <memory>

namespace updraft::agent
{

class AdminTerms;
class MachineReports;

// The accounts of this machine, and administrator rights for a time. The rights also without accounts.enabled: what was
// given ends all the same.
class AccountStart
{
public:
    static std::unique_ptr<AccountKeeper> makeKeeper(const PartContext& c, const AccountKeeper::Make& system,
                                                     const std::unique_ptr<MachineReports>& reports);
    static std::unique_ptr<AdminTerms> makeTerms(const PartContext& c, const std::unique_ptr<AccountKeeper>& accounts,
                                                 std::function<void()> changed);
};

} // namespace updraft::agent
