// +--------------------------------------------------------------------------------------------------+
// | File:        Wide.h                                                                              |
// | Description: Windows: widens a byte string to UTF-16, character by character.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdlib>
#include <winhttp.h>
#include <string>

namespace updraft::win9x
{

class Wide
{
public:
    static std::wstring of(const std::string& s)
    {
        return std::wstring(s.begin(), s.end());
    } // addresses and names are ASCII
};

} // namespace updraft::win9x
