// +--------------------------------------------------------------------------------------------------+
// | File:        CheckKindsKind.h                                                                    |
// | Description: One thing a check after a script can look at: its id, its label and an example      |
// |              value.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::fleet_ui
{

struct CheckKindsKind
{
    const char* id;
    const char* label;
    const char* hint;
};

} // namespace updraft::fleet_ui
