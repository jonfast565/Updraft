#include "ProxmoxSetupServer.h"

#include "updraft/agent_work/ProxmoxAdopt.h"
#include "updraft/agent_work/ProxmoxSetup.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"

#include <doctest/doctest.h>

#include <cmath>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::agent;

ProxmoxSetupServer::ProxmoxSetupServer()
{
    o.pveDir = dir.filePath("pve");
    o.interfaces = dir.filePath("interfaces");
    o.sysNet = dir.filePath("net");
    o.loaders = dir.filePath("ipxe");
    o.dnsmasq = dir.filePath("dnsmasq");
    o.resolvConf = dir.filePath("resolv.conf");
    o.bridge = "vmbr1";

    for (const char* d : { "pve/nodes/pve1", "net/vmbr0/bridge", "net/vmbr0/brif/nic0", "ipxe" })
    {
        REQUIRE(base::Fs::makeDirs(dir.filePath(d)));
    }

    std::filesystem::create_directory_symlink("nodes/pve1", o.pveDir + "/local");
    put("interfaces", "auto lo\niface lo inet loopback\n");
    put("resolv.conf", "search lab\nnameserver 127.0.0.53\nnameserver 192.168.1.1\n");
}

void ProxmoxSetupServer::isolated()
{
    o.address = "10.20.0.1/24";
    o.natOut = "vmbr0";
    o.netboot = true;
    put("dnsmasq", "");
    put("ipxe/undionly.kpxe", "bios");
    put("ipxe/ipxe.efi", "efi");
    put("ipxe/ipxe-arm64.efi", "arm");
}

std::string ProxmoxSetupServer::json(const std::set<std::string>& all, const char* key)
{
    base::Json list = base::Json::Array{};

    for (const std::string& e : all)
    {
        list.push(base::Json().set(key, e));
    }

    return list.dump();
}

base::Process::Outcome ProxmoxSetupServer::run(const std::string& program, const std::vector<std::string>& a)
{
    const std::string line = program + " " + base::Text::join(a, " ");

    if (program == "pvesm")
    {
        return said(storages);
    }

    if (program == "pveversion")
    {
        return said(version);
    }

    if (program == "ip")
    {
        return said(a[2] == "addr" ? address : routes);
    }

    if (line.starts_with("pveum pool list"))
    {
        return said(json(pools, "poolid"));
    }

    if (line.starts_with("pveum user list"))
    {
        return said(json(users, "userid"));
    }

    if (line.starts_with("pveum role list"))
    {
        return said(json(roles, "roleid"));
    }

    if (line.starts_with("pveum user token list"))
    {
        return users.contains(a[3]) ? said(json(tokens, "tokenid")) : said("no such user", 2);
    }

    if (line.starts_with("qm config"))
    {
        return vms.contains(a[1]) ? said(vms.at(a[1])) : said("Configuration file does not exist", 2);
    }

    if (program == "pvesh")
    {
        base::Json all = base::Json::Array{};

        for (const auto& [number, text] : vms)
        {
            all.push(base::Json().set("vmid", std::stoi(number)).set("pool", pooled == number ? "updraft" : ""));
        }

        return said(all.dump());
    }

    changes.push_back(line);

    if (!failing.empty() && line.starts_with(failing))
    {
        return said("it broke", 1);
    }

    if (program == "ifup")
    {
        REQUIRE(base::Fs::makeDirs(o.sysNet + "/" + a[0] + "/bridge"));
    }

    if (line.starts_with("pveum pool add"))
    {
        pools.insert(a[2]);
    }

    if (line.starts_with("pveum user add"))
    {
        users.insert(a[2]);
    }

    if (line.starts_with("pveum role add"))
    {
        roles.insert(a[2]);
    }

    if (line.starts_with("pveum user token remove"))
    {
        tokens.erase(a[4]);
    }

    if (!line.starts_with("pveum user token add"))
    {
        return said("");
    }

    tokens.insert(a[4]);
    return said(R"({"full-tokenid":"agent@pve!updraft","info":{"privsep":"0"},"value":"0000aaaa-000)" +
                std::to_string(++tokensMade) + R"("})");
}

std::optional<std::string> ProxmoxSetupServer::setUp(const std::string& config, std::string* why)
{
    const auto exec = [this](const std::string& p, const std::vector<std::string>& a)
    {
        return run(p, a);
    };

    const auto keepLine = [this](const std::string& l)
    {
        log.push_back(l);
    };

    ProxmoxSetup setup(o, exec, keepLine);

    return setup.run(config, why);
}

std::optional<std::string> ProxmoxSetupServer::adopt(const std::string& config, const std::string& numbers,
                                                     std::string* why)
{
    const auto exec = [this](const std::string& p, const std::vector<std::string>& a)
    {
        return run(p, a);
    };

    const auto keepLine = [this](const std::string& l)
    {
        log.push_back(l);
    };

    return ProxmoxAdopt(o.dryRun, exec, keepLine).run(config, numbers, why);
}
