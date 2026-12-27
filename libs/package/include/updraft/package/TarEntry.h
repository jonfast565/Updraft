// +--------------------------------------------------------------------------------------------------+
// | File:        TarEntry.h                                                                          |
// | Description: Minimal POSIX ustar.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/package/Export.h"

#include <cstdint>
#include <string>

namespace updraft::pkg
{

// Minimal POSIX ustar. Only what packages need: regular files and directories, names up to
// prefix(155)+name(100). Everything else is rejected by the reader (never silently skipped).
struct UPDRAFT_PACKAGE_EXPORT TarEntry
{
    std::string path; // forward slashes, no trailing slash
    char type = '0';  // '0' file, '5' directory (tests also use others to build hostile archives)
    int mode = 0644;
    std::string linkName;   // links only (tests)
    std::string data;       // regular files
    std::int64_t size = -1; // if >= 0 and data is empty: header only, caller streams `size` bytes via writeData()
};

} // namespace updraft::pkg
