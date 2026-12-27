// +--------------------------------------------------------------------------------------------------+
// | File:        Indentation.h                                                                       |
// | Description: One choice of indentation in the script editor: how wide, and whether with tabs.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::fleet_ui
{

struct Indentation
{
    int width;
    bool tabs;
};

} // namespace updraft::fleet_ui
