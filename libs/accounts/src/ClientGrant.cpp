#include "updraft/accounts/ClientGrant.h"

namespace updraft::accounts
{

const std::set<KeyScope>& ClientGrant::offered()
{
    static const std::set<KeyScope> s = { KeyScope::Read, KeyScope::Private, KeyScope::Change, KeyScope::Sign };
    return s;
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
