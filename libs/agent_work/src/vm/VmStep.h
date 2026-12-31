// +--------------------------------------------------------------------------------------------------+
// | File:        VmStep.h                                                                            |
// | Description: How one entry of a command ended.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>

namespace updraft::agent
{

// How one entry of a command ended.
struct VmStep
{
    std::string outcome; // applied or failed
    std::string code;
    std::string detail;
};

} // namespace updraft::agent
