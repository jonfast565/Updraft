#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/Export.h"
#include "updraft/model/AccountReport.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft::fleet {

// What a signed command does to one account of the machines it names. It never carries a password: none is set, asked for or sent.
struct UPDRAFT_FLEET_EXPORT AccountChange {
    enum class Op { Lock, Unlock, Admin, NoAdmin };
    Op op = Op::Lock;
    std::string name;

    static std::string opName(Op op);                       // "lock", "unlock", "admin", "no-admin"
    static std::optional<Op> opFrom(std::string_view name);
    static std::string nameProblem(std::string_view name);  // for a person to read; "" = fine
    std::string describe() const;                           // "Lock anna", "Make anna an administrator"
    // Why this must not be done to `now`, as a refusal code: no-account, system-account, own-account, last-admin, admin-unknown, or why the
    // machine can't tell its accounts; "" = it may.
    std::string refusal(const AccountReport &now) const;
    bool done(const AccountReport &now) const;              // the account is as it is wanted already
    static bool read(const base::Json &o, AccountChange *out, std::string *why);
    static base::Json toJson(const AccountChange &c);
    friend bool operator==(const AccountChange &, const AccountChange &) = default;
};

} // namespace updraft::fleet
