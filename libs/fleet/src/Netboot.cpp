#include "updraft/fleet/Netboot.h"

#include "ArchName.h"
#include "NetbootKindName.h"
#include "ProfileCheck.h"
#include "ProfileReader.h"
#include "updraft/base/NetNames.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/BootProfile.h"
#include "updraft/fleet/Fetch.h"
#include "updraft/fleet/FileRef.h"
#include "updraft/fleet/GuestTools.h"

#include <algorithm>

namespace updraft::fleet
{

using base::Json;

namespace
{

const NetbootKindName kKinds[] =
{
    {
        BootProfile::Kind::Ubuntu,
        "ubuntu"
    },
    {
        BootProfile::Kind::Debian,
        "debian"
    },
    {
        BootProfile::Kind::Rhel,
        "rhel"
    },
    {
        BootProfile::Kind::Windows,
        "windows"
    },
    {
        BootProfile::Kind::Proxmox,
        "proxmox"
    }
};

const ArchName kArchs[] =
{
    {
        BootProfile::Arch::Amd64,
        "amd64"
    },
    {
        BootProfile::Arch::Arm64,
        "arm64"
    }
};

}

Json Netboot::fileJson(const FileRef& f)
{
    Json json;

    return json.set("name", f.name).set("sha256", f.sha256);
}

void Netboot::windowsJson(const BootProfile& p, Json* o)
{
    o->set("bcd", fileJson(p.bcd)).set("boot_sdi", fileJson(p.bootSdi)).set("boot_wim", fileJson(p.bootWim));

    if (!p.drivers.empty())
    {
        Json list = Json::Array{};

        for (const FileRef& f : p.drivers)
        {
            list.push(fileJson(f));
        }

        o->set("drivers", std::move(list));
    }

    if (!p.tools.empty())
    {
        o->set("tools", fileJson(p.tools));
    }
}

std::vector<Netboot::FileSlot> Netboot::files(BootProfile::Kind k)
{
    using B = BootProfile;
    std::vector<FileSlot> out;

    if (k == B::Kind::Windows)
    {
        out =
        {
            {
                "bcd",
                &B::bcd,
                true
            },
            {
                "boot_sdi",
                &B::bootSdi,
                true
            },
            {
                "boot_wim",
                &B::bootWim,
                true
            },
            {
                "tools",
                &B::tools,
                false
            }
        };
    }
    else
    {
        out =
        {
            {
                "kernel",
                &B::kernel,
                true
            },
            {
                "initrd",
                &B::initrd,
                true
            }
        };
    }

    if (k == B::Kind::Ubuntu || k == B::Kind::Proxmox)
    {
        out.push_back({ "iso", &B::iso, true });
    }

    out.push_back({ "agent", &B::agent, false });
    return out;
}

std::vector<BootProfile::Kind> Netboot::kinds()
{
    std::vector<BootProfile::Kind> out;

    for (const auto& e : kKinds)
    {
        out.push_back(e.k);
    }

    return out;
}

std::vector<BootProfile::Arch> Netboot::archs()
{
    std::vector<BootProfile::Arch> out;

    for (const auto& e : kArchs)
    {
        out.push_back(e.a);
    }

    return out;
}

std::string Netboot::kindName(BootProfile::Kind k)
{
    for (const auto& e : kKinds)
    {
        if (e.k == k)
        {
            return e.name;
        }
    }

    return {};
}

std::optional<BootProfile::Kind> Netboot::kindFromName(std::string_view name)
{
    for (const auto& e : kKinds)
    {
        if (name == e.name)
        {
            return e.k;
        }
    }

    return std::nullopt;
}

std::string Netboot::archName(BootProfile::Arch a)
{
    for (const auto& e : kArchs)
    {
        if (e.a == a)
        {
            return e.name;
        }
    }

    return {};
}

std::optional<BootProfile::Arch> Netboot::archFromName(std::string_view name)
{
    for (const auto& e : kArchs)
    {
        if (name == e.name)
        {
            return e.a;
        }
    }

    return std::nullopt;
}

bool Netboot::agentPackage(std::string_view name, BootProfile::Kind kind)
{
    if (!Fetch::validName(name))
    {
        return false;
    }

    if (kind == BootProfile::Kind::Windows)
    {
        return name.ends_with(".zip") || name.ends_with(".msi");
    }

    return name.ends_with(".deb") || (kind != BootProfile::Kind::Proxmox && name.ends_with(".rpm"));
}

bool Netboot::driverFile(std::string_view name)
{
    const std::string lower = base::Text::lower(std::string(name));
    for (const char* ext : { ".inf", ".sys", ".cat", ".dll", ".exe" })
    {
        if (lower.ends_with(ext))
        {
            return Fetch::validName(name);
        }
    }

    return false;
}

bool Netboot::validMac(std::string_view mac)
{
    return base::NetNames::mac(mac);
}

bool Netboot::validHostname(std::string_view name)
{
    return base::NetNames::host(name);
}

bool Netboot::validCmdline(std::string_view cmdline)
{
    constexpr std::string_view banned = "\"'`\\$;|&#";

    const auto ok = [&](char c)
    {
        return c >= 0x20 && c <= 0x7e && banned.find(c) == std::string_view::npos;
    };

    return cmdline.size() <= kMaxCmdline && std::all_of(cmdline.begin(), cmdline.end(), ok);
}

Json Netboot::toJson(const Netboot& n)
{
    Json list = Json::Array{};

    for (const BootProfile& p : n.profiles)
    {
        Json json;

        json.set("mac", p.mac).set("hostname", p.hostname).set("kind", kindName(p.kind));

        if (p.windows())
        {
            windowsJson(p, &json);
        }
        else
        {
            json.set("kernel", fileJson(p.kernel)).set("initrd", fileJson(p.initrd));
        }

        json.set("config", p.config);

        if (!p.iso.empty())
        {
            json.set("iso", fileJson(p.iso));
        }

        if (!p.cmdline.empty())
        {
            json.set("cmdline", p.cmdline);
        }

        if (p.arch != BootProfile::Arch::Amd64)
        {
            json.set("arch", archName(p.arch));
        }

        if (p.hypervisor != BootProfile::Hypervisor::None)
        {
            json.set("hypervisor", GuestTools::hypervisorName(p.hypervisor));
        }

        if (p.guestTools != (p.hypervisor != BootProfile::Hypervisor::None))
        {
            json.set("guest_tools", p.guestTools);
        }

        if (!p.agent.empty())
        {
            json.set("agent", fileJson(p.agent));
        }

        list.push(std::move(json));
    }

    return list;
}

void Netboot::tidy(BootProfile* p)
{
    std::replace(p->mac.begin(), p->mac.end(), '-', ':');
    p->mac = base::Text::lower(p->mac);
    p->hostname = base::Text::lower(p->hostname);

    for (FileRef BootProfile::* f :
         {
             &BootProfile::kernel, &BootProfile::initrd, &BootProfile::iso, &BootProfile::agent, &BootProfile::bcd,
             &BootProfile::bootSdi, &BootProfile::bootWim, &BootProfile::tools
         })
    {
        (p->*f).sha256 = base::Text::lower((p->*f).sha256);
    }

    for (FileRef& d : p->drivers)
    {
        d.sha256 = base::Text::lower(d.sha256);
    }
}

BootProfile Netboot::onlyUsed(const BootProfile& p)
{
    BootProfile out;
    out.mac = p.mac;
    out.hostname = p.hostname;
    out.kind = p.kind;
    out.arch = p.arch;
    out.hypervisor = p.hypervisor;
    out.guestTools = p.guestTools;
    out.config = p.config;

    for (const FileSlot& slot : files(p.kind))
    {
        out.*slot.file = p.*slot.file;
    }

    if (p.windows())
    {
        out.drivers = p.drivers;
    }
    else
    {
        out.cmdline = p.cmdline;
    }

    return out;
}

FieldProblems Netboot::check(const BootProfile& p)
{
    return ProfileCheck(p).run();
}

FieldProblems Netboot::check(const Netboot& n, std::size_t index)
{
    const BootProfile& profile = n.profiles[index];
    FieldProblems out = check(profile);

    const auto twice = [&](std::string BootProfile::* field)
    {
        const auto matches = [&](const BootProfile& o)
        {
            return o.*field == profile.*field;
        };

        return !(profile.*field).empty() && std::count_if(n.profiles.begin(), n.profiles.end(), matches) > 1;
    };

    if (twice(&BootProfile::mac))
    {
        out.push_back({ "mac", "is given twice" });
    }

    if (twice(&BootProfile::hostname))
    {
        out.push_back({ "hostname", "is given twice" });
    }

    std::size_t bytes = 0;

    for (const BootProfile& o : n.profiles)
    {
        bytes += o.config.size();
    }

    if (bytes > kMaxConfigBytes)
    {
        out.push_back({ "config", "is too long: all answer files together must be at most 32 KiB" });
    }

    return out;
}

bool Netboot::read(const Json& profiles, Netboot* out, std::string* why, bool typed)
{
    if (!profiles.isArray() || profiles.size() > kMaxProfiles)
    {
        return ProfileReader::refuse(why, "netboot must list at most 64 profiles");
    }

    const auto at = [](std::size_t i)
    {
        return "profile " + std::to_string(i + 1) + ": ";
    };

    Netboot netboot;

    for (const Json& p : profiles.array())
    {
        BootProfile profile;

        if (!ProfileReader::read(p, at(netboot.profiles.size()), typed, &profile, why))
        {
            return false;
        }

        netboot.profiles.push_back(std::move(profile));
    }

    for (std::size_t i = 0; i < netboot.profiles.size(); ++i)
    {
        if (const FieldProblems wrong = check(netboot, i); !wrong.empty())
        {
            return ProfileReader::refuse(why, at(i) + wrong[0].field.substr(0, wrong[0].field.find('.')) + " " +
                                                  wrong[0].text);
        }
    }

    *out = std::move(netboot);

    return true;
}

} // namespace updraft::fleet
