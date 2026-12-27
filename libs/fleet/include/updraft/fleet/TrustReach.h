// +--------------------------------------------------------------------------------------------------+
// | File:        TrustReach.h                                                                        |
// | Description: How far a trust file got: which machines have it, which are behind, and which say   |
// |              nothing about it.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/Export.h"

#include <cstdint>
#include <string>
#include <vector>

namespace updraft::fleet
{

// How far a trust file got: which machines have it, which are behind, and which say nothing about it. A machine that is
// behind goes on trusting a revoked key until its certificate ends. The figures are the fleet server's word: a stolen
// one can hide who is behind, but not move that day.
class UPDRAFT_FLEET_EXPORT TrustReach
{
public:
    struct UPDRAFT_FLEET_EXPORT Late
    {
        std::string machine;
        std::string name;
        std::string lastSeen;
        std::int64_t has = -1; // the serial of the file it has
        std::string problem; // "refused": it was offered a newer one and doesn't take it; "damaged": it can't take any
        std::string text() const; // "has 11", "refuses a newer one than 11"
    };

    // `machines`: GET /admin/machines. `serial`: of the newest file.
    static TrustReach of(const base::Json& machines, std::int64_t serial);
    std::string text() const; // "14 of 210 machines are behind"
    std::size_t all = 0;
    std::size_t have = 0;
    std::size_t silent = 0;
    std::vector<Late> late; // who refuses first, then who has the oldest

private:
    static std::string count(std::size_t n);
    static std::string nameOf(const base::Json& m);
};

} // namespace updraft::fleet
