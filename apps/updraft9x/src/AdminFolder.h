// +--------------------------------------------------------------------------------------------------+
// | File:        AdminFolder.h                                                                       |
// | Description: On NT the client runs as SYSTEM from its folder, and before Windows 2000 everybody  |
// |              may write to Program Files.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>

namespace updraft::win9x
{

// On NT the client runs as SYSTEM from its folder, and before Windows 2000 everybody may write to Program Files. So its
// folder is made one that only administrators can change.
class AdminFolder
{
public:
    static std::string protect(const std::string& folder); // "" or why not; also "" on a disk without permissions
};

} // namespace updraft::win9x
