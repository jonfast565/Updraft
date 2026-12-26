#pragma once
#include "updraft/agent/Export.h"
#include "updraft/base/Json.h"
#include "updraft/boot_net/BootNetwork.h"
#include "updraft/fleet/Netboot.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::agent {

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
struct UPDRAFT_AGENT_EXPORT NetbootConfig : boot_net::BootNetwork {
    bool enabled = false;
    // Who runs dnsmasq: this agent, which then must be the system's (ports 67 and 69), or the boot helper beside it ("dhcp": "helper"). The
    // helper has the network in a file of root's, so nothing of it is set here: BootServer takes it over once the helper has named it.
    bool helper = false;
    bool runsDnsmasq() const { return !helper && dhcp != Dhcp::None; }
    std::string dnsmasq;                            // absolute; "" = looked for (boot_net::DnsmasqProgram)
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
