// +--------------------------------------------------------------------------------------------------+
// | File:        Evidence.h                                                                          |
// | Description: Turns the server's GET /admin/rollout answer into an Observation.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rollout/Answer.h"
#include "updraft/rollout/Inventory.h"
#include "updraft/rollout/Observation.h"
#include "updraft/rollout/Plan.h"

namespace updraft::rollout
{

// Turns the server's GET /admin/rollout answer into an Observation. Reported facts only; anything unknown is Waiting.
class UPDRAFT_ROLLOUT_EXPORT Evidence
{
public:
    static std::string path(const Plan& p); // what to GET
    static std::optional<Observation> read(const Plan& p, const base::Json& reply, const Inventory& inv,
                                           std::string* why = nullptr);

private:
    static Answer versionAnswer(const Plan& p, const base::Json& r, const Inventory& inv);
    static Answer commandAnswer(const Plan& p, const base::Json& r, const Inventory& inv);
    static void versionReach(const Plan& plan, const Inventory& inventory, Observation* observation);
    // Adds the machine to each of the first `rings` rings that names a group of it.
    static void countByGroups(const Plan& plan, const Inventory::Machine& machine, int rings, std::vector<int>* reach);
};

} // namespace updraft::rollout
