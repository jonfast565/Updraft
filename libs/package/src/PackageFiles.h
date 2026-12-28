// +--------------------------------------------------------------------------------------------------+
// | File:        PackageFiles.h                                                                      |
// | Description: Checks on the folder a package is extracted into.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdio>
#include <filesystem>

namespace updraft::pkg
{

namespace fs = std::filesystem;

class PackageFiles
{
public:
    static bool isEmptyDir(const fs::path& p)
    {
        std::error_code ec;

        return fs::is_directory(p, ec) && fs::is_empty(p, ec) && !ec;
    }
};

} // namespace updraft::pkg
