#include "ProxmoxSetupCommand.h"

#include "updraft/agent_work/ProxmoxAdopt.h"
#include "updraft/agent_work/ProxmoxSetup.h"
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
    base::CommandLine line("updraftd proxmox-setup",
                           "Lets this server's agent make VMs on it. Run it as root on the Proxmox VE server.");

    line.positionals(0, 0, "");
    line.add({ "bridge", "name", "the bridge new VMs are on", "" })
        .add({ "address", "address/bits", "make that bridge, isolated, with this address, such as 10.20.0.1/24", "" })
        .add(
        {
            "nat", "bridge", "let the new bridge's machines reach out through this one (turns IP forwarding on)", ""
        })
        .add({ "netboot", "", "be the boot server on the bridge (needs dnsmasq-base and ipxe)", "" })
        .add({ "storage", "name", "where VM disks go", "local-lvm" })
        .add({ "pool", "name", "the pool new VMs are in", "updraft" })
        .add({ "network", "name", "the bridge's name in vm commands", "lab" })
        .add(
            {
                "adopt", "numbers",
                "instead: let the agent run these VMs, such as 105,106, and never delete them; they start with the server",
                ""
            })
        .add({ "url", "url", "this server's address, when it has a certificate of its own", "" })
        .add({ "config", "file", "the agent's config", "/etc/updraft/agent.json" })
        .add({ "new-token", "", "replace the API token", "" })
        .add({ "dry-run", "", "only show what would be done", "" });
    return line;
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
    ProxmoxSetup::Options options;
    options.bridge = c.value("bridge");
    options.address = c.value("address");
    options.natOut = c.value("nat");
    options.netboot = c.isSet("netboot");
    options.storage = c.value("storage");
    options.pool = c.value("pool");
    options.network = c.value("network");
    options.url = c.value("url");
    options.newToken = c.isSet("new-token");
    options.dryRun = c.isSet("dry-run");

    return options;
}

int ProxmoxSetupCommand::fail(const std::string& why)
{
    std::cerr << "error: " << why << "\n";
    return 1;
}

int ProxmoxSetupCommand::run(const std::vector<std::string>& args)
{
    base::CommandLine commandLine = options();
    std::string why;

    if (!commandLine.parse(args, &why))
    {
        std::cerr << "error: " << why << " (see --help)\n";
        return 3;
    }

    if (commandLine.helpRequested())
    {
        std::cout << commandLine.helpText();
        return 0;
    }

    if (!isRoot())
    {
        return fail("run this as root on the Proxmox VE server");
    }

    const std::string file = commandLine.value("config");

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

    const auto exec = vm_hosts::VmHost::processExec(2 * 60 * 1000, {}, true);
    const std::string adopted = commandLine.value("adopt");
    const auto made = adopted.empty()
                          ? ProxmoxSetup(from(commandLine), exec, log).run(*text, &why)
                          : agent::ProxmoxAdopt(commandLine.isSet("dry-run"), exec, log).run(*text, adopted, &why);

    if (!made)
    {
        return fail(why);
    }

    if (commandLine.isSet("dry-run"))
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
