// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsVersion.h                                                                    |
// | Description: Windows: its true version, whatever the program was made for.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "VersionSource.h"

#include <string>

namespace updraft::uds
{

// Windows: its true version, whatever the program was made for.
class WindowsVersion : public VersionSource
{
public:
    std::string osVersion() const override;
    std::string productVersion() const override;
};

} // namespace updraft::uds
