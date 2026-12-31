// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsDisks.h                                                                      |
// | Description: Windows' fixed drives, and what its storage service says about the disks.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/DiskReport.h"

#include <vector>

namespace updraft::agent
{

// Windows' fixed drives, and what its storage service says about the disks.
class WindowsDisks
{
public:
    static DiskReport read();

private:
    static std::vector<DiskReport::Disk> physical();
};

} // namespace updraft::agent
