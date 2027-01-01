// +--------------------------------------------------------------------------------------------------+
// | File:        Place.h                                                                             |
// | Description: The class Place                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::files
{

struct Place
{
    const char* name;
    const char* mac;
    const char* linux;
    const char* windows;
    const char* haiku;
};

} // namespace updraft::files
