#include "updraft/vm_hosts/ProxmoxServer.h"

#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/vm_hosts/ProxmoxConfig.h"
#include "updraft/vm_hosts/ProxmoxHost.h"

namespace updraft::vm_hosts
{

using base::Json;
using base::Text;

namespace
{

constexpr int kPollMs = 1000;
constexpr int kLostPolls = 30;

} // namespace

// Where the VM is now (a cluster may have moved it), and proof that it is the one this agent made.
ProxmoxServer::Place ProxmoxServer::find(const std::string& text) const
{
    const auto id = ProxmoxHost::idFrom(text);

    if (!id)
    {
        return { {}, {}, "the agent's record of this VM cannot be read", {} };
    }

    const auto all = m_api.get("/cluster/resources", { { "type", "vm" } });

    if (!all.ok())
    {
        return { {}, {}, all.error, {} };
    }

    for (const Json& vm : all.data.array())
    {
        const std::string node = vm["node"].asString();

        if (ProxmoxConfig::textOf(vm["vmid"]) != std::to_string(id->vmid) || vm["type"].asString() != "qemu" ||
            !ProxmoxApi::validId(node))
        {
            continue;
        }

        const std::string path = "/nodes/" + node + "/qemu/" + std::to_string(id->vmid);
        const auto config = m_api.get(path + "/config");

        if (!config.ok())
        {
            return { {}, {}, config.error, {} };
        }

        if (ProxmoxConfig::uuidFrom(config.data["smbios1"].asString()) != id->uuid)
        {
            return { {}, {}, "this number now belongs to another VM, so it was not touched", {}, true };
        }

        return { path, node, {}, config.data };
    }

    // a token without rights is shown an empty list, which says nothing about this VM
    return { {}, {}, "Proxmox shows this token no such VM", {}, all.data.isArray() && !all.data.array().empty() };
}

// A task's id names the node it runs on: UPID:<node>:... A lost answer is asked for again; the task runs on regardless.
std::string ProxmoxServer::finished(const ProxmoxApi::Reply& started, const std::string& what, int minutes) const
{
    if (!started.ok())
    {
        return started.error;
    }

    const std::string upid = started.data.asString();
    const auto parts = Text::split(upid, ':');

    if (parts.size() < 3 || parts[0] != "UPID" || !ProxmoxApi::validId(parts[1]))
    {
        return what + ": Proxmox named no task";
    }

    const std::string path = "/nodes/" + parts[1] + "/tasks/" + base::Url::percentEncode(upid) + "/status";
    int lost = 0;
    for (int i = 0; i < minutes * 60 * 1000 / kPollMs; ++i)
    {
        const auto now = m_api.get(path);

        lost = now.ok() ? 0 : lost + 1;

        if (lost > kLostPolls)
        {
            return what + ": not known how it ended: " + now.error;
        }

        if (now.ok() && now.data["status"].asString() == "stopped")
        {
            const std::string how = now.data["exitstatus"].asString();

            return how == "OK" || how.starts_with("WARNINGS")
                       ? std::string()
                       : what + ": " +
                             (how.empty() ? "failed" : ProxmoxApi::withoutWord(Text::leftUtf16(how, 300), parts[1]));
        }

        if (m_leave && m_leave())
        {
            return what + ": the agent is quitting; Proxmox goes on with it";
        }

        m_pause(kPollMs);
    }

    return what + ": not done after " + std::to_string(minutes) + " minutes; Proxmox goes on with it";
}

} // namespace updraft::vm_hosts
