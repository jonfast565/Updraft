// +--------------------------------------------------------------------------------------------------+
// | File:        HelpHit.h                                                                           |
// | Description: An article that a search found.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/help/HelpTopic.h"

#include <string>

namespace updraft::help
{

// An article that a search found.
struct HelpHit
{
    const HelpTopic* topic = nullptr;
    int score = 0;
    std::string line; // the first one with what was searched for, as plain text; "" when only the title has it
};

} // namespace updraft::help
