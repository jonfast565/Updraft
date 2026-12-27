// +--------------------------------------------------------------------------------------------------+
// | File:        ResolveContext.h                                                                    |
// | Description: What is known of a machine and product when the policy decides which version it     |
// |              gets.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Version.h"
#include "updraft/model/Export.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft
{

struct UPDRAFT_MODEL_EXPORT ResolveContext
{
    std::string product;
    std::string channel = "stable";
    std::string platform; // currentPlatformId()
    std::string machineId;
    std::vector<std::string> hostGroups;
    std::optional<base::Version> installed;
    // Those in the machine's own file, where the fleet may have set others: only by these does a person's policy take a
    // machine back.
    std::optional<std::vector<std::string>> ownGroups = std::nullopt;
    static std::vector<std::string> groupsIn(std::string_view ownFile); // the text of agent.json, or an old client's
};

} // namespace updraft
