// +--------------------------------------------------------------------------------------------------+
// | File:        FieldRange.h                                                                        |
// | Description: The values a number may have.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>

namespace updraft::fleet
{

// The values a number may have.
struct FieldRange
{
    int least;
    int most;

    bool holds(int n) const { return n >= least && n <= most; }

    std::string text() const { return std::to_string(least) + " to " + std::to_string(most); }
};

} // namespace updraft::fleet
