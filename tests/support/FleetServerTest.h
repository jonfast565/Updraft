#pragma once
#include "FleetServer.h"
#include <string>

// Helpers for suites that run the fleet server in process: start it, and read the report bodies it kept.
class FleetServerTest {
public:
    static bool start(FleetServer &s, std::string *err)
    {
        std::string why;
        const bool ok = s.start(&why);
        *err = why;
        return ok;
    }
    static std::string bodies(const FleetServer &s)   // every kept POST body, one per line
    {
        std::string all;
        for (const std::string &b : s.receivedBodies()) all += b + '\n';
        return all;
    }
    static int count(const FleetServer &s) { return int(s.receivedBodies().size()); }
};
