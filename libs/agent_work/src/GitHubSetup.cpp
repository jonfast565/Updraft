#include "updraft/agent_work/GitHubSetup.h"

#include "updraft/base/Json.h"
#include "updraft/fleet/PoolSettings.h"

namespace updraft::agent
{

using base::Json;
using build_pool::GitHubApp;
using build_pool::GitHubRunners;
using fleet::PoolSettings;

std::string GitHubSetup::check() const
{
    if (!PoolSettings::validOrganization(m_opt.organization))
    {
        return "--organization must be a name as in github.com/<organization>";
    }

    if (!GitHubApp::validId(m_opt.app))
    {
        return "--app must be the client ID on the App's page";
    }

    if (!m_opt.group.empty() && !PoolSettings::validGroup(m_opt.group))
    {
        return "--group must be a runner group's name";
    }

    const std::string bad = GitHubApp::keyProblem(m_opt.key);

    return bad.empty() ? "" : "the key file: " + bad;
}

std::optional<std::string> GitHubSetup::run(const std::string& config, std::string* why)
{
    const auto read = Json::parse(config);

    if (!read || !read->isObject())
    {
        *why = "the config is not JSON";

        return std::nullopt;
    }

    if (*why = check(); !why->empty())
    {
        return std::nullopt;
    }

    const GitHubApp app(m_opt.app, m_opt.key);
    const std::string name = m_opt.group.empty() ? "Default" : m_opt.group;
    const auto group = GitHubRunners(app, m_send, m_now).group(m_opt.organization, name, why);

    if (!group)
    {
        return std::nullopt;
    }

    m_log("GitHub knows the App in " + m_opt.organization + ", and the runner group " + name);

    if (group->openToPublic)
    {
        m_log("warning: public repositories may use this runner group, so a stranger's pull request could run on "
              "your VMs. Switch off \"Allow public repositories\" in the group.");
    }

    Json out = *read;
    Json vms = out["vms"];

    vms.set("github", Json().set("app", m_opt.app).set("key", m_opt.key));

    return out.set("vms", vms).dump(2) + "\n";
}

} // namespace updraft::agent
