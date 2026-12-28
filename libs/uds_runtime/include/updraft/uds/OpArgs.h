// +--------------------------------------------------------------------------------------------------+
// | File:        OpArgs.h                                                                            |
// | Description: The expanded arguments and flags that one script operation is run with.             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/uds_runtime/Export.h"

#include <map>
#include <string>
#include <vector>

namespace updraft::uds
{

struct OpArgs
{
    std::vector<std::string> a; // interpolated (output variables and labels are raw)
    std::map<std::string, std::vector<std::string>> flags;
    base::Json data; // File: resolved entries

    bool flag(const std::string& n) const { return flags.count(n) > 0; }

    std::string flagValue(const std::string& n) const
    {
        const auto it = flags.find(n);

        return it == flags.end() || it->second.empty() ? std::string() : it->second.front();
    }

    std::string arg(std::size_t i) const { return i < a.size() ? a[i] : std::string(); } // "" past the end
};

} // namespace updraft::uds
