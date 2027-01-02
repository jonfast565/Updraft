// +--------------------------------------------------------------------------------------------------+
// | File:        KeyScopes.h                                                                         |
// | Description: What an access key may be allowed to do, and which scope each endpoint takes.       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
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
    // What a key for running commands needs for that, whatever else it was made for: leaving locked files for a
    // machine, getting those that one sent back, what a script printed, and which keys of machines a person vouched
    // for. Of commands only those that automation approved: the fleet server sees to that (RequestDoor).
    static bool goesWithRun(const Endpoint& e);
    // Where such a key is taken outside of /mcp, for updraftctl in a build: sending files, running, and how it went.
    static bool forBuildSteps(const Endpoint& e);
};

} // namespace updraft::accounts
