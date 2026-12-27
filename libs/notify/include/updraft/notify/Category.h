// +--------------------------------------------------------------------------------------------------+
// | File:        Category.h                                                                          |
// | Description: A kind of notification that a person can mute, with its title and whether it starts |
// |              on.                                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/notify/Export.h"

#include <string>

namespace updraft::notify
{

struct Category
{
    std::string id;
    std::string title;
    std::string description;
    bool defaultOn = true;
};

} // namespace updraft::notify
