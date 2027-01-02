#include "updraft/accounts/KeyScopes.h"

#include "updraft/accounts/KeyScope.h"

#include <algorithm>
#include <iterator>
#include <string_view>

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

bool KeyScopes::goesWithRun(const Endpoint& e)
{
    static constexpr std::string_view kOwn[] =
    {
        "/admin/automation/runs/*/output", "/admin/commands/*/envelope", "/admin/enrollment"
    };

    return e.access == Access::Operator &&
           (e.pattern.starts_with("/admin/files") ||
            (e.method == "GET" && std::ranges::find(kOwn, e.pattern) != std::end(kOwn)));
}

bool KeyScopes::forBuildSteps(const Endpoint& e)
{
    static constexpr std::string_view kLooks[] = { "/admin/machines", "/admin/commands/*/machines", "/admin/trust" };

    return e.access == Access::Automatic || goesWithRun(e) ||
           (e.method == "GET" && std::ranges::find(kLooks, e.pattern) != std::end(kLooks));
}

} // namespace updraft::accounts
