// +--------------------------------------------------------------------------------------------------+
// | File:        Shell.h                                                                             |
// | Description: A script that adds one line to a file, for the shell this system has.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdlib>
#include <cstring>
#include <string>

// A script that adds one line to a file, for the shell this system has.
struct Shell
{
#ifdef _WIN32
    static constexpr const char* kName = "powershell";

    static std::string append(const std::string& word, const std::string& file)
    {
        return "[IO.File]::AppendAllText('" + file + "', \"" + word + "`n\")\n";
    }
#else
    static constexpr const char* kName = "sh";

    static std::string append(const std::string& word, const std::string& file)
    {
        return "echo " + word + " >> '" + file + "'\n";
    }
#endif
};
