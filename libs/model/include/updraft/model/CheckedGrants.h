// +--------------------------------------------------------------------------------------------------+
// | File:        CheckedGrants.h                                                                     |
// | Description: Grants whose signatures were good, by a hash of both: looking at one takes an old   |
// |              computer seconds.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/model/Export.h"

#include <cstdint>
#include <optional>
#include <set>
#include <string>

namespace updraft
{

// Grants whose signatures were good, by a hash of both: looking at one takes an old computer seconds. For one trust
// file, and not for ever.
struct UPDRAFT_MODEL_EXPORT CheckedGrants
{
    static constexpr std::chrono::hours kFor{ 24 * 30 }; // a certificate may have ended meanwhile
    std::int64_t trust = -1;
    std::optional<base::TimePoint> since;
    std::set<std::string> good;

    bool counts(std::int64_t trustSerial, base::TimePoint now) const
    {
        return trust == trustSerial && since && now >= *since && now - *since <= kFor;
    }

    bool operator==(const CheckedGrants&) const = default;
};

} // namespace updraft
