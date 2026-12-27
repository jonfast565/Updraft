#include "ProxmoxSetupCommand.h"

#include "updraft/agent/ProxmoxSetup.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Fs.h"
#include "updraft/base/TrustedPath.h"

#include <iostream>
#ifndef _WIN32
#include <unistd.h>
#endif

using namespace updraft;
using agent::ProxmoxSetup;

base::CommandLine ProxmoxSetupCommand::options()
{
    base::CommandLine c("updraftd proxmox-setup",
                        "Lets this server's agent make VMs on it. Run it as root on the Proxmox VE server.");
    c.positionals(0, 0, "");
    c.add({ "bridge", "name", "the bridge new VMs are on", "" })
        .add({ "address", "address/bits", "make that bridge, isolated, with this address, such as 10.20.0.1/24", "" })
        .add(
        {
            "nat", "bridge", "let the new bridge's machines reach out through this one (turns IP forwarding on)", ""
        })
        .add({ "netboot", "", "be the boot server on the bridge (needs dnsmasq-base and ipxe)", "" })
        .add({ "storage", "name", "where VM disks go", "local-lvm" })
        .add({ "pool", "name", "the pool new VMs are in", "updraft" })
        .add({ "network", "name", "the bridge's name in vm commands", "lab" })
        .add({ "url", "url", "this server's address, when it has a certificate of its own", "" })
        .add({ "config", "file", "the agent's config", "/etc/updraft/agent.json" })
        .add({ "new-token", "", "replace the API token", "" })
        .add({ "dry-run", "", "only show what would be done", "" });
    return c;
}

bool ProxmoxSetupCommand::isRoot()
{
#ifdef _WIN32
    return false;
#else
    return geteuid() == 0;
#endif
}

ProxmoxSetup::Options ProxmoxSetupCommand::from(const base::CommandLine& c)
{
    ProxmoxSetup::Options o;
    o.bridge = c.value("bridge");
    o.address = c.value("address");
    o.natOut = c.value("nat");
    o.netboot = c.isSet("netboot");
    o.storage = c.value("storage");
    o.pool = c.value("pool");
    o.network = c.value("network");
    o.url = c.value("url");
    o.newToken = c.isSet("new-token");
    o.dryRun = c.isSet("dry-run");
    return o;
}

int ProxmoxSetupCommand::fail(const std::string& why)
{
    std::cerr << "error: " << why << "\n";
    return 1;
}

int ProxmoxSetupCommand::run(const std::vector<std::string>& args)
{
    base::CommandLine c = options();
    std::string why;

    if (!c.parse(args, &why))
    {
        std::cerr << "error: " << why << " (see --help)\n";
        return 3;
    }

    if (c.helpRequested())
    {
        std::cout << c.helpText();
        return 0;
    }

    if (!isRoot())
    {
        return fail("run this as root on the Proxmox VE server");
    }

    const std::string file = c.value("config");

    if (!base::TrustedPath::isTrusted(file, &why))
    {
        return fail("write the agent's config first: " + why);
    }

    const auto text = base::Fs::readFile(file, 1 << 20, &why);

    if (!text)
    {
        return fail("cannot read " + file + ": " + why);
    }

    const auto log = [](const std::string& line)
    {
        std::cout << line << "\n";
    };

    ProxmoxSetup setup(from(c), agent::VmHost::processExec(2 * 60 * 1000, {}, true), log);
    const auto made = setup.run(*text, &why);

    if (!made)
    {
        return fail(why);
    }

    if (c.isSet("dry-run"))
    {
        std::cout << "nothing was changed (--dry-run)\n";
        return 0;
    }

    if (!base::Fs::writeFileAtomic(file, *made, base::Fs::Access::Private, &why))
    {
        return fail("cannot write " + file + ": " + why);
    }

    std::cout << "wrote " << file << "\nnext: systemctl restart updraftd\n";
    return 0;
}
