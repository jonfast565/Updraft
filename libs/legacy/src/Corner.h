// +--------------------------------------------------------------------------------------------------+
// | File:        Corner.h                                                                            |
// | Description: The small mark over a software icon, such as a tick or a lock, drawn from rows of   |
// |              characters.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/SoftwareOffer.h"

#include <array>
#include <string_view>

namespace updraft::legacy
{

struct Corner
{
    static constexpr int kMark = 13;

    SoftwareOffer::Mark mark;
    std::uint8_t red;
    std::uint8_t green;
    std::uint8_t blue;
    std::array<std::string_view, kMark> rows;
};

} // namespace updraft::legacy
