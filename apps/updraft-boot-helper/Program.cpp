#include "Program.h"

#include "updraft/base/CommandLine.h"
#include "updraft/base/Environment.h"
#include "updraft/base/Process.h"
#include "updraft/base/ServiceLog.h"
#include "updraft/base/Text.h"
#include "updraft/boot_helper/BootHelper.h"
#include "updraft/boot_helper/HelperSetup.h"
#include "updraft/io/EventLoop.h"

#include <csignal>
#include <cstdlib>
#include <iostream>
#include <map>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace updraft;
using namespace updraft::boot_helper;

base::CommandLine Program::commandLine()
{
    base::CommandLine line("updraft-boot-helper",
                           "Lets an agent that is not root start other computers over the network. Setup needs sudo.");

    line.sayVersion();
    line.positionals(1, 1, "install | status | uninstall | run");
    line.add({ "interface", "name", "the network's interface, such as en0", "" })
        .add({ "address", "address", "this computer's IPv4 address there", "" })
        .add({ "netmask", "mask", "the network's mask", "255.255.255.0" })
        .add(
        {
            "dhcp", "mode", "proxy: the network has a DHCP server (a router). dnsmasq: this computer is the only one",
            "proxy"
        })
        .add({ "range", "first,last", "the addresses to give out (dnsmasq only)", "" })
        .add({ "router", "address", "the machines' router (dnsmasq only); default: this computer", "" })
        .add({ "dns", "address", "their name server (dnsmasq only); default: the router", "", {}, true })
        .add({ "http-port", "port", "where the agent serves the files", "8069" })
        .add({ "user", "account", "the account the agent runs as; default: who ran sudo", "" })
        .add({ "bios", "file", "iPXE for BIOS machines (undionly.kpxe)", "" })
        .add({ "efi", "file", "iPXE for x86 UEFI machines (ipxe.efi)", "" })
        .add({ "arm64", "file", "iPXE for ARM UEFI machines", "" })
        .add({ "dnsmasq", "file", "the dnsmasq to copy; default: the system's, or Homebrew's", "" })
        .add({ "yes", "", "don't ask", "" });
    return line;
}

int Program::main(int argc, char** argv)
{
    base::CommandLine line = commandLine();

    std::string why;
    if (!line.parse(argc, argv, &why))
    {
        std::cerr << "error: " << why << " (see --help)\n";
        return 3;
    }

    if (line.answered())
    {
        return 0;
    }

    static const std::map<std::string, int (*)(const base::CommandLine&)> commands
    {
        { "install", &install },
        { "uninstall", &uninstall },
        { "status", &status },
        { "run", &run }
    };

    const auto it = commands.find(line.positional().front());

    if (it == commands.end())
    {
        std::cerr << "error: unknown command (see --help)\n";
        return 3;
    }

    if (it->first != "status" && ::geteuid() != 0)
    {
        return fail("run this with sudo");
    }

    ::umask(022);
    return it->second(line);
}

int Program::install(const base::CommandLine& c)
{
    using base::Json;
    HelperSetup::Request request;
    const auto port = [&]
    {
        std::int64_t n = 0;

        return base::Text::toInt64(c.value("http-port"), &n) ? n : 0;
    }();
    request.network = Json::Object();

    request.network.set("interface", c.value("interface"))
        .set("address", c.value("address"))
        .set("netmask", c.value("netmask"))
        .set("dhcp", c.value("dhcp"))
        .set("http_port", port);

    Json range = Json::Array{};
    Json dns = Json::Array{};

    if (c.isSet("range"))
    {
        for (const std::string& a : base::Text::split(c.value("range"), ','))
        {
            range.push(a);
        }
    }

    for (const std::string& a : c.values("dns"))
    {
        dns.push(a);
    }

    if (c.isSet("range"))
    {
        request.network.set("dhcp_range", std::move(range));
    }

    if (c.isSet("router"))
    {
        request.network.set("router", c.value("router"));
    }

    if (c.isSet("dns"))
    {
        request.network.set("dns", std::move(dns));
    }

    const char* sudoer = std::getenv("SUDO_USER");

    request.user = c.isSet("user") ? c.value("user") : sudoer ? sudoer : "";
    request.iPxeBios = c.value("bios");
    request.iPxeEfi = c.value("efi");
    request.iPxeArm64 = c.value("arm64");
    request.dnsmasq = c.value("dnsmasq");

    HelperSetup::System system = HelperSetup::System::real();

    if (c.isSet("yes"))
    {
        system.ask = [](const std::string&)
        {
            return true;
        };
    }

    std::string why;

    return HelperSetup(std::move(system)).install(request, &why) ? 0 : fail(why);
}

int Program::uninstall(const base::CommandLine&)
{
    std::string why;

    return HelperSetup(HelperSetup::System::real()).uninstall(&why) ? 0 : fail(why);
}

int Program::status(const base::CommandLine&)
{
    return HelperSetup(HelperSetup::System::real()).status() ? 0 : 1;
}

int Program::run(const base::CommandLine&)
{
    std::signal(SIGPIPE, SIG_IGN);

    std::string why;
    BootHelper::Options options;
    options.places = HelperPlaces::ofSystem();
    const auto config = HelperConfig::load(options.places, &why);

    if (!config)
    {
        return fail(why);
    }

    options.config = *config;

    io::EventLoop loop;

    watchSignals(loop);
    keepLogSmall(loop);

    const auto log = [](const std::string& line)
    {
        std::cerr << "updraft-boot-helper: " << line << std::endl;
    };

    BootHelper helper(loop, std::move(options), log);
    if (!helper.start(&why))
    {
        return fail(why);
    }

    loop.run();
    return 0;
}

void Program::keepLogSmall(io::EventLoop& loop)
{
    base::ServiceLog::keepSmall();

    const auto callback = [&loop]
    {
        keepLogSmall(loop);
    };

    loop.after(std::chrono::hours(1), callback);
}

void Program::watchSignals(io::EventLoop& loop)
{
    if (::pipe(s_pipe) != 0)
    {
        return;
    }

    for (const int fd : s_pipe)
    {
        ::fcntl(fd, F_SETFD, FD_CLOEXEC);
    }

    const auto callback = [&loop](int)
    {
        loop.stop();
    };

    loop.watch(s_pipe[0], io::Reactor::Read, callback);
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
}
