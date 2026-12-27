// +--------------------------------------------------------------------------------------------------+
// | File:        PageAnswer.h                                                                        |
// | Description: `/PAGE.<page id>.<VAR>=value`: an answer bound to one custom page (checked against  |
// |              the script when it is loaded).                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/setup/Export.h"

#include <string>

namespace updraft::setup
{

// `/PAGE.<page id>.<VAR>=value`: an answer bound to one custom page (checked against the script when it is loaded).
struct UPDRAFT_SETUP_EXPORT PageAnswer
{
    std::string page;
    std::string var;
    std::string value;
};

} // namespace updraft::setup
