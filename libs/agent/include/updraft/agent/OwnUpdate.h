// +--------------------------------------------------------------------------------------------------+
// | File:        OwnUpdate.h                                                                         |
// | Description: The agent as a product of its own.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/AgentConfig.h"
#include "updraft/agent/Export.h"
#include "updraft/agent/ProductConfig.h"
#include "updraft/base/Version.h"
#include "updraft/model/Grant.h"

#include <optional>
#include <string>

namespace updraft::agent
{

// The agent as a product of its own. When a person granted the package `updraft`, every agent keeps itself up to date
// from the signed channels, with nothing to write into its agent.json.
class UPDRAFT_AGENT_EXPORT OwnUpdate
{
public:
    static constexpr const char* kId = "updraft"; // the package's name in the catalogue, the policy and its script
    static const base::Version& running();        // the version of this program
    // Where this agent is installed: the folder with bin/ in it. "" when it isn't in one.
    static std::string installDir(const AgentConfig& c);
    // Why this agent doesn't update itself: "" (it may), "off", "own-product" (agent.json has one), "place", "msi".
    static std::string refusal(const AgentConfig& c);
    static std::string refusalText(const std::string& refusal);
    static std::optional<ProductConfig> product(const AgentConfig& c, const std::optional<Grant>& grant);

private:
    static bool fromMsi(const AgentConfig& c);
};

} // namespace updraft::agent
