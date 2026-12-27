// +--------------------------------------------------------------------------------------------------+
// | File:        Environment.h                                                                       |
// | Description: Runs a program to completion and collects what it printed.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

#include <map>
#include <string>
#include <vector>

namespace updraft::base
{

// Runs a program to completion and collects what it printed. The child reads nothing (stdin is the null device).
// A set of environment variables for a child process. Names compare case-insensitively on Windows, as the OS does.
class UPDRAFT_BASE_EXPORT Environment
{
public:
    static Environment system(); // this process's environment, as it is now
    // Only the machine's own facts and a fixed PATH: nothing that could change what a tool or an installer does. `os`
    // as in Platform::osName.
    static Environment scrubbed(const std::string& os);
    bool contains(const std::string& name) const;
    std::string value(const std::string& name) const; // "" when absent
    void insert(const std::string& name, const std::string& value);
    void remove(const std::string& name);
    std::vector<std::string> entries() const; // "NAME=value", sorted by name
private:
    struct UPDRAFT_BASE_EXPORT Less
    {
        bool operator()(const std::string& a, const std::string& b) const;
    };

    std::map<std::string, std::string, Less> m_vars;
};

} // namespace updraft::base
