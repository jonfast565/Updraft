// +--------------------------------------------------------------------------------------------------+
// | File:        ProxmoxConfig.h                                                                     |
// | Description: What Proxmox writes in a VM's description, and how: its disks, its network card,    |
// |              its hardware UUID.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/vm_hosts/Export.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::vm_hosts
{

// What Proxmox writes in a VM's description, and how: its disks, its network card, its hardware UUID.
class UPDRAFT_VM_HOSTS_EXPORT ProxmoxConfig
{
public:
    static constexpr int kLowestVmid = 100;
    static constexpr int kHighestVmid = 999999999;

    static std::optional<int> number(std::string_view s, int low, int high);
    static std::string textOf(const base::Json& v); // a number, or text, as text
    static bool isUuid(std::string_view s);
    static std::string uuidFrom(const std::string& smbios1); // lower case; "" when there is none
    // of "virtio=BC:24:11:00:00:01,bridge=vmbr0"; "" when there is none
    static std::string macFrom(const std::string& net);
    static std::string modelFrom(const std::string& net); // the card's kind; virtio when it is not one of Proxmox's
    static std::string netValue(const std::string& model, const std::string& mac, const std::string& network);
    static std::int64_t diskBytes(const base::Json& config); // its largest disk; -1 = not said
    static std::string storageOf(const base::Json& config);  // where its first disk is; "" = it has none

private:
    static bool isDisk(const std::string& key);          // scsi0, virtio1, ...
    static std::int64_t sizeOf(const std::string& disk); // of one line; -1 = it doesn't say
};

} // namespace updraft::vm_hosts
