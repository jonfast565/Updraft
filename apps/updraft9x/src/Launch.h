// +--------------------------------------------------------------------------------------------------+
// | File:        Launch.h                                                                            |
// | Description: Opens one of Updraft's own programs in its folder, and waits for nothing.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>

namespace updraft::win9x
{

// Opens one of Updraft's own programs in its folder, and waits for nothing.
class Launch
{
public:
    static bool open(const std::string& folder, const char* program, const std::string& words = {});
};

} // namespace updraft::win9x
