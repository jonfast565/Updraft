// +--------------------------------------------------------------------------------------------------+
// | File:        Group.h                                                                             |
// | Description: Machines that came to the same thing.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/results/Export.h"

#include <cstddef>
#include <string>
#include <vector>

namespace updraft::results
{

// Machines that came to the same thing.
struct UPDRAFT_RESULTS_EXPORT Group
{
    std::vector<std::size_t> rows; // indexes into Report::rows; the first is the one whose text is shown
    std::string key;               // the same for the same group in a later report
    std::string label;             // "38 machines printed the same", "Failed (health), still on 2.0.0"
    bool whole = true;             // its text is all there was
    bool hasText = false;
};

} // namespace updraft::results
