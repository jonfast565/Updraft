// +--------------------------------------------------------------------------------------------------+
// | File:        DnsmasqRunner.h                                                                     |
// | Description: dnsmasq on one network, with the files it reads.                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/boot_net/BootHost.h"
#include "updraft/boot_net/BootNetwork.h"
#include "updraft/boot_net/DhcpLease.h"
#include "updraft/boot_net/DnsmasqProgram.h"
#include "updraft/boot_net/Export.h"
#include "updraft/boot_net/Problem.h"

#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::boot_net
{

// dnsmasq on one network, with the files it reads. It runs until this goes away; when it stops by itself it is started
// again, and given up after five stops within five minutes.
class UPDRAFT_BOOT_NET_EXPORT DnsmasqRunner
{
public:
    struct Options
    {
        BootNetwork network;
        std::string
            workDir; // dnsmasq's config, hosts file, leases and TFTP root: world-readable, since dnsmasq drops root
        std::string filesDir; // where the network's iPXE files are; each must still match its hash
        std::string program;  // named by the owner; "" = looked for
        DnsmasqProgram programs = {};
        std::chrono::milliseconds pause = std::chrono::seconds(2); // before it is started again, longer each time
        std::chrono::milliseconds settle =
            std::chrono::seconds(1); // one that stops within it never ran: run() waits this long
    };

    // Called on a thread of the runner's own.
    struct Events
    {
        std::function<void(const DhcpLease&)> lease;
        std::function<void(const Problem&)> gaveUp;
    };

    DnsmasqRunner(Options options, Events events);
    ~DnsmasqRunner();
    DnsmasqRunner(const DnsmasqRunner&) = delete;
    DnsmasqRunner& operator=(const DnsmasqRunner&) = delete;

    Problem prepare(const std::vector<BootHost>& hosts); // the files: codes io, file
    Problem run();                                       // dnsmasq itself, after it accepted its config: code dnsmasq
    void setHosts(const std::vector<BootHost>& hosts);   // a running dnsmasq reads them again

private:
    class Supervisor;
    static bool publish(const std::string& path, std::string_view text); // 0644, for dnsmasq after it drops root

    std::string configPath() const { return m_o.workDir + "/dnsmasq.conf"; }

    Problem copyLoaders(const std::string& tftp) const;

    Options m_o;
    Events m_events;
    std::unique_ptr<Supervisor> m_supervisor;
};

} // namespace updraft::boot_net
