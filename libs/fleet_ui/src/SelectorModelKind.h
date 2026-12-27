// +--------------------------------------------------------------------------------------------------+
// | File:        SelectorModelKind.h                                                                 |
// | Description: Which list of a machine selector an entry goes to, told by how its text begins.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_ui/SelectorModel.h"

namespace updraft::fleet_ui
{

struct SelectorModelKind
{
    const char* key;
    std::vector<std::string> SelectorModel::Part::* list;
};

} // namespace updraft::fleet_ui
