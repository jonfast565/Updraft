// +--------------------------------------------------------------------------------------------------+
// | File:        AccessKey.h                                                                         |
// | Description: A person's access key for a program (the MCP endpoint): its secret is shown once    |
// |              and stored as a hash.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/accounts/Export.h"
#include "updraft/accounts/KeyScope.h"

#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>

namespace updraft::accounts
{

// A person's access key for a program (the MCP endpoint): its secret is shown once and stored as a hash.
struct UPDRAFT_ACCOUNTS_EXPORT AccessKey
{
    static constexpr std::size_t kMaxEach = 20;               // of one account
    static constexpr std::int64_t kLongest = 366 * 24 * 3600; // seconds
    static constexpr const char* kPrefix = "updraft_key_";    // so that a scanner for leaked secrets finds one

    std::string id;
    std::string account;
    std::string name;
    std::set<KeyScope> scopes;
    // Unix seconds, lastUsed 0 = never
    std::int64_t created = 0;
    std::int64_t lastUsed = 0;
    std::int64_t expires = 0;

    bool may(KeyScope s) const { return scopes.contains(s); }

    static std::string newSecret();
    static bool
    isSecret(std::string_view text); // whether it looks like one, before it goes into a command somebody pastes
    static std::string scopesText(const std::set<KeyScope>& scopes); // "read private"
    static std::optional<std::set<KeyScope>>
    scopesFrom(std::string_view text); // nullopt: one is unknown, or "read" is missing
};

} // namespace updraft::accounts
