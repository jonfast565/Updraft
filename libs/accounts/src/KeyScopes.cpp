#include "updraft/accounts/KeyScopes.h"

#include "updraft/accounts/KeyScope.h"

namespace updraft::accounts
{

const std::vector<KeyScope>& KeyScopes::all()
{
    static const std::vector<KeyScope> scopes =
    {
        KeyScope::Read, KeyScope::Private, KeyScope::Change, KeyScope::Sign, KeyScope::Run
    };

    return scopes;
}

const char* KeyScopes::name(KeyScope s)
{
    static const char* const names[] = { "read", "private", "change", "approve", "run" };

    return names[int(s)];
}

std::optional<KeyScope> KeyScopes::parse(std::string_view text)
{
    for (const KeyScope s : all())
    {
        if (text == name(s))
        {
            return s;
        }
    }

    return std::nullopt;
}

Role KeyScopes::least(KeyScope s)
{
    return s == KeyScope::Read ? Role::Viewer : s >= KeyScope::Sign ? Role::Admin : Role::Operator;
}

std::optional<KeyScope> KeyScopes::of(const Endpoint& e)
{
    if (e.access < Access::Viewer)
    {
        return std::nullopt; // signing in, and a person's own account
    }

    if (e.access == Access::Approving)
    {
        return KeyScope::Sign;
    }

    if (e.access == Access::Automatic)
    {
        return KeyScope::Run;
    }

    const bool asks = e.method == "GET" || e.pattern == "/admin/assignments/preview";
    if (!asks)
    {
        return KeyScope::Change;
    }

    return e.access == Access::Viewer ? KeyScope::Read : KeyScope::Private;
}

} // namespace updraft::accounts
