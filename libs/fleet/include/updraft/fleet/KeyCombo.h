// +--------------------------------------------------------------------------------------------------+
// | File:        KeyCombo.h                                                                          |
// | Description: "ctrl+shift+p": the modifiers held, and the key pressed while they are.             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Export.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

// "ctrl+shift+p": the modifiers held, and the key pressed while they are.
struct UPDRAFT_FLEET_EXPORT KeyCombo
{
    std::vector<std::uint16_t> modifiers;
    std::uint16_t key = 0;

    static std::optional<KeyCombo> parse(std::string_view text);
    std::string text() const;
};

} // namespace updraft::fleet
