// +--------------------------------------------------------------------------------------------------+
// | File:        ReportTables.h                                                                      |
// | Description: Finds which kind of system item an id belongs to, for reports.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Kind.h"

#include <array>

namespace updraft
{

class ReportTables
{
public:
    static const Kind* listOf(std::string_view id);

    static const Kind* readyOf(std::string_view id);

private:
    static constexpr std::array<Kind, 4> kLists
    {
        {
            { "service:", "system.services", "Service" },
            { "file:", "system.files", "File" },
            { "registry:", "system.registry", "Registry value" },
            { "preference:", "system.preferences", "Preference" }
        }
    };

    static constexpr std::array<Kind, 3> kReady
    {
        {
            { "firewall", "system.firewall", "Firewall" },
            { "screen_lock", "system.screen_lock", "Screen lock" },
            { "updates", "system.updates", "Updates" }
        }
    };
};

} // namespace updraft
