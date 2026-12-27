// +--------------------------------------------------------------------------------------------------+
// | File:        Mode.h                                                                              |
// | Description: What the setup wizard was opened to do: install, uninstall, modify or repair.       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/setup_ui/Export.h"

namespace updraft::setup_ui
{

enum class Mode
{
    Install,
    Uninstall,
    Modify,
    Repair
}; // Modify / Repair: the session was loaded with loadForMaintenance()

} // namespace updraft::setup_ui
