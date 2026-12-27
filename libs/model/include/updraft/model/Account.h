// +--------------------------------------------------------------------------------------------------+
// | File:        Account.h                                                                           |
// | Description: One signer of a fleet: a person, a service such as a fleet server, or automation: a |
// |              key on the fleet server that signs commands without a person, for machines the root |
// |              named and not for long.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/model/AccountCertificate.h"
#include "updraft/model/Export.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft
{

// One signer of a fleet: a person, a service such as a fleet server, or automation: a key on the fleet server that
// signs commands without a person, for machines the root named and not for long. Rights and scope belong to it, not to
// its certificates.
struct UPDRAFT_MODEL_EXPORT Account
{
    enum class Kind
    {
        Service,
        Person,
        Automation
    };
    static constexpr std::size_t kMaxId = 64;
    static constexpr std::size_t kMaxCertificates = 2;
    static constexpr std::size_t kMaxRights = 64;
    static constexpr std::size_t kMaxMachines = 5000;
    static constexpr std::size_t kMaxAutomated = 50; // different machines, over all automation accounts together

    std::string id;
    std::string label;
    Kind kind = Kind::Person;
    std::vector<AccountCertificate> certificates; // the older first
    std::vector<std::string> may;
    bool allMachines = true;
    std::vector<std::string> machines; // when not all

    bool allows(std::string_view right) const;
    bool covers(std::string_view machineId) const;

    std::string name() const { return label.empty() ? id : label; }

    base::TimePoint until() const; // the end of its last certificate
    static bool validId(std::string_view id);
    static std::string kindName(Kind k);
    static std::optional<Kind> kindFrom(std::string_view name);

    // How long a certificate is made for, and how long before its end that is worth telling.
    static std::chrono::hours lasts(Kind k)
    {
        return k == Kind::Automation ? std::chrono::hours(30 * 24) : AccountCertificate::kLasts;
    }

    static std::chrono::hours renewBefore(Kind k)
    {
        return k == Kind::Automation ? AccountCertificate::kUrgent : AccountCertificate::kRenewBefore;
    }

    // A revoked key counts, on a machine that hears nothing, until its certificate ends. So whoever may run code can
    // have one for a shorter time, and its renewals stay that short.
    static constexpr std::chrono::hours kShort{ 30 * 24 };
    static constexpr std::chrono::hours kRenewShortBefore{ 10 * 24 };
    bool runsCode() const; // it may sign commands
    bool isShort() const;  // it runs code, and its last certificate was made for no longer than that

    std::chrono::hours nextLasts() const { return isShort() ? kShort : lasts(kind); }

    std::chrono::hours renewBefore() const
    {
        return isShort() && kind != Kind::Automation ? kRenewShortBefore : renewBefore(kind);
    }

    static constexpr std::chrono::hours kLongestAutomation{ 31 * 24 }; // with a day for clocks that are behind
};

} // namespace updraft
