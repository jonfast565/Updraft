// +--------------------------------------------------------------------------------------------------+
// | File:        UnixVersion.h                                                                       |
// | Description: Linux: the kernel's release, and the product's from os-release.                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "VersionSource.h"

#include <string>

namespace updraft::uds
{

// Linux: the kernel's release, and the product's from os-release. Haiku: uname has both.
class UnixVersion : public VersionSource
{
public:
    std::string osVersion() const override;
    std::string productVersion() const override;

private:
    static std::string osReleaseVersion(const std::string& file);
};

} // namespace updraft::uds
