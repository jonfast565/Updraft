// +--------------------------------------------------------------------------------------------------+
// | File:        SelfServiceStart.h                                                                  |
// | Description: What whoever sits at this machine may do there without its administrator.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PartContext.h"
#include "updraft/machine_care/AccountKeeper.h"
#include "updraft/machine_facts/BackgroundFact.h"
#include "updraft/machine_facts/DiskCollector.h"
#include "updraft/manage/Machine.h"
#include "updraft/model/HelpRequest.h"

#include <memory>
#include <vector>

namespace updraft::agent
{

class AdminTerms;
class RestartKeeper;
class SelfService;

// What whoever sits at this machine may do there without its administrator.
class SelfServiceStart
{
public:
    struct Around
    {
        const std::unique_ptr<RestartKeeper>& restarts;
        const std::unique_ptr<AdminTerms>& terms;
        const AccountKeeper::Make& accounts;
        const manage::Machine::Make& machine;
        const BackgroundFact<DiskReport>::Collect& disks;
        bool mayChangeAccounts;
    };

    static void start(const PartContext& c, std::unique_ptr<SelfService>& part, const Around& around);

private:
    static std::vector<HelpRequest::Problem> problems(const StateDb& db);
};

} // namespace updraft::agent
