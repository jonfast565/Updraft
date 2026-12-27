#pragma once
#include "updraft/base/Json.h"
#include <algorithm>
#include "TestMachines.h"
#include <string>

// Helpers for suites that run the fleet server in process: start it, and read the report bodies it kept.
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
        return int(std::count_if(
            all.begin(), all.end(),
            [](const std::string& b)
            {
                return updraft::base::Json::parse(b).value_or(updraft::base::Json())["reports"].size() > 0;
            }));
    }
};
