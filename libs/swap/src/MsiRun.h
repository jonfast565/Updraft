// +--------------------------------------------------------------------------------------------------+
// | File:        MsiRun.h                                                                            |
// | Description: An update by Windows Installer.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PackageRun.h"

#include <string>
#include <vector>

namespace updraft::selfswap
{

// An update by Windows Installer. That one keeps the account of the files and undoes an install that fails by itself.
class MsiRun : public PackageRun
{
public:
    using PackageRun::PackageRun;

private:
    std::string run(const std::string& file, Way way, std::vector<std::string>* warnings) const override;
    int start(const std::vector<std::string>& args, std::string* why) const;
};

} // namespace updraft::selfswap
