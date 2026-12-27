#include "ProfileReader.h"

#include "updraft/fleet/BootProfile.h"
#include "updraft/fleet/FileRef.h"
#include "updraft/fleet/GuestTools.h"
#include "updraft/fleet/Netboot.h"

namespace updraft::fleet
{

bool ProfileReader::read(const base::Json& p, const std::string& at, bool typed, BootProfile* out, std::string* why)
{
    if (!p.isObject())
    {
        return refuse(why, at + "must be an object");
    }

    const auto kind = Netboot::kindFromName(p["kind"].asString());

    if (!kind)
    {
        return refuse(why, at + "kind must be ubuntu, debian, rhel, windows or proxmox");
    }

    out->kind = *kind;
    out->mac = p["mac"].asString();
    out->hostname = p["hostname"].asString();
    out->cmdline = p["cmdline"].asString();
    out->config = p["config"].asString();

    if (!keys(p, *out, at, why) || !readFiles(p, at, out, why) || !readDrivers(p, at, out, why) ||
        !readGuest(p, at, out, why))
    {
        return false;
    }

    if (typed)
    {
        Netboot::tidy(out);
    }

    return true;
}

bool ProfileReader::keys(const base::Json& p, const BootProfile& b, const std::string& at, std::string* why)
{
    for (const char* key : { "bcd", "boot_sdi", "boot_wim", "drivers", "tools" })
    {
        if (!b.windows() && p.contains(key))
        {
            return refuse(why, at + key + " is for windows only");
        }
    }

    for (const char* key : { "kernel", "initrd", "iso", "cmdline" })
    {
        if (b.windows() && p.contains(key))
        {
            return refuse(why, at + key + " is not used by windows (it boots bcd, boot_sdi and boot_wim)");
        }
    }

    if (!b.needsIso() && p.contains("iso"))
    {
        return refuse(why, at + "iso is for ubuntu and proxmox only");
    }

    return !p.contains("cmdline") || p["cmdline"].isString() || refuse(why, at + "cmdline must be text");
}

bool ProfileReader::readFiles(const base::Json& p, const std::string& at, BootProfile* out, std::string* why)
{
    for (const auto& slot : Netboot::files(out->kind))
    {
        FileRef& fileRef = out->*slot.file = file(p[slot.key]);
        if (p.contains(slot.key) && fileRef.empty())
        {
            return refuse(why, at + slot.key + " must name a file and its sha256");
        }
    }

    return true;
}

bool ProfileReader::readDrivers(const base::Json& p, const std::string& at, BootProfile* out, std::string* why)
{
    if (!p.contains("drivers"))
    {
        return true;
    }

    if (!p["drivers"].isArray())
    {
        return refuse(why, at + "drivers must list files");
    }

    for (const base::Json& d : p["drivers"].array())
    {
        out->drivers.push_back(file(d));
    }

    return true;
}

bool ProfileReader::readGuest(const base::Json& p, const std::string& at, BootProfile* out, std::string* why)
{
    const auto arch = Netboot::archFromName(p.contains("arch") ? p["arch"].asString() : "amd64");
    const auto hv = GuestTools::hypervisorFromName(p.contains("hypervisor") ? p["hypervisor"].asString() : "none");

    if (!arch)
    {
        return refuse(why, at + "arch must be amd64 or arm64");
    }

    if (!hv)
    {
        return refuse(why, at + "hypervisor must be none, vmware or qemu");
    }

    out->arch = *arch;
    out->hypervisor = *hv;

    if (p.contains("guest_tools") && !p["guest_tools"].isBool())
    {
        return refuse(why, at + "guest_tools must be true or false");
    }

    out->guestTools = p["guest_tools"].asBool(*hv != BootProfile::Hypervisor::None);
    return true;
}

} // namespace updraft::fleet
