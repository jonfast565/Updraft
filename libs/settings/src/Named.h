// +--------------------------------------------------------------------------------------------------+
// | File:        Named.h                                                                             |
// | Description: The section a setting is shown in and the name people read for it.                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::settings
{

struct Named
{
    const char* section;
    const char* name;
};

} // namespace updraft::settings
