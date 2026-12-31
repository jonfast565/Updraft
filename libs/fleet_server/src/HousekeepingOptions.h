// +--------------------------------------------------------------------------------------------------+
// | File:        HousekeepingOptions.h                                                               |
// | Description: The options for ageing data out, for the server's record and for its metrics.       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FleetServer.h"
#include "updraft/base/CommandLine.h"

#include <string>

// The options for ageing data out, for the server's record and for its metrics. Everything about them is here, so
// main() adds two calls, and a settings file can use set() with the same names.
class HousekeepingOptions
{
public:
    static void add(updraft::base::CommandLine& c);
    // The options given on the command line into *o (others are left as they are), and the webhook secret from its file
    // or UPDRAFT_WEBHOOK_SECRET; false and *err for a bad value.
    static bool read(const updraft::base::CommandLine& c, FleetServer::Options* o, std::string* err);
    // One option by its name without the dashes, e.g. set("keep-output-days", "30", ...); false for a bad value or an
    // unknown name.
    static bool set(const std::string& name, const std::string& value, FleetServer::Options* o, std::string* err);
    static bool known(const std::string& name); // one of these options, by that name
    // What an owner should know at start: which data is kept forever because no limit was ever set. "" = nothing.
    static std::string note(const RetentionPolicy& p);

private:
    static bool whole(const std::string& name, const std::string& value, std::int64_t max, std::int64_t* out,
                      std::string* err);

    static bool readSecret(const std::string& option, const std::string& path, std::string* out, std::string* err);
};
