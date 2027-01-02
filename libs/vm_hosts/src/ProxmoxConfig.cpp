#include "updraft/vm_hosts/ProxmoxConfig.h"

#include "updraft/base/Text.h"
#include "updraft/fleet/Vms.h"
#include "updraft/vm_hosts/ProxmoxApi.h"

#include <algorithm>
#include <charconv>

namespace updraft::vm_hosts
{

using base::Json;
using base::Text;

std::optional<int> ProxmoxConfig::number(std::string_view s, int low, int high)
{
    int n = 0;

    const auto [end, bad] = std::from_chars(s.data(), s.data() + s.size(), n);
    if (s.empty() || s.front() == '0' || bad != std::errc() || end != s.data() + s.size() || n < low || n > high)
    {
        return std::nullopt;
    }

    return n;
}

// Proxmox writes numbers as numbers or as text.
std::string ProxmoxConfig::textOf(const Json& v)
{
    if (v.isString())
    {
        return v.asString();
    }

    const auto number = v.integer();

    return number ? std::to_string(*number) : std::string();
}

bool ProxmoxConfig::isUuid(std::string_view s)
{
    if (s.size() != 36)
    {
        return false;
    }

    for (std::size_t i = 0; i < s.size(); ++i)
    {
        const bool dash = i == 8 || i == 13 || i == 18 || i == 23;
        if (dash ? s[i] != '-' : !((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f')))
        {
            return false;
        }
    }

    return true;
}

std::string ProxmoxConfig::uuidFrom(const std::string& smbios1)
{
    for (const std::string& part : Text::split(smbios1, ','))
    {
        if (part.starts_with("uuid="))
        {
            const std::string uuid = Text::lower(part.substr(5));

            return isUuid(uuid) ? uuid : std::string();
        }
    }

    return {};
}

std::string ProxmoxConfig::macFrom(const std::string& net)
{
    const std::string card = Text::split(net, ',').front();
    const std::size_t equals = card.find('=');
    const std::string mac = equals == std::string::npos ? std::string() : Text::lower(card.substr(equals + 1));

    return fleet::Vms::validMac("proxmox", mac) ? mac : std::string();
}

std::string ProxmoxConfig::modelFrom(const std::string& net)
{
    const std::string model = net.substr(0, net.find('='));
    for (const char* known : { "virtio", "e1000", "e1000e", "rtl8139", "vmxnet3" })
    {
        if (model == known)
        {
            return model;
        }
    }

    return "virtio";
}

std::string ProxmoxConfig::netValue(const std::string& model, const std::string& mac, const std::string& network)
{
    const std::size_t colon = network.find(':');

    return model + (mac.empty() ? "" : "=" + mac) + ",bridge=" + network.substr(0, colon) +
           (colon == std::string::npos ? "" : ",tag=" + network.substr(colon + 1));
}

// "local-lvm:vm-105-disk-1,iothread=1,size=20G"
std::int64_t ProxmoxConfig::diskBytes(const Json& config)
{
    std::int64_t most = -1;

    for (const auto& [key, value] : config.object())
    {
        if (isDisk(key))
        {
            most = std::max(most, sizeOf(value.asString()));
        }
    }

    return most;
}

bool ProxmoxConfig::isDisk(const std::string& key)
{
    const std::string kind = key.substr(0, key.find_first_of("0123456789"));

    return kind != key && (kind == "scsi" || kind == "sata" || kind == "virtio" || kind == "ide");
}

// A CD is in the list of disks, too.
std::string ProxmoxConfig::storageOf(const Json& config)
{
    for (const auto& [key, value] : config.object())
    {
        const std::string disk = value.asString();
        const std::string storage = disk.substr(0, disk.find(':'));
        if (isDisk(key) && !Text::contains(disk, "media=cdrom") && storage != disk && ProxmoxApi::validId(storage))
        {
            return storage;
        }
    }

    return {};
}

std::int64_t ProxmoxConfig::sizeOf(const std::string& disk)
{
    std::int64_t most = -1;

    for (const std::string& part : Text::split(disk, ','))
    {
        if (!part.starts_with("size=") || part.size() < 7)
        {
            continue;
        }

        const auto amount = number(std::string_view(part).substr(5, part.size() - 6), 1, kHighestVmid);
        const std::size_t unit = std::string_view("KMGT").find(part.back());
        if (amount && unit != std::string_view::npos && (unit < 3 || *amount < 1024))
        {
            most = std::max(most, std::int64_t(*amount) << (10 * (unit + 1)));
        }
    }

    return most;
}

} // namespace updraft::vm_hosts
