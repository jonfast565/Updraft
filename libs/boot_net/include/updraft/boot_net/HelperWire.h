// +--------------------------------------------------------------------------------------------------+
// | File:        HelperWire.h                                                                        |
// | Description: What the agent and the boot helper say to each other (ipc::Protocol's lines).       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/boot_net/BootHost.h"
#include "updraft/boot_net/BootNetwork.h"
#include "updraft/boot_net/DhcpLease.h"
#include "updraft/boot_net/Export.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace updraft::boot_net
{

// What the agent and the boot helper say to each other (ipc::Protocol's lines). The agent names machines and nothing
// else: no path, no file, no network. Methods: network, serve {hosts}, stop. Events: lease, stopped.
class UPDRAFT_BOOT_NET_EXPORT HelperWire
{
public:
    static constexpr int kProtocol = 1;
    static constexpr std::size_t kMaxHosts = 64; // as many as a netboot command has profiles

    static base::Json hosts(const std::vector<BootHost>& hosts);
    // The whole list or none of it.
    static bool readHosts(const base::Json& params, std::vector<BootHost>* out, std::string* why);
    static base::Json network(const BootNetwork& n);
    static bool readNetwork(const base::Json& answer, BootNetwork* out, std::string* why);
    static base::Json lease(const DhcpLease& l);
    static std::optional<DhcpLease> readLease(const base::Json& params);

private:
    static bool refuse(std::string* why, const std::string& msg);
};

} // namespace updraft::boot_net
