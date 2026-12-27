// +--------------------------------------------------------------------------------------------------+
// | File:        Approver.h                                                                          |
// | Description: One account that approved something, and the key it did so with.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Export.h"
#include "updraft/model/Trust.h"

#include <string>
#include <string_view>

namespace updraft::fleet
{

// One account that approved something, and the key it did so with.
struct UPDRAFT_FLEET_EXPORT Approver
{
    std::string account; // its id; "" when the trust file does not know the key
    std::string label;   // as the trust file gives it, "" when it gives none
    std::string fingerprint;
    std::string
        // the key itself, 32 raw bytes: what it asked for is sealed to it; "" when the trust file does not know it
        key = {};
    std::string name() const; // the label, the id, or "unknown key 0123456789abcdef"
    static Approver of(const Trust& trust, std::string_view fingerprint);
    friend bool operator==(const Approver&, const Approver&) = default;
};

} // namespace updraft::fleet
