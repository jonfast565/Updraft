// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptCall.h                                                                        |
// | Description: One command of a setup script with its variables filled in.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

#include <cstddef>
#include <map>
#include <string>
#include <vector>

namespace updraft::legacy
{

// One command of a setup script with its variables filled in.
struct ScriptCall
{
    std::vector<std::string> a;
    std::map<std::string, std::vector<std::string>> flags;
    const base::Json& data;

    bool has(const char* flag) const { return flags.count(flag) > 0; }

    std::string flag(const char* name) const
    {
        const auto it = flags.find(name);

        return it == flags.end() || it->second.empty() ? std::string() : it->second.front();
    }

    std::string arg(std::size_t i) const { return i < a.size() ? a[i] : std::string(); }
};

} // namespace updraft::legacy
