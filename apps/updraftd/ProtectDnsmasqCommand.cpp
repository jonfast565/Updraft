#include "ProtectDnsmasqCommand.h"

#include "updraft/base/CommandLine.h"
#include "updraft/boot_net/DnsmasqProgram.h"

#include <iostream>
#ifndef _WIN32
#include <unistd.h>
#endif

using namespace updraft;
using boot_net::DnsmasqProgram;

int ProtectDnsmasqCommand::fail(const std::string& why)
{
    std::cerr << "error: " << why << "\n";
    return 1;
}

bool ProtectDnsmasqCommand::isRoot()
{
#ifdef _WIN32
    return false;
#else
    return ::geteuid() == 0;
#endif
}

int ProtectDnsmasqCommand::run(const std::vector<std::string>& args)
{
#ifndef __APPLE__
    (void)args;
    return fail("only a Mac needs this: elsewhere the system's own dnsmasq belongs to root already");
#endif

    base::CommandLine c(
        "updraftd protect-dnsmasq",
        "Copies Homebrew's dnsmasq where only administrators can change it, for a boot server that runs as root.");

    c.positionals(0, 0, "");
    c.add({ "from", "file", "the dnsmasq to copy; default: Homebrew's", "" }).add({ "yes", "", "don't ask" });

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
        return fail("run this with sudo");
    }

    const DnsmasqProgram programs;
    const auto found = programs.candidate(c.value("from"), &why);

    if (!found)
    {
        return fail(why);
    }

    std::cout << found->described() << "Root will run this copy: " << programs.copyPath() << "\n";

    if (!c.isSet("yes") && !base::CommandLine::confirmed("Copy it?"))
    {
        return fail("nothing was changed");
    }

    if (!programs.keep(*found, &why))
    {
        return fail(why);
    }

    std::cout << "Copied. After an update of dnsmasq, run this again.\n";
    return 0;
}
