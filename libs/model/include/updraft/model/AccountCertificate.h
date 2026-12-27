// +--------------------------------------------------------------------------------------------------+
// | File:        AccountCertificate.h                                                                |
// | Description: One certificate of an account.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/model/Export.h"

#include <string>

namespace updraft
{

// One certificate of an account. `key`, `from` and `until` repeat what `x509` says, for clients that can't read it.
struct UPDRAFT_MODEL_EXPORT AccountCertificate
{
    std::string key; // 32 raw bytes
    base::TimePoint from{};
    base::TimePoint until{};
    std::string x509; // DER
    std::string fingerprint() const;

    bool valid(base::TimePoint now) const { return from <= now && now < until; }

    // A request for the next one is prepared this long before the end; from the second on, a person is told more
    // plainly.
    static constexpr std::chrono::hours kLasts{ 90 * 24 };
    static constexpr std::chrono::hours kRenewBefore{ 30 * 24 };
    static constexpr std::chrono::hours kUrgent{ 7 * 24 };
};

} // namespace updraft
