// +--------------------------------------------------------------------------------------------------+
// | File:        FleetServerTest.h                                                                   |
// | Description: Helpers for suites that run the fleet server in process: start it, with TestAdmin   |
// |              signed in, and read the report bodies it kept.                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "TestAdmin.h"
#include "TestMachines.h"
#include "updraft/base/Json.h"

#include <algorithm>
#include <string>

// Helpers for suites that run the fleet server in process: start it, with TestAdmin signed in, and read the report
// bodies it kept.
class FleetServerTest
{
public:
    static bool start(FleetServer& s, std::string* err)
    {
        std::string why;
        const bool ok = s.start(&why);
        *err = why;

        if (ok)
        {
            updraft::test::TestMachines::of(s);
            updraft::test::TestAdmin::of(s);
        }

        return ok;
    }

    static std::string bodies(const FleetServer& s) // every kept POST body, one per line
    {
        std::string all;

        for (const std::string& b : s.receivedBodies())
        {
            all += b + '\n';
        }

        return all;
    }

    // Those with something to report: an agent also asks when it has nothing to say.
    static int count(const FleetServer& s)
    {
        const auto all = s.receivedBodies();

        const auto matches = [](const std::string& b)
        {
            return updraft::base::Json::parse(b).value_or(updraft::base::Json())["reports"].size() > 0;
        };

        return int(std::ranges::count_if(all, matches));
    }
};
