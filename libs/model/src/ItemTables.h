// +--------------------------------------------------------------------------------------------------+
// | File:        ItemTables.h                                                                        |
// | Description: The names under system.* of the lists of items and of the ready-made settings, with |
// |              the kind of each.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "List.h"
#include "Ready.h"
#include "updraft/model/SystemItem.h"

#include <array>

namespace updraft
{

class ItemTables
{
    using Kind = SystemItem::Kind;

public:
    static constexpr std::array<List, 4> kLists
    {
        {
            { "services", "service", Kind::Service },
            { "files", "file", Kind::File },
            { "registry", "registry", Kind::Registry },
            { "preferences", "preference", Kind::Preference }
        }
    };

    static constexpr std::array<Ready, 3> kReady
    {
        { { "firewall", Kind::Firewall }, { "screen_lock", Kind::ScreenLock }, { "updates", Kind::Updates } }
    };
};

} // namespace updraft
