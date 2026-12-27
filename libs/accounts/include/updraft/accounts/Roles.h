// +--------------------------------------------------------------------------------------------------+
// | File:        Roles.h                                                                             |
// | Description: The names of the account roles and whether one covers what another needs.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/accounts/Export.h"
#include "updraft/accounts/Role.h"

#include <optional>
#include <string_view>

namespace updraft::accounts
{

class UPDRAFT_ACCOUNTS_EXPORT Roles
{
public:
    static const char* name(Role r); // "viewer", "operator", "admin"
    static std::optional<Role> parse(std::string_view name);

    static bool covers(Role has, Role needs) { return int(has) >= int(needs); }
};

} // namespace updraft::accounts
