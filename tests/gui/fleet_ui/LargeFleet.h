// +--------------------------------------------------------------------------------------------------+
// | File:        LargeFleet.h                                                                        |
// | Description: Made-up server answers for a fleet of a thousand machines, with its commands, jobs  |
// |              and enrollments.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

#include <QtQml/qqmlregistration.h>
#include <cstdio>

using namespace updraft;

class LargeFleet
{
public:
    static constexpr int kMachines = 1000;
    static constexpr int kCommands = 100;

private:
    static constexpr int kJobs = 200;

public:
    static std::string id(int n)
    {
        char s[33];

        std::snprintf(s, sizeof s, "%032x", n + 1);
        return s;
    }

    static base::Json machine(int n, const std::string& seen);

    static base::Json machines(const std::string& seen);

    static base::Json commands();

    static base::Json jobs();

    static base::Json enrollment();
};
