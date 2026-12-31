// +--------------------------------------------------------------------------------------------------+
// | File:        MacVersion.h                                                                        |
// | Description: macOS: sysctl.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "VersionSource.h"

#include <string>

namespace updraft::uds
{

// macOS: sysctl.
class MacVersion : public VersionSource
{
public:
    std::string osVersion() const override;
};

} // namespace updraft::uds
