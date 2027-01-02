#include "Proxmox.h"

#include "support/TestLoop.h"
#include "updraft/agent_work/VmRunner.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/machine_facts/OwnedVm.h"

#include <cstdlib>
#include <string>

using namespace updraft;
using namespace updraft::agent;

base::Json Proxmox::object(const Fields& f)
{
    base::Json object = base::Json::Object{};

    for (const auto& [k, v] : f)
    {
        object.set(k, v);
    }

    return object;
}

void Proxmox::add(int vmid, const Fields& f)
{
    vms[vmid] = f;

    states[vmid] =
    {
        {
            "status",
            "stopped"
        }
    };
}

ProxmoxApi::Answer Proxmox::list(bool named) const
{
    base::Json all = base::Json::Array{};

    for (const auto& [vmid, f] : vms)
    {
        all.push(base::Json()
                     .set("type", "qemu")
                     .set("vmid", vmid)
                     .set("node", node)
                     .set("name", named && f.contains("name") ? f.at("name") : ""));
    }

    return ok(all);
}

ProxmoxApi::Answer Proxmox::run(const std::string& method, const std::string& path, const ProxmoxApi::Form& form)
{
    calls.push_back(method + " " + path +
                    (form.empty() ? "" : " " + base::Url::percentDecode(ProxmoxApi::encode(form))));

    if (!failing.empty() && base::Text::contains(calls.back(), failing))
    {
        return { 500, R"({"data":null,"message":"it broke on pve, not pve2\n"})", {} };
    }

    if (path == "/cluster/resources")
    {
        return list(false);
    }

    if (method == "GET" && path.ends_with("/qemu"))
    {
        return list(true);
    }

    if (path == "/cluster/nextid")
    {
        return ok(std::to_string(next));
    }

    if (base::Text::contains(path, "/capabilities/"))
    {
        return ok(base::Json(base::Json::Array{ base::Json().set("type", machine) }));
    }

    if (base::Text::contains(path, "/storage/"))
    {
        return ok(*base::Json::parse("{\"avail\":" + avail + "}"));
    }

    if (base::Text::contains(path, "/tasks/"))
    {
        return poll();
    }

    return change(method, path, Fields(form.begin(), form.end()));
}

ProxmoxApi::Answer Proxmox::poll()
{
    if (lost > 0)
    {
        --lost;
        return { 0, {}, "refused" };
    }

    return ok(++polls < 2 ? base::Json().set("status", "running")
                          : base::Json().set("status", "stopped").set("exitstatus", exit));
}

ProxmoxApi::Answer Proxmox::change(const std::string& method, const std::string& path, Fields f)
{
    const auto parts = base::Text::split(path, '/'); // "", nodes, pve, qemu, <vmid>, ...

    if (parts.size() == 4)
    {
        add(std::stoi(f["vmid"]), f);
        return task();
    }

    const int vmid = std::stoi(parts[4]);

    if (!vms.contains(vmid))
    {
        return { 500, R"({"data":null,"message":"Configuration file does not exist"})", {} };
    }

    if (const auto answer = snapshot(method, parts, f))
    {
        return *answer;
    }

    if (method == "DELETE")
    {
        vms.erase(vmid);
        return task();
    }

    const std::string verb = parts.back();

    if (parts.size() > 5 && parts[5] == "agent")
    {
        if (states[vmid]["status"] != "running" || !guestAnswers)
        {
            return { 500, R"({"data":null,"message":"QEMU guest agent is not running"})", {} };
        }

        if (verb == "file-write")
        {
            written[vmid] = { f["file"], f["content"] };
        }

        return ok({});
    }

    if (method == "GET")
    {
        return ok(object(verb == "config" ? vms[vmid] : states[vmid]));
    }

    if (verb == "clone")
    {
        Fields copy = vms[vmid];
        copy["name"] = f["name"];
        copy["smbios1"] = "uuid=0c0c0c0c-1111-2222-3333-444444444444";

        if (f["full"] == "0") // real ones differ each
        {
            copy["smbios1"] = "uuid=0c0c0c0c-1111-2222-3333-" + std::to_string(444444444000 + std::stoi(f["newid"]));
            copy.erase("template");
            ++next;
        }

        if (exit == "OK")
        {
            add(std::stoi(f["newid"]), copy);
        }
    }

    if (verb == "config")
    {
        for (const auto& [k, v] : f)
        {
            vms[vmid][k] = v;
        }
    }

    if (verb == "start")
    {
        states[vmid] =
        {
            {
                "status",
                "running"
            }
        };
    }

    if (verb == "stop" || verb == "shutdown")
    {
        states[vmid] =
        {
            {
                "status",
                "stopped"
            }
        };
    }

    if (verb == "suspend")
    {
        states[vmid] =
        {
            {
                "status",
                "stopped"
            },
            {
                "lock",
                "suspended"
            }
        };
    }

    return task();
}

std::optional<ProxmoxApi::Answer> Proxmox::snapshot(const std::string& method, const std::vector<std::string>& parts,
                                                    Fields& f)
{
    const int vmid = std::stoi(parts[4]);

    if (parts.size() > 5 && parts[5] == "feature")
    {
        return ok(base::Json().set("hasFeature", canSnapshot ? 1 : 0));
    }

    if (parts.size() < 6 || parts[5] != "snapshot")
    {
        return std::nullopt;
    }

    auto& mine = shots[vmid];

    if (method == "GET")
    {
        base::Json all = base::Json::Array{};

        for (const auto& [name, memory] : mine)
        {
            all.push(base::Json().set("name", name).set("vmstate", memory ? 1 : 0));
        }

        return ok(all.push(base::Json().set("name", "current")));
    }

    if (method == "DELETE")
    {
        const auto isIt = [&](const auto& s)
        {
            return s.first == parts[6];
        };

        std::erase_if(mine, isIt);
    }
    else if (parts.back() == "snapshot")
    {
        mine.emplace_back(f["snapname"], f["vmstate"] == "1");
    }

    return task();
}

std::string Proxmox::line(const std::string& start) const
{
    for (const std::string& c : calls)
    {
        if (c.starts_with(start))
        {
            return c;
        }
    }

    return {};
}
