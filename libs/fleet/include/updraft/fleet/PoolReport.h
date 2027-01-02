// +--------------------------------------------------------------------------------------------------+
// | File:        PoolReport.h                                                                        |
// | Description: How a build pool of a machine stands, as the machine tells its fleet: counts and    |
// |              one word, no job and no repository.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Export.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::fleet
{

// How a build pool of a machine stands, as the machine tells its fleet: counts and one word, no job and no repository.
struct UPDRAFT_FLEET_EXPORT PoolReport
{
    std::string state =
        "on";         // on | paused | stopped, or what keeps it from making VMs: disk, host, github, key, record
    std::string last; // the code of its last failure; "" = none
    std::string at;   // when that was (UTC)
    int starting = 0;
    int waiting = 0;
    int working = 0;
    int leaving = 0;
    int most = 0;
    std::int64_t done = 0;
    std::int64_t failed = 0;

    bool operator==(const PoolReport&) const = default;
    std::string toText() const; // one fact of a report: "state=on vms=0/1/2/0/3 done=12 failed=0"
    static std::optional<PoolReport> fromText(std::string_view text); // from a machine: nullopt unless all of it fits
    static std::string stateReason(std::string_view state);           // "" when it goes on
    static std::string failureText(std::string_view code);

    static bool isWord(std::string_view text);
    static bool readNumber(const std::string& text, std::int64_t most, std::int64_t* out);
    static std::string wordsFor(std::string_view code, const std::map<std::string_view, const char*>& all);
};

} // namespace updraft::fleet
