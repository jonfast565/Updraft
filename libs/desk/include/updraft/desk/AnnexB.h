// +--------------------------------------------------------------------------------------------------+
// | File:        AnnexB.h                                                                            |
// | Description: The NAL units of an Annex B stream (00 00 01 or 00 00 00 01 start codes), without   |
// |              their start codes.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Export.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::desk
{

// The NAL units of an Annex B stream (00 00 01 or 00 00 00 01 start codes), without their start codes.
class UPDRAFT_DESK_EXPORT AnnexB
{
public:
    static std::vector<std::string_view> units(std::string_view stream);

    static int type(std::string_view unit) { return unit.empty() ? 0 : static_cast<unsigned char>(unit[0]) & 0x1F; }

    static void append(std::string* stream, std::string_view unit);
};

} // namespace updraft::desk
