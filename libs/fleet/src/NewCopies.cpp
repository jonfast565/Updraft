// A file of its own, so that the programs for old systems, which have no random source fit for this, are built without
// it.
#include "updraft/fleet/VmEntry.h"
#include "updraft/fleet/Vms.h"

#include "updraft/base/Crypto.h"

#include <set>

namespace updraft::fleet
{

// In the range Fusion takes, or QEMU's own.
std::string Vms::newMac(std::string_view hypervisor)
{
    const bool fusion = hypervisor == "fusion";
    std::string bytes = base::Crypto::randomBytes(3);

    if (bytes.size() != 3)
    {
        return {};
    }

    if (fusion)
    {
        bytes[0] = char(bytes[0] & 0x3f);
    }

    std::string out = fusion ? "00:50:56" : "52:54:00";

    for (const char c : bytes)
    {
        out += ':';
        out += "0123456789abcdef"[(static_cast<unsigned char>(c) >> 4) & 15];
        out += "0123456789abcdef"[static_cast<unsigned char>(c) & 15];
    }

    return out;
}

Vms Vms::copies(const std::string& original, const std::string& hypervisor, const std::vector<std::string>& names,
                const std::string& network, bool start)
{
    Vms out;

    std::set<std::string> macs;
    for (const std::string& name : names)
    {
        VmEntry e;
        e.name = name;
        e.hypervisor = hypervisor;
        e.copyOf = original;
        e.network = network;
        e.boot = "disk";
        e.start = start;

        do
        {
            e.mac = newMac(hypervisor);
        } while (!e.mac.empty() && !macs.insert(e.mac).second);

        out.vms.push_back(std::move(e));
    }

    return out;
}

} // namespace updraft::fleet
