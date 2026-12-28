// +--------------------------------------------------------------------------------------------------+
// | File:        Summary.h                                                                           |
// | Description: How a command or rollout went over its machines: counts by state, exit codes, times |
// |              and failed checks.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/results/Row.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace updraft::results
{

struct UPDRAFT_RESULTS_EXPORT Summary
{
    int machines = 0;
    int finished = 0;
    // A signed policy's rollout: the machines the judge still waits for that nobody can name (only their agents know
    // who is in a percentage). They are not in `machines`.
    int unnamed = 0;
    bool unnamedEstimate = false;
    bool unnamedUnknown = false;
    std::map<Row::State, int> states;
    std::map<int, int> exitCodes; // of the machines that ran
    // typical: the median
    std::optional<std::int64_t> typicalSeconds;
    std::optional<std::int64_t> slowestSeconds;
    std::string slowest;                   // the machine's name
    std::vector<std::string> failedChecks; // "web01: disk, nginx"

    bool complete() const { return machines > 0 && finished == machines && unnamed == 0 && !unnamedUnknown; }

    int count(Row::State s) const
    {
        const auto it = states.find(s);

        return it == states.end() ? 0 : it->second;
    }

    std::string progress() const; // "41 of 45 finished, 3 running, 1 no answer"
    std::string outcomes() const; // "38 succeeded, 3 failed, 1 refused"
};

} // namespace updraft::results
