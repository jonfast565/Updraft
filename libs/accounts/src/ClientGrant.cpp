#include "updraft/accounts/ClientGrant.h"

#include <algorithm>

namespace updraft::accounts
{

const std::set<KeyScope>& ClientGrant::offered()
{
    static const std::set<KeyScope> all = { KeyScope::Read, KeyScope::Private, KeyScope::Change, KeyScope::Sign };

    return all;
}

bool ClientGrant::allowed(const std::set<KeyScope>& scopes)
{
    const auto matches = [](KeyScope s)
    {
        return offered().contains(s);
    };

    return scopes.contains(KeyScope::Read) && std::ranges::all_of(scopes, matches);
}

} // namespace updraft::accounts
