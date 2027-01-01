// +--------------------------------------------------------------------------------------------------+
// | File:        HaikuDisk.h                                                                         |
// | Description: The disks of Haiku: each is a folder in "/".                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PosixDisk.h"

#include <string>
#include <vector>

namespace updraft::files
{

// The disks of Haiku: each is a folder in "/".
class HaikuDisk : public PosixDisk
{
public:
    using PosixDisk::PosixDisk;

    std::vector<std::string> fixed() const override;

protected:
    std::vector<std::string> volumes() const override { return mountedIn("/"); }
};

} // namespace updraft::files
