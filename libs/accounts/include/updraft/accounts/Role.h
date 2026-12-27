#pragma once
#include "updraft/accounts/Export.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft::accounts
{

// What someone may do on the fleet server, each role including the one before. A role is never sent to an agent and means
// nothing to one: machines run signed commands only.
enum class Role
{
    Viewer,
    Operator,
    Admin
};

class UPDRAFT_ACCOUNTS_EXPORT Roles
{
public:
    static const char* name(Role r); // "viewer", "operator", "admin"
    static std::optional<Role> parse(std::string_view name);

    static bool covers(Role has, Role needs) { return int(has) >= int(needs); }
};

} // namespace updraft::accounts
