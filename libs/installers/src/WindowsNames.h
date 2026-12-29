// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsNames.h                                                                      |
// | Description: What Windows doesn't take as the name of a file, though another system does.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/installers/PackedFile.h"

#include <string>
#include <vector>

namespace updraft::installers
{

// What Windows doesn't take as the name of a file, though another system does.
class WindowsNames
{
public:
    static std::string problem(const std::vector<PackedFile>& files); // "" or the first that is wrong, and why

private:
    static std::string problemOf(const std::string& name);
};

} // namespace updraft::installers
