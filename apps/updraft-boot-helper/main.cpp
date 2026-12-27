// updraft-boot-helper: root's part of a boot server whose agent runs as a user (docs/netboot.md).
//   sudo updraft-boot-helper install --interface en0 --address 10.0.0.20 --dhcp proxy --efi ipxe.efi
//   updraft-boot-helper status        sudo updraft-boot-helper uninstall
//   updraft-boot-helper run           what the service starts
#include "updraft/base/CommandLine.h"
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

namespace
{

class Program
{
public:
    static int main(int argc, char** argv);

private:
    static base::CommandLine commandLine();

    static int fail(const std::string& why)
    {
        std::cerr << "error: " << why << "\n";
        return 1;
    }

    static int install(const base::CommandLine& c);
    static int uninstall(const base::CommandLine& c);
    static int status(const base::CommandLine& c);
    static int run(const base::CommandLine& c);
    static void watchSignals(io::EventLoop& loop);
    static void keepLogSmall(io::EventLoop& loop);

    static void onSignal(int)
    {
        const char c = 1;
        (void)!::write(s_pipe[1], &c, 1);
    }

    static inline int s_pipe[2] = { -1, -1 };
};

base::CommandLine Program::commandLine()
{
    base::CommandLine c("updraft-boot-helper",
                        "Lets an agent that is not root start other computers over the network. Setup needs sudo.");
    c.sayVersion();
    c.positionals(1, 1, "install | status | uninstall | run");
    c.add({ "interface", "name", "the network's interface, such as en0", "" })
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
    return c;
}

int Program::main(int argc, char** argv)
{
    base::CommandLine c = commandLine();

    std::string why;
    if (!c.parse(argc, argv, &why))
    {
        std::cerr << "error: " << why << " (see --help)\n";
        return 3;
    }

    if (c.answered())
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

    const auto it = commands.find(c.positional().front());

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
    return it->second(c);
}

int Program::install(const base::CommandLine& c)
{
    using base::Json;
    HelperSetup::Request r;
    const auto port = [&]
    {
        std::int64_t n = 0;
        return base::Text::toInt64(c.value("http-port"), &n) ? n : 0;
    }();
    r.network = Json::Object();
    r.network.set("interface", c.value("interface"))
        .set("address", c.value("address"))
        .set("netmask", c.value("netmask"))
        .set("dhcp", c.value("dhcp"))
        .set("http_port", port);
    Json range = Json::Array{}, dns = Json::Array{};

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
        r.network.set("dhcp_range", std::move(range));
    }

    if (c.isSet("router"))
    {
        r.network.set("router", c.value("router"));
    }

    if (c.isSet("dns"))
    {
        r.network.set("dns", std::move(dns));
    }

    const char* sudoer = std::getenv("SUDO_USER");
    r.user = c.isSet("user") ? c.value("user") : sudoer ? sudoer : "";
    r.iPxeBios = c.value("bios");
    r.iPxeEfi = c.value("efi");
    r.iPxeArm64 = c.value("arm64");
    r.dnsmasq = c.value("dnsmasq");
    HelperSetup::System system = HelperSetup::System::real();

    if (c.isSet("yes"))
    {
        system.ask = [](const std::string&)
        {
            return true;
        };
    }

    std::string why;
    return HelperSetup(std::move(system)).install(r, &why) ? 0 : fail(why);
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
    BootHelper::Options o;
    o.places = HelperPlaces::ofSystem();
    const auto config = HelperConfig::load(o.places, &why);

    if (!config)
    {
        return fail(why);
    }

    o.config = *config;
    io::EventLoop loop;
    watchSignals(loop);
    keepLogSmall(loop);

    BootHelper helper(loop, std::move(o),
                      [](const std::string& line)
                      {
                          std::cerr << "updraft-boot-helper: " << line << std::endl;
                      });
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
    loop.after(std::chrono::hours(1),
               [&loop]
               {
                   keepLogSmall(loop);
               });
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

    loop.watch(s_pipe[0], io::Reactor::Read,
               [&loop](int)
               {
                   loop.stop();
               });
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
}

} // namespace

int main(int argc, char** argv)
{
    return Program::main(argc, argv);
}
