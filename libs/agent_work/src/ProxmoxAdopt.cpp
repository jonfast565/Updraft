#include "updraft/agent_work/ProxmoxAdopt.h"

#include "Role.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/base/Text.h"
#include "updraft/vm_hosts/ProxmoxApi.h"

#include <algorithm>

namespace updraft::agent
{

using base::Json;
using base::Text;

namespace
{

// No VM.Allocate, which is the right to delete, and none to configure.
constexpr Role kRun
{
    "UpdraftKept",
    "VM.Audit VM.PowerMgmt VM.Snapshot"
};

constexpr Role kLook
{
    "UpdraftLook",
    "Datastore.Audit"
};

}

std::optional<std::vector<std::string>> ProxmoxAdopt::numbers(const std::string& text)
{
    const auto isDigit = [](char c)
    {
        return c >= '0' && c <= '9';
    };

    std::vector<std::string> out;

    for (const std::string& part : Text::split(text, ','))
    {
        const std::string number = Text::trimmed(part);

        if (number.size() < 3 || number.size() > 9 || number.front() == '0' || !std::ranges::all_of(number, isDigit))
        {
            return std::nullopt;
        }

        out.push_back(number);
    }

    return out;
}

std::string ProxmoxAdopt::change(const std::string& program, const std::vector<std::string>& args)
{
    m_log(program + " " + Text::join(args, " "));

    if (m_dryRun)
    {
        return {};
    }

    const auto result = m_exec(program, args);

    return result.ok() ? std::string() : vm_hosts::VmHost::failure(program + " " + args[0], result);
}

// In the agent's own pool its rights to delete would reach this VM, too.
std::string ProxmoxAdopt::look(const std::string& pool, Vm* vm) const
{
    const auto config = m_exec("qm", { "config", vm->number });

    if (!config.ok())
    {
        return vm_hosts::VmHost::failure("VM " + vm->number, config);
    }

    const auto all = m_exec("pvesh", { "get", "/cluster/resources", "--type", "vm", "--output-format", "json" });
    const auto list = all.ok() ? Json::parse(all.output) : std::nullopt;

    if (!list || !list->isArray())
    {
        return vm_hosts::VmHost::failure("pvesh get /cluster/resources", all);
    }

    const auto isIt = [&](const Json& one)
    {
        return std::to_string(one["vmid"].integer().value_or(0)) == vm->number;
    };

    const auto found = std::ranges::find_if(list->array(), isIt);

    if (found == list->array().end())
    {
        return "VM " + vm->number + " is not in this server's list";
    }

    if (!pool.empty() && (*found)["pool"].asString() == pool)
    {
        return "VM " + vm->number + " is in the pool " + pool +
               ", where the agent may delete VMs: take it out of the pool first";
    }

    for (const std::string& line : Text::split(config.output, '\n'))
    {
        const std::string disk = Text::trimmed(line.substr(std::min(line.size(), line.find(':') + 1)));
        const std::string storage = disk.substr(0, disk.find(':'));
        if (Text::contains(disk, "size=") && !Text::contains(disk, "media=cdrom") && storage != disk &&
            vm_hosts::ProxmoxApi::validId(storage))
        {
            vm->storages.insert(storage);
        }
    }

    return {};
}

std::string ProxmoxAdopt::makeRoles()
{
    const auto roles = m_exec("pveum", { "role", "list", "--output-format", "json" });
    const auto list = roles.ok() ? Json::parse(roles.output) : std::nullopt;

    if (!list || !list->isArray())
    {
        return vm_hosts::VmHost::failure("pveum role list", roles);
    }

    for (const Role& role : { kRun, kLook })
    {
        const auto isIt = [&](const Json& one)
        {
            return one["roleid"].asString() == role.name;
        };

        const bool have = std::ranges::any_of(list->array(), isIt);
        const std::string why = change("pveum", { "role", have ? "modify" : "add", role.name, "--privs", role.rights });
        if (!why.empty())
        {
            return why;
        }
    }

    return {};
}

std::string ProxmoxAdopt::give(const std::string& user, const Vm& vm)
{
    std::string why = change("pveum", { "acl", "modify", "/vms/" + vm.number, "--users", user, "--roles", kRun.name });

    for (const std::string& storage : vm.storages)
    {
        if (why.empty())
        {
            why = change("pveum", { "acl", "modify", "/storage/" + storage, "--users", user, "--roles", kLook.name });
        }
    }

    return why.empty() ? change("qm", { "set", vm.number, "--onboot", "1" }) : why;
}

std::optional<std::string> ProxmoxAdopt::run(const std::string& config, const std::string& vms, std::string* why)
{
    const auto wanted = numbers(vms);

    if (!wanted)
    {
        *why = "--adopt takes the numbers of VMs, such as 105 or 105,106";

        return std::nullopt;
    }

    const auto parsed = AgentConfig::fromJson(config, why);

    if (!parsed)
    {
        return std::nullopt;
    }

    const std::string token = parsed->vms.proxmox.token;
    const std::string user = token.substr(0, token.find('!'));

    if (token.empty() || user.starts_with("root@"))
    {
        *why = "the agent has no user of its own on this server yet: run proxmox-setup with --bridge first";

        return std::nullopt;
    }

    std::vector<Vm> all;

    for (const std::string& number : *wanted)
    {
        Vm vm
        {
            number,
            {}
        };

        if (*why = look(parsed->vms.proxmox.pool, &vm); !why->empty())
        {
            return std::nullopt;
        }

        all.push_back(std::move(vm));
    }

    *why = makeRoles();

    for (const Vm& vm : all)
    {
        if (why->empty())
        {
            *why = give(user, vm);
        }
    }

    if (!why->empty())
    {
        return std::nullopt;
    }

    Json out = *Json::parse(config);
    Json part = out["vms"];

    return out.set("vms", part.set("manage_others", true)).dump(2) + "\n";
}

} // namespace updraft::agent
