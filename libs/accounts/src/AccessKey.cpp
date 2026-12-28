#include "updraft/accounts/AccessKey.h"

#include "updraft/accounts/AccountStore.h"
#include "updraft/accounts/KeyScope.h"
#include "updraft/accounts/KeyScopes.h"
#include "updraft/base/Text.h"

namespace updraft::accounts
{

std::string AccessKey::newSecret()
{
    return kPrefix + AccountStore::newToken();
}

bool AccessKey::isSecret(std::string_view text)
{
    static const std::string prefix = kPrefix;

    return text.size() == prefix.size() + 64 && text.starts_with(prefix) &&
           text.find_first_not_of("0123456789abcdef", prefix.size()) == std::string_view::npos;
}

std::string AccessKey::scopesText(const std::set<KeyScope>& scopes)
{
    std::string out;

    for (const KeyScope s : scopes)
    {
        out += (out.empty() ? "" : " ") + std::string(KeyScopes::name(s));
    }

    return out;
}

std::optional<std::set<KeyScope>> AccessKey::scopesFrom(std::string_view text)
{
    std::set<KeyScope> out;

    for (const std::string& word : base::Text::split(std::string(text), ' '))
    {
        const auto scopes = KeyScopes::parse(word);

        if (!scopes)
        {
            return std::nullopt;
        }

        out.insert(*scopes);
    }

    return out.contains(KeyScope::Read) ? std::optional(out) : std::nullopt;
}

} // namespace updraft::accounts
