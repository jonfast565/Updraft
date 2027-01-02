#include "PveChanges.h"

#include "updraft/base/Json.h"
#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft::agent
{

using base::Json;
using base::Text;

std::string PveChanges::run(const std::string& program, const std::vector<std::string>& args, std::string* output)
{
    m_log(program + " " + Text::join(args, " "));

    if (m_dryRun)
    {
        return {};
    }

    const auto result = m_exec(program, args);

    if (output)
    {
        *output = result.output;
    }

    return result.ok() ? std::string() : vm_hosts::VmHost::failure(program + " " + args[0], result);
}

bool PveChanges::lists(const std::vector<std::string>& args, const char* key, const std::string& value,
                       std::string* why) const
{
    std::vector<std::string> all = args;

    all.insert(all.end(), { "--output-format", "json" });

    const auto result = m_exec("pveum", all);
    const auto list = result.ok() ? Json::parse(result.output) : std::nullopt;

    if (!list || !list->isArray())
    {
        *why = vm_hosts::VmHost::failure("pveum " + args[0] + " list", result);

        return false;
    }

    const auto matches = [&](const Json& e)
    {
        return e[key].asString() == value;
    };

    return std::ranges::any_of(list->array(), matches);
}

std::string PveChanges::role(const Role& role)
{
    std::string why;
    const bool have = lists({ "role", "list" }, "roleid", role.name, &why);

    return why.empty() ? run("pveum", { "role", have ? "modify" : "add", role.name, "--privs", role.rights }) : why;
}

std::string PveChanges::allow(const Role& role, const std::string& path, const std::string& user)
{
    return run("pveum", { "acl", "modify", path, "--users", user, "--roles", role.name });
}

} // namespace updraft::agent
