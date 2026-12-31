// +--------------------------------------------------------------------------------------------------+
// | File:        ProxmoxSetup.h                                                                      |
// | Description: Prepares a Proxmox VE server for the agent: pool, limited token, storage, network   |
// |              and config.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// `updraftd proxmox-setup`, run by root on a Proxmox VE server: a pool, a user whose token may only use that pool, one
// storage and one bridge, an isolated bridge when asked for, and the agent's config that uses them. Everything is
// looked at before anything is changed, and what is there already is kept, so it can be run again.

#include "updraft/agent_work/Export.h"
#include "updraft/base/Json.h"
#include "updraft/vm_hosts/VmHost.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace updraft::agent
{

class UPDRAFT_AGENT_WORK_EXPORT ProxmoxSetup
{
public:
    struct Options
    {
        std::string storage = "local-lvm";
        std::string pool = "updraft";
        std::string network = "lab";
        std::string bridge;
        std::string address;   // "10.20.0.1/24": make the bridge, without a physical port; "" = it is there
        std::string natOut;    // the bridge whose network the new one may reach out through; "" = none
        std::string url;       // "" = this server under Proxmox's own certificate
        bool netboot = false;  // also be the boot server on the bridge
        bool newToken = false; // replace a token this config does not hold
        bool dryRun = false;
        // Where things are; tests put others in.
        std::string pveDir = "/etc/pve";
        std::string interfaces = "/etc/network/interfaces";
        std::string sysNet = "/sys/class/net";
        std::string loaders = "/usr/lib/ipxe";
        std::string dnsmasq = "/usr/sbin/dnsmasq";
        std::string resolvConf = "/etc/resolv.conf";
    };

    using Log = std::function<void(const std::string& line)>;

    ProxmoxSetup(Options options, vm_hosts::VmHost::Exec exec, Log log)
        : m_opt(std::move(options)),
          m_exec(std::move(exec)),
          m_log(std::move(log))
    {}

    // The config file's text in, the new text out; nullopt and why when it cannot be done. The new text holds the
    // token.
    std::optional<std::string> run(const std::string& config, std::string* why);

    struct Subnet
    {
        std::uint32_t address = 0;
        std::uint32_t mask = 0;
        std::string own;
        std::string text;
        std::string netmask;
        std::string first;
        std::string last;
    }; // text: 10.20.0.0/24

    static std::optional<Subnet>
    subnetFrom(const std::string& address); // a private /16 to /28, not its first or last address
    static std::string stanza(const std::string& bridge, const Subnet& net, const std::string& natOut);

private:
    static constexpr const char* kUser = "agent@pve";
    static constexpr const char* kTokenName = "updraft";

    static bool guestPort(const std::string& name);
    static std::string failure(const std::string& what, const base::Process::Outcome& o);
    static std::optional<std::string> small(const std::string& file);
    static bool isBridgeName(const std::string& s);
    static base::Json nameServers(const std::string& file);

    // Each of these returns "" or why not.
    std::string checkOptions();
    std::string checkServer();
    std::string checkBridge();
    std::string checkNewBridge();
    std::string checkNetboot();
    std::string wayOut() const; // a port of the bridge that no guest has
    void findLoaders();
    std::string checkToken();
    std::string makeBridge();
    std::string makeRights();
    std::string makeToken(std::string* token);
    std::string copyLoaders();
    base::Json merged(const std::string& token) const;
    base::Json netbootPart() const;
    bool lists(const std::vector<std::string>& args, const char* key, const std::string& value, std::string* why) const;
    std::string change(const std::string& program, const std::vector<std::string>& args, std::string* output = nullptr);

    Options m_opt;
    vm_hosts::VmHost::Exec m_exec;
    Log m_log;
    base::Json m_config;
    // m_token: the one the config holds
    std::string m_node;
    std::string m_url;
    std::string m_caFile;
    std::string m_token;
    std::string m_downloads;
    std::optional<Subnet> m_net;

    struct Loader
    {
        std::string key;
        std::string from;
        std::string name;
        std::string sha256;
    };

    std::vector<Loader> m_loaders;
};

} // namespace updraft::agent
