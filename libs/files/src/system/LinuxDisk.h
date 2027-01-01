// +--------------------------------------------------------------------------------------------------+
// | File:        LinuxDisk.h                                                                         |
// | Description: The disks of Linux.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PosixDisk.h"

#include <string>
#include <vector>

namespace updraft::files
{

// The disks of Linux.
class LinuxDisk : public PosixDisk
{
public:
    using PosixDisk::PosixDisk;

    std::vector<std::string> fixed() const override;

    bool searched(const std::string& folder) const override;

protected:
    std::vector<std::string> volumes() const override;
    std::int64_t madeAt(int folder, const char* name, const struct stat& st) const override;
    bool isMadeUp(int fd) const override;
};

} // namespace updraft::files
