#pragma once
#include "updraft/base/Json.h"
#include "updraft/boot_net/Export.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::boot_net {

// A file beside others in one folder, pinned by hash.
struct UPDRAFT_BOOT_NET_EXPORT BootFile {
    std::string name;     // a bare file name
    std::string sha256;   // lower-case hex
    bool empty() const { return name.empty() && sha256.empty(); }
    bool operator==(const BootFile &) const = default;
    static bool validName(std::string_view name);
    static bool read(const base::Json &o, BootFile *out);   // absent is fine and empty
};

// A machine dnsmasq gives a name to.
struct UPDRAFT_BOOT_NET_EXPORT BootHost {
    std::string mac;        // lower-case aa:bb:cc:dd:ee:ff
    std::string hostname;   // one lower-case DNS label
    bool operator==(const BootHost &) const = default;
};

// The network a boot server works on. It answers DHCP there, so all of this is the machine's owner's, never a command's.
struct UPDRAFT_BOOT_NET_EXPORT BootNetwork {
    // Dnsmasq: this machine is the network's DHCP and TFTP server. Proxy: the network keeps its own DHCP server (a home router); dnsmasq only
    // adds where to boot from, and gives out no address. None: another DHCP server (the hypervisor's) sends iPXE clients to
    // http://serve_as:http_port/pxe.ipxe; only HTTP is served here.
    enum class Dhcp { Dnsmasq, Proxy, None };
    Dhcp dhcp = Dhcp::Dnsmasq;
    std::string interfaceName;                      // the network's interface ("bridge100", "virbr1")
    std::string address;                            // this host's IPv4 on it: boot files and configs are served there
    std::string serveAs;                            // the address clients reach it at; default `address` (differs behind NAT)
    std::string netmask = "255.255.255.0";
    std::string rangeFirst, rangeLast;              // the addresses DHCP hands out, inside the subnet, not including `address`
    std::string router;                             // default: `address` (the host routes the lab network out, by NAT)
    std::vector<std::string> dns;                   // default: the router
    int leaseMinutes = 60;
    int httpPort = 8069;
    BootFile ipxeBios, ipxeEfi;                     // undionly.kpxe and ipxe.efi (one at least for dnsmasq)
    BootFile ipxeArm64;                             // ipxe.efi for arm64 UEFI (DHCP client arch 11), and for arm64 boot disks

    bool operator==(const BootNetwork &) const = default;
    std::string baseUrl() const;                    // http://serve_as:port
    // Everything is checked; the first problem is returned as a reason naming the key, with `prefix` before it ("netboot.").
    static bool read(const base::Json &o, const std::string &prefix, BootNetwork *out, std::string *why);
    base::Json toJson() const;                      // what read() takes
    static std::vector<std::string> keys();         // every key read() looks at
};

} // namespace updraft::boot_net
