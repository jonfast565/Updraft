// +--------------------------------------------------------------------------------------------------+
// | File:        AccountChange.h                                                                     |
// | Description: What a signed command does to one account of the machines it names.                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/Export.h"
#include "updraft/model/AccountReport.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::fleet
{

// What a signed command does to one account of the machines it names. It never carries a password: none is set, asked
// for or sent.
struct UPDRAFT_FLEET_EXPORT AccountChange
{
    enum class Op
    {
        Lock,
        Unlock,
        Admin,
        NoAdmin
    };
    Op op = Op::Lock;
    std::string name;
    std::optional<int> minutes = std::nullopt; // Admin only, and needed there: for how long, 0 = for good

    static constexpr int kLeastMinutes = 15;
    static constexpr int kUsualMinutes = 7 * 24 * 60;       // longer, or for good, only with the right `unlimited-time`
    static constexpr int kMostMinutes = 10 * 366 * 24 * 60; // what a clock can still count

    static bool validMinutes(std::int64_t m) { return m >= kLeastMinutes && m <= kMostMinutes; }

    static std::string howLong(int minutes); // "1 hour", "2 days", "90 minutes"

    bool forATime() const { return op == Op::Admin && minutes.value_or(0) > 0; }

    static std::string opName(Op op); // "lock", "unlock", "admin", "no-admin"
    static std::optional<Op> opFrom(std::string_view name);
    static std::string nameProblem(std::string_view name); // for a person to read; "" = fine
    std::string describe() const;                          // "Lock anna", "Make anna an administrator for 1 hour"
    // Why this must not be done to `now`, as a refusal code: no-account, system-account, own-account, last-admin,
    // admin-unknown, or why the machine can't tell its accounts; "" = it may.
    std::string refusal(const AccountReport& now) const;
    bool done(const AccountReport& now) const; // the account is as it is wanted already
    static bool read(const base::Json& o, AccountChange* out, std::string* why);
    static base::Json toJson(const AccountChange& c);
    friend bool operator==(const AccountChange&, const AccountChange&) = default;
};

} // namespace updraft::fleet
