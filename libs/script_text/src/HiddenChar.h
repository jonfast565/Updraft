// +--------------------------------------------------------------------------------------------------+
// | File:        HiddenChar.h                                                                        |
// | Description: A character that an editor does not show or shows as something else, and what to    |
// |              say about it.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::fleet
{

struct HiddenChar
{
    const char* utf8;
    const char* what;
};

} // namespace updraft::fleet
