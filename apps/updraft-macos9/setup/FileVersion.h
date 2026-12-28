// +--------------------------------------------------------------------------------------------------+
// | File:        FileVersion.h                                                                       |
// | Description: The version in an application's 'vers' resource, as the Finder shows it.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>

namespace updraft::macos9
{

// The version in an application's 'vers' resource, as the Finder shows it.
class FileVersion
{
public:
    static std::string of(const std::string& path); // "" when there is no such file, or it has none

private:
    static void look(short volume, long folder); // where names alone are looked for
};

} // namespace updraft::macos9
