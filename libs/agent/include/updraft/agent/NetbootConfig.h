#pragma once
#include "updraft/agent/Export.h"
#include "updraft/base/Json.h"
#include "updraft/fleet/Netboot.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::agent {

// Dotted-quad IPv4 addresses as numbers, for the subnet checks.
class UPDRAFT_AGENT_EXPORT Ipv4 {
public:
    static std::optional<std::uint32_t> parse(std::string_view dotted);
    static std::string text(std::uint32_t address);
    static bool isNetmask(std::uint32_t mask);   // contiguous ones, then zeros
    // The interface exists and carries this address (never on Windows, where the boot server does not run).
    static bool onInterface(const std::string &interfaceName, const std::string &address);
};

// Where windows profiles get Windows from: wimboot (to boot WinPE) and the SMB share holding the install ISO's files,
// which WinPE maps with a lab account to run Setup. The account's password travels in clear text on the lab network
// (in the WinPE script the boot server hands out), so it is a read-only account for this share only.
struct UPDRAFT_AGENT_EXPORT WindowsSource {
    fleet::FileRef wimbootArm64, wimbootAmd64;   // wimboot.arm64 and wimboot (x86_64 UEFI) from the downloads folder
    std::string share;                           // \\host\name
    int sharePort = 0;                           // 0: 445; another port needs Windows 11 24H2 or later (net use /TCPPORT)
    std::string shareUser, sharePassword;
    bool configured() const { return !share.empty(); }
    // Text that lands in a cmd script: printable ASCII without cmd's special characters or quotes.
    static bool cmdSafe(std::string_view text);
    static bool validShare(std::string_view unc);
};

// The boot server role: this agent hands out addresses on one lab network (dnsmasq: DHCP and TFTP) and serves the
// boot files and installer configs that signed netboot commands name. It answers DHCP on that network, so everything
// about the network is the owner's, never a command's; it is off until they turn it on.
struct UPDRAFT_AGENT_EXPORT NetbootConfig {
    enum class Dhcp { Dnsmasq, Proxy, None };
    bool enabled = false;
    // dnsmasq: this agent is the lab network's DHCP and TFTP server (system scope only). none: another DHCP server (the
    // hypervisor's) sends iPXE clients to http://serve_as:http_port/pxe.ipxe; only HTTP is served here.
    // proxy: the network keeps its own DHCP server (a home router); dnsmasq only adds where to boot from, and gives out no
    // address (system scope only).
    Dhcp dhcp = Dhcp::Dnsmasq;
    bool runsDnsmasq() const { return dhcp != Dhcp::None; }
    std::string interfaceName;                      // the lab network's interface ("bridge100", "virbr1")
    std::string address;                            // this host's IPv4 on it: boot files and configs are served there
    std::string serveAs;                            // the address clients reach it at; default `address` (differs behind NAT)
    std::string netmask = "255.255.255.0";
    std::string rangeFirst, rangeLast;              // the addresses DHCP hands out, inside the subnet, not including `address`
    std::string router;                             // default: `address` (the host routes the lab network out, by NAT)
    std::vector<std::string> dns;                   // default: the router
    int leaseMinutes = 60;
    int httpPort = 8069;
    std::string dnsmasq;                            // absolute; "" = found in the usual sbin folders
    fleet::FileRef ipxeBios, ipxeEfi;               // undionly.kpxe and ipxe.efi from the downloads folder (one at least)
    fleet::FileRef ipxeArm64;                       // ipxe.efi for arm64 UEFI (DHCP client arch 11), and for arm64 boot disks
    // The agent config a profile's machine gets with the agent package ({{agent_install}}): public key, report URL and
    // token, groups. The boot server adds "label": the profile's host name. Owner-only, never from a command.
    base::Json agentConfig;
    WindowsSource windows;                          // windows profiles are refused while this is not set
    bool reportClients = false;                     // name MACs and addresses in the command's output (otherwise host names only)
    // dnsmasq's config, hosts file, leases and TFTP root. dnsmasq reads the hosts file and TFTP files after it has
    // dropped root, so this folder is world-readable and lives beside the (private) state folder: <state_dir>-netboot.
    std::string workDir;

    // Everything is checked; the first problem is returned as a reason naming the key.
    static bool read(const base::Json &o, const std::string &stateDir, NetbootConfig *out, std::string *why);
};

} // namespace updraft::agent
