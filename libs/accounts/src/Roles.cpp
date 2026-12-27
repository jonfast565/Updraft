#include "updraft/accounts/Roles.h"

#include "updraft/accounts/Role.h"

namespace updraft::accounts
{

const char* Roles::name(Role r)
{
    return r == Role::Admin ? "admin" : r == Role::Operator ? "operator" : "viewer";
}

std::optional<Role> Roles::parse(std::string_view text)
{
    for (const Role r : { Role::Viewer, Role::Operator, Role::Admin })
    {
        if (text == name(r))
        {
            return r;
        }
    }

    return std::nullopt;
}

} // namespace updraft::accounts
