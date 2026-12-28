// +--------------------------------------------------------------------------------------------------+
// | File:        Fleet.h                                                                             |
// | Description: A server store filled with 1000 machines and their rules and commands, for timing   |
// |              what the console asks for.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Store.h"

#include <cstdio>

using namespace updraft;

struct Fleet : test::Store
{
    static constexpr int kMachines = 1000;
    static constexpr int kRules = 30;
    static constexpr int kCommands = 100;

    explicit Fleet(const std::string& url);

    static std::string id(int n)
    {
        char s[33];

        std::snprintf(s, sizeof s, "%032x", n + 1);
        return s;
    }

    std::string at(int n) const { return base::Time::toIso(now - std::chrono::minutes(n)); }

    // Every tenth sends only what is installed, every eleventh only its telemetry.
    void seed(int n) const;

    static std::string name(int command) { return "cmd-" + std::to_string(command); }

    void answer(int c) const;

    std::string timed(const char* name, const std::function<base::Json()>& ask) const;
};
