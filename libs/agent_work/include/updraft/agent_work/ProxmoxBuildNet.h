// +--------------------------------------------------------------------------------------------------+
// | File:        ProxmoxBuildNet.h                                                                   |
// | Description: `updraftd proxmox-setup --builds vmbr2`, run by root on a Proxmox VE server: a      |
// |              bridge for VMs that build what somebody else wrote.                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_work/Export.h"
#include "updraft/agent_work/ProxmoxSetup.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace updraft::agent
{

// `updraftd proxmox-setup --builds vmbr2`, run by root on a Proxmox VE server: a bridge for VMs that build what
// somebody else wrote. They reach the internet and nothing at home, except one address and port if that is wanted.
class UPDRAFT_AGENT_WORK_EXPORT ProxmoxBuildNet
{
public:
    struct Options
    {
        std::string bridge;
        std::string address; // this server's on it: "10.30.0.1/24"
        std::string natOut;  // the bridge that leads to the internet
        std::string reach;   // "192.168.1.5:8443", the one thing at home they may use; "" = none
        std::string dns = "1.1.1.1,9.9.9.9";
        std::string network = "builds"; // its name in the agent's settings
        bool dryRun = false;
        // Where things are; tests put others in.
        std::string interfaces = "/etc/network/interfaces";
        std::string scripts = "/etc/network";
        std::string sysNet = "/sys/class/net";
        std::string dnsmasq = "/usr/sbin/dnsmasq";
    };

    using Log = std::function<void(const std::string& line)>;

    ProxmoxBuildNet(Options options, vm_hosts::VmHost::Exec exec, Log log)
        : m_opt(std::move(options)),
          m_exec(std::move(exec)),
          m_log(std::move(log))
    {}

    // The config file's text in, the new text out; nullopt and why when it cannot be done.
    std::optional<std::string> run(const std::string& config, std::string* why);

    // What ifup and ifdown call: the firewall's rules for the bridge, and who gives its VMs their addresses. Run twice
    // it does the same as once.
    std::string script() const;

private:
    struct Reach
    {
        std::string address;
        std::int64_t port = 0;
    };

    std::string check(); // "" or why not
    std::string checkReach();
    std::string make(const std::string& user, const std::string& pool);

    std::string scriptFile() const { return m_opt.scripts + "/updraft-" + m_opt.bridge; }

    std::string stanza() const;
    std::optional<std::string> guestRights(std::string* why) const; // their names differ from Proxmox VE 8 to 9

    Options m_opt;
    vm_hosts::VmHost::Exec m_exec;
    Log m_log;
    std::optional<ProxmoxSetup::Subnet> m_net;
    std::optional<Reach> m_reach;
    std::vector<std::string> m_dns;
};

} // namespace updraft::agent
