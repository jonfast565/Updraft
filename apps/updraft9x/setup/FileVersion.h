// +--------------------------------------------------------------------------------------------------+
// | File:        FileVersion.h                                                                       |
// | Description: The version in a program's resources.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>

namespace updraft::win9x
{

// The version in a program's resources.
class FileVersion
{
public:
    static std::string of(const std::string& file); // "0.28.0"; "" = there is no such file, or it has none
};

} // namespace updraft::win9x
