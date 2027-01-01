#include "updraft/model/HomeFleet.h"

namespace updraft
{

using base::Json;

HomeFleet HomeFleet::builtIn()
{
    return HomeFleet(Place
    {
        UPDRAFT_HOME_REPOSITORY_TEXT,
        UPDRAFT_HOME_BRANCH_TEXT,
        UPDRAFT_HOME_ROOT_TEXT
    });
}

bool HomeFleet::there() const
{
    return !m_place.repository.empty() && !m_place.branch.empty() && !m_place.root.empty();
}

bool HomeFleet::is(std::string_view repository, std::string_view root) const
{
    return there() && repository == m_place.repository && root == m_place.root;
}

bool HomeFleet::isIn(const Json& config) const
{
    const std::string kind = config["source"]["kind"].asString();

    return (kind.empty() || kind == "github") &&
           is(config["policy_repo"].asString(), config["root_certificate"].asString());
}

Json HomeFleet::config(bool person, const std::string& token) const
{
    Json made = Json()
                    .set("scope", person ? "user" : "system")
                    .set("policy_repo", m_place.repository)
                    .set("policy_ref", m_place.branch)
                    .set("root_certificate", m_place.root)
                    .set("products", Json::Array{});

    return token.empty() ? made : made.set("github_token", token);
}

Json HomeFleet::oldConfig() const
{
    return Json()
        .set("policy_repo", m_place.repository)
        .set("policy_ref", m_place.branch)
        .set("root_certificate", m_place.root)
        .set("products", Json::Array{});
}

Json HomeFleet::without(const Json& config)
{
    Json::Object rest = config.object();

    for (const char* key : { "source", "policy_repo", "policy_ref", "policy_path", "root_certificate", "github_token" })
    {
        rest.erase(key);
    }

    return Json(std::move(rest));
}

} // namespace updraft
