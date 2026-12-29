// +--------------------------------------------------------------------------------------------------+
// | File:        BenchGround.h                                                                       |
// | Description: What the system shows, in memory.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/plain_setup/SetupGround.h"

#include <map>
#include <string>
#include <utility>

namespace plain = updraft::plain_setup;

// What the system shows, in memory.
class BenchGround : public plain::SetupGround
{
public:
    std::map<std::string, std::string> shown; // folder and version, by id
    std::string problem;                      // once

    std::string installed(const std::string& id) const override
    {
        const auto it = shown.find(id);

        return it == shown.end() ? std::string() : it->second.substr(0, it->second.find(' '));
    }

    std::string enter(const plain::SetupList& list, const std::string& folder) override
    {
        if (!problem.empty())
        {
            return std::exchange(problem, "");
        }

        shown[list.id] = folder + " " + list.version;
        return {};
    }

    void leave(const plain::SetupList& list, const std::string&) override { shown.erase(list.id); }
};
