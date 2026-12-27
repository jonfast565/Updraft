// +--------------------------------------------------------------------------------------------------+
// | File:        AccountReport.h                                                                     |
// | Description: The accounts of one machine that a person could sign in with.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/Export.h"

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft
{

// The accounts of one machine that a person could sign in with. Sent with `report.accounts`, because these are people's
// names. Accounts of a directory (LDAP, a Windows domain, Entra) are not in it: the machine does not own them.
struct UPDRAFT_MODEL_EXPORT AccountReport
{
    static constexpr std::size_t kMost = 64;
    static constexpr std::size_t kMaxName = 64; // UTF-16 units
    enum class Is
    {
        Yes,
        No,
        Unknown
    };
    enum class Fixed
    {
        No,
        System,
        Own
    }; // System: root; Own: the account the agent runs as. Neither is changed from afar

    struct Account
    {
        std::string name;
        Is enabled = Is::Unknown; // whether anybody can sign in with it: by password or by an SSH key
        Is admin = Is::Unknown;
        std::string last; // the last sign-in, ISO 8601; "never"; "" = the system does not say
        Fixed fixed = Fixed::No;
        bool operator==(const Account&) const = default;
    };

    std::vector<Account> accounts; // by name
    bool whole = true;             // false: there are more than these
    std::string reason;            // why there are none: unsupported, permission, failed, domain-controller

    void add(Account a); // left out, and `whole` is over, when it does not fit or has an odd name
    const Account* find(std::string_view name) const;
    // One name as every system takes it, and never an option of a tool or a path.
    static bool validName(std::string_view name);
    static std::string isName(Is i); // "yes", "no", "unknown"

    base::Json toJson() const;
    static std::optional<AccountReport> read(const base::Json& j); // null when any of it is not as it should be
    // accounts.admins and accounts.enabled: how many, without root; "unknown" unless that is certain.
    std::map<std::string, base::Json> facts() const;
    bool operator==(const AccountReport&) const = default;

    static std::optional<AccountReport::Is> isFrom(const base::Json& j);
    static bool validReason(const std::string& s);
    static bool readAccount(const base::Json& j, AccountReport::Account* a);
};

} // namespace updraft
