// +--------------------------------------------------------------------------------------------------+
// | File:        KeyScopes.h                                                                         |
// | Description: What an access key may be allowed to do, and which scope each endpoint takes.       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/accounts/Endpoint.h"
#include "updraft/accounts/Export.h"
#include "updraft/accounts/KeyScope.h"
#include "updraft/accounts/Role.h"

#include <optional>
#include <string_view>
#include <vector>

namespace updraft::accounts
{

class UPDRAFT_ACCOUNTS_EXPORT KeyScopes
{
public:
    static const std::vector<KeyScope>& all();
    static const char* name(KeyScope s); // "read", "private", "change", "approve", "run"
    static std::optional<KeyScope> parse(std::string_view name);
    static Role least(KeyScope s); // the role somebody needs to hand it on
    // What a call of this endpoint takes; nullopt: it is for people only.
    static std::optional<KeyScope> of(const Endpoint& e);
};

} // namespace updraft::accounts
