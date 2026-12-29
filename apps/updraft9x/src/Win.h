// +--------------------------------------------------------------------------------------------------+
// | File:        Win.h                                                                               |
// | Description: Windows: error texts, short paths, argument quoting and whether a program is        |
// |              32-bit.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "NtSystem.h"

#include <algorithm>
#include <cstring>
#include <fcntl.h>
#include <io.h>
#include <windows.h>

namespace updraft::win9x
{

class Win
{
public:
    static std::string error(const char* what)
    {
        return std::string(what) + " (Windows error " + std::to_string(GetLastError()) + ")";
    }

    // The 8.3 path of something that exists: COMMAND.COM cannot start a long one.
    static std::string shortPath(const std::string& path) { return NtSystem::shortPath(path); }

    static bool ascii(const std::string& s)
    {
        const auto matches = [](char c)
        {
            return c >= 0x20 && c < 0x7f;
        };

        return std::all_of(s.begin(), s.end(), matches);
    }

    // One argument as the C runtime of the started program splits it: backslashes only matter before a quote.
    static std::string quoted(const std::string& a);

    static bool makeFolder(const std::string& path); // with those above it; true when it is there afterwards

    // A 32-bit program ends with a code that can be trusted; for a 16-bit or DOS one Windows makes one up.
    static std::string kindOf(const std::string& file); // "PE", "NE" for 16-bit Windows, something else for DOS
    static bool is32Bit(const std::string& file);
};

} // namespace updraft::win9x
