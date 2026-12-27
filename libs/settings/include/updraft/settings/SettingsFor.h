// +--------------------------------------------------------------------------------------------------+
// | File:        SettingsFor.h                                                                       |
// | Description: Whose settings: the old clients have fewer of them, with fewer fields and more      |
// |              kinds of addresses, and check paths as their system writes them.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/settings/Export.h"

namespace updraft::settings
{

// Whose settings: the old clients have fewer of them, with fewer fields and more kinds of addresses, and check paths as
// their system writes them.
enum class SettingsFor
{
    Agents,
    OldClients
};

} // namespace updraft::settings
