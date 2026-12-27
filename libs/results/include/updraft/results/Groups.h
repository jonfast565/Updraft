// +--------------------------------------------------------------------------------------------------+
// | File:        Groups.h                                                                            |
// | Description: Groups the machines of a result by identical output or by how it ended.             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/results/Group.h"
#include "updraft/results/IgnoreRules.h"
#include "updraft/results/Report.h"
#include "updraft/results/Row.h"
#include "updraft/results/TextStore.h"

#include <functional>
#include <string>
#include <vector>

namespace updraft::results
{

class UPDRAFT_RESULTS_EXPORT Groups
{
public:
    using Cancelled = std::function<bool()>;
    // By identical output, largest first; machines without output follow, by why. `which`: the rows to look at.
    static std::vector<Group> byOutput(const Report& r, const std::vector<std::size_t>& which, const TextStore& texts,
                                       const IgnoreRules& ignore = {}, const Cancelled& cancelled = {});
    // By how it ended, the version reached and the reason.
    static std::vector<Group> byOutcome(const Report& r, const std::vector<std::size_t>& which);
    static bool outputFirst(const Report& r); // scripts and package jobs; the rest by outcome

private:
    static std::string machines(std::size_t n);
    static std::string normalised(const std::string& key, const Row& row, const TextStore& texts,
                                  const IgnoreRules& ignore);
    static void bySize(const Report& r, std::vector<Group>* groups);

    static std::string key(const Row& row, const TextStore& texts, const IgnoreRules& ignore);
};

} // namespace updraft::results
