#include "updraft/fleet/Netboot.h"
#include "updraft/fleet/Command.h"

#include "updraft/base/NetNames.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <set>

namespace updraft::fleet
{

using base::Json;

namespace
{

struct KindName
{
    BootProfile::Kind k;
    const char* name;
};

const KindName kKinds[] =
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

struct ArchName
{
    BootProfile::Arch a;
    const char* name;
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

struct HypervisorName
{
    BootProfile::Hypervisor h;
    const char* name;
    std::vector<std::string> tools;
};

const HypervisorName kHypervisors[] =
{
    {
        BootProfile::Hypervisor::None,
        "none",
        {}
    },
    {
        BootProfile::Hypervisor::Vmware,
        "vmware",
        { "open-vm-tools" }
    },
    {
        BootProfile::Hypervisor::Qemu,
        "qemu",
        { "qemu-guest-agent", "spice-vdagent" }
    }
};

bool refuse(std::string* why, const std::string& msg)
{
    if (why)
    {
        *why = msg;
    }

    return false;
}

bool lowerHex(std::string_view s, std::size_t n)
{
    return s.size() == n && std::all_of(s.begin(), s.end(),
                                        [](char c)
                                        {
                                            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
                                        });
}

// Reads one profile as it is written: which keys belong to its kind, and what kind of value each has. What a value may be
// is Netboot::check's to say, so a form and the parser agree.
class ProfileReader
{
public:
    static bool read(const Json& p, const std::string& at, bool typed, BootProfile* out, std::string* why)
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

private:
    static bool keys(const Json& p, const BootProfile& b, const std::string& at, std::string* why)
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

    static FileRef file(const Json& f) { return { f["name"].asString(), f["sha256"].asString() }; }

    static bool readFiles(const Json& p, const std::string& at, BootProfile* out, std::string* why)
    {
        for (const auto& slot : Netboot::files(out->kind))
        {
            FileRef& f = out->*slot.file = file(p[slot.key]);
            if (p.contains(slot.key) && f.empty())
            {
                return refuse(why, at + slot.key + " must name a file and its sha256");
            }
        }

        return true;
    }

    static bool readDrivers(const Json& p, const std::string& at, BootProfile* out, std::string* why)
    {
        if (!p.contains("drivers"))
        {
            return true;
        }

        if (!p["drivers"].isArray())
        {
            return refuse(why, at + "drivers must list files");
        }

        for (const Json& d : p["drivers"].array())
        {
            out->drivers.push_back(file(d));
        }

        return true;
    }

    // The machine's architecture and hypervisor, and whether it gets that one's guest tools.
    static bool readGuest(const Json& p, const std::string& at, BootProfile* out, std::string* why)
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
};

// The rules for one profile, field by field.
class ProfileCheck
{
public:
    explicit ProfileCheck(const BootProfile& p)
        : m_p(p)
    {}

    FieldProblems run()
    {
        need(Netboot::validMac(m_p.mac), "mac", "must be lower-case aa:bb:cc:dd:ee:ff");

        if (Netboot::validMac(m_p.mac))
        {
            need(unicast(m_p.mac), "mac", "must be a network card's own (unicast) address");
        }

        need(Netboot::validHostname(m_p.hostname), "hostname",
             "must be one lower-case DNS label: letters, digits and -");

        for (const auto& slot : Netboot::files(m_p.kind))
        {
            file(slot);
        }

        if (m_p.windows())
        {
            drivers();
        }
        else
        {
            need(Netboot::validCmdline(m_p.cmdline), "cmdline",
                 "must be plain printable text without quotes, $, ;, |, &, # or backslashes, 512 characters at most");
        }

        const bool text =
            m_p.config.find('\0') == std::string::npos && base::Text::sanitizeUtf8(m_p.config) == m_p.config;
        need(!m_p.config.empty() && text, "config", "must be the installer's answer file, as UTF-8 text");
        return std::move(m_out);
    }

private:
    void need(bool ok, const std::string& field, const std::string& text)
    {
        if (!ok)
        {
            m_out.push_back({ field, text });
        }
    }

    static bool unicast(const std::string& mac)
    {
        return std::string_view("02468ace").find(mac[1]) != std::string_view::npos && mac != "00:00:00:00:00:00";
    }

    void sha(const std::string& key, const FileRef& f)
    {
        need(lowerHex(f.sha256, 64), key + ".sha256", "needs its sha256: 64 digits, 0-9 and a-f");
    }

    void file(const Netboot::FileSlot& slot)
    {
        const FileRef& f = m_p.*slot.file;
        const std::string key = slot.key;

        if (f.empty() && !slot.needed)
        {
            return;
        }

        if (key == "agent")
        {
            need(Netboot::agentPackage(f.name, m_p.kind), "agent.name", agentText());
        }
        else if (key == "tools")
        {
            need(Fetch::validName(f.name) && f.name.ends_with(".zip"), "tools.name", "must name a .zip of guest tools");
        }
        else
        {
            need(
                Fetch::validName(f.name), key + ".name",
                f.name.empty()
                    ? "must name a file: " + needs()
                    : "must be a bare file name: letters, digits, \".\", \"_\", \"+\" or \"-\", not starting with a dot");
        }

        sha(key, f);
    }

    std::string needs() const
    {
        if (m_p.windows())
        {
            return "windows needs bcd, boot_sdi and boot_wim";
        }

        const std::string kind = Netboot::kindName(m_p.kind);
        return kind + (m_p.needsIso() ? " needs the iso, its kernel and initrd" : " needs a kernel and initrd");
    }

    std::string agentText() const
    {
        if (m_p.windows())
        {
            return "must name the agent's .zip or .msi";
        }

        return m_p.proxmox() ? "must name the agent's .deb" : "must name the agent's .deb or .rpm";
    }

    // WinPE gets every driver file under its own name in one folder, so a name appears once.
    void drivers()
    {
        need(m_p.drivers.size() <= Netboot::kMaxDrivers, "drivers", "must list at most 64 files");

        std::set<std::string> names;
        for (std::size_t i = 0; i < m_p.drivers.size(); ++i)
        {
            const FileRef& f = m_p.drivers[i];
            const std::string key = "drivers." + std::to_string(i);
            need(Netboot::driverFile(f.name), key + ".name", "must list driver files: .inf, .sys, .cat, .dll or .exe");
            need(names.insert(base::Text::lower(f.name)).second, key + ".name", "must list no file twice");
            sha(key, f);
        }
    }

    const BootProfile& m_p;
    FieldProblems m_out;
};

Json fileJson(const FileRef& f)
{
    Json o;
    return o.set("name", f.name).set("sha256", f.sha256);
}

void windowsJson(const BootProfile& p, Json* o)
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

} // namespace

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

std::vector<std::string> GuestTools::packages(BootProfile::Hypervisor h)
{
    for (const auto& e : kHypervisors)
    {
        if (e.h == h)
        {
            return e.tools;
        }
    }

    return {};
}

std::vector<BootProfile::Hypervisor> GuestTools::hypervisors()
{
    std::vector<BootProfile::Hypervisor> out;

    for (const auto& e : kHypervisors)
    {
        out.push_back(e.h);
    }

    return out;
}

std::string GuestTools::hypervisorName(BootProfile::Hypervisor h)
{
    for (const auto& e : kHypervisors)
    {
        if (e.h == h)
        {
            return e.name;
        }
    }

    return {};
}

std::optional<BootProfile::Hypervisor> GuestTools::hypervisorFromName(std::string_view name)
{
    for (const auto& e : kHypervisors)
    {
        if (name == e.name)
        {
            return e.h;
        }
    }

    return std::nullopt;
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
        Json o;
        o.set("mac", p.mac).set("hostname", p.hostname).set("kind", kindName(p.kind));

        if (p.windows())
        {
            windowsJson(p, &o);
        }
        else
        {
            o.set("kernel", fileJson(p.kernel)).set("initrd", fileJson(p.initrd));
        }

        o.set("config", p.config);

        if (!p.iso.empty())
        {
            o.set("iso", fileJson(p.iso));
        }

        if (!p.cmdline.empty())
        {
            o.set("cmdline", p.cmdline);
        }

        if (p.arch != BootProfile::Arch::Amd64)
        {
            o.set("arch", archName(p.arch));
        }

        if (p.hypervisor != BootProfile::Hypervisor::None)
        {
            o.set("hypervisor", GuestTools::hypervisorName(p.hypervisor));
        }

        if (p.guestTools != (p.hypervisor != BootProfile::Hypervisor::None))
        {
            o.set("guest_tools", p.guestTools);
        }

        if (!p.agent.empty())
        {
            o.set("agent", fileJson(p.agent));
        }

        list.push(std::move(o));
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
    const BootProfile& p = n.profiles[index];
    FieldProblems out = check(p);
    const auto twice = [&](std::string BootProfile::* field)
    {
        return !(p.*field).empty() && std::count_if(n.profiles.begin(), n.profiles.end(),
                                                    [&](const BootProfile& o)
                                                    {
                                                        return o.*field == p.*field;
                                                    }) > 1;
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
        return refuse(why, "netboot must list at most 64 profiles");
    }

    const auto at = [](std::size_t i)
    {
        return "profile " + std::to_string(i + 1) + ": ";
    };

    Netboot n;

    for (const Json& p : profiles.array())
    {
        BootProfile b;

        if (!ProfileReader::read(p, at(n.profiles.size()), typed, &b, why))
        {
            return false;
        }

        n.profiles.push_back(std::move(b));
    }

    for (std::size_t i = 0; i < n.profiles.size(); ++i)
    {
        if (const FieldProblems wrong = check(n, i); !wrong.empty())
        {
            return refuse(why, at(i) + wrong[0].field.substr(0, wrong[0].field.find('.')) + " " + wrong[0].text);
        }
    }

    *out = std::move(n);
    return true;
}

namespace
{

struct Filled
{
    const char *name, *about;
    std::optional<BootProfile::Kind> only;
};

const Filled kFilled[] =
{
    {
        "hostname",
        "the machine's host name",
        {}
    },
    {
        "mac",
        "its MAC address",
        {}
    },
    {
        "server",
        "the boot server's address",
        {}
    },
    {
        "done_url",
        "called last: the machine is done",
        {}
    },
    {
        "guest_tools",
        "installs the hypervisor's guest tools",
        {}
    },
    {
        "agent_install",
        "installs the Updraft agent",
        {}
    },
    {
        "first_boot_url",
        "what it runs at its first start",
        BootProfile::Kind::Proxmox
    },
    {
        "disk",
        "the largest disk",
        BootProfile::Kind::Windows
    }
};

} // namespace

std::vector<BootPlaceholders::Placeholder> BootPlaceholders::of(BootProfile::Kind kind)
{
    std::vector<Placeholder> out;

    for (const Filled& f : kFilled)
    {
        if (!f.only || *f.only == kind)
        {
            out.push_back({ f.name, f.about });
        }
    }

    return out;
}

std::vector<std::string> BootPlaceholders::unknown(BootProfile::Kind kind, std::string_view config)
{
    const auto known = of(kind);
    std::vector<std::string> out;

    for (std::size_t at = config.find("{{"); at != std::string_view::npos; at = config.find("{{", at + 2))
    {
        const std::size_t end = config.find("}}", at + 2);

        if (end == std::string_view::npos)
        {
            break;
        }

        const std::string name(config.substr(at + 2, end - at - 2));

        if (name.empty() || name.size() > 64 || name.find_first_of("{}\r\n") != std::string::npos)
        {
            continue;
        }

        const bool fills = std::any_of(known.begin(), known.end(),
                                       [&](const Placeholder& p)
                                       {
                                           return p.name == name;
                                       });
        if (!fills && std::find(out.begin(), out.end(), name) == out.end())
        {
            out.push_back(name);
        }
    }

    return out;
}

bool BootPlaceholders::callsBack(BootProfile::Kind kind, std::string_view config)
{
    return config.find("{{done_url}}") != std::string_view::npos ||
           (kind == BootProfile::Kind::Proxmox && config.find("{{first_boot_url}}") != std::string_view::npos);
}

} // namespace updraft::fleet

namespace updraft::fleet
{

namespace
{

const char* kDebianConfig = R"(# Debian preseed: https://www.debian.org/releases/stable/example-preseed.txt
d-i debian-installer/locale string en_US.UTF-8
d-i keyboard-configuration/xkb-keymap select us
d-i netcfg/choose_interface select auto
d-i netcfg/get_hostname string {{hostname}}
d-i netcfg/get_domain string lab
d-i mirror/country string manual
d-i mirror/http/hostname string deb.debian.org
d-i mirror/http/directory string /debian
d-i mirror/http/proxy string
d-i passwd/root-login boolean false
d-i passwd/user-fullname string Lab
d-i passwd/username string lab
# replace with: mkpasswd -m sha-512
d-i passwd/user-password-crypted password !
d-i clock-setup/utc boolean true
d-i time/zone string UTC
# the largest disk, not a small boot disk next to it (a VM's iPXE disk) or install media
d-i partman/early_command string m=0; for d in $(list-devices disk); do s=$(cat /sys/block/${d#/dev/}/size); if [ "$s" -gt "$m" ]; then m=$s; t=$d; fi; done; debconf-set partman-auto/disk "$t"
d-i partman-auto/method string regular
d-i partman-auto/choose_recipe select atomic
d-i partman-partitioning/confirm_write_new_label boolean true
d-i partman/choose_partition select finish
d-i partman/confirm boolean true
d-i partman/confirm_nooverwrite boolean true
tasksel tasksel/first multiselect standard, ssh-server
# {{guest_tools}}: the hypervisor's guest tools (open-vm-tools, qemu-guest-agent), or nothing
d-i pkgsel/include string curl {{guest_tools}}
d-i grub-installer/only_debian boolean true
d-i grub-installer/bootdev string default
# {{agent_install}} installs the Updraft agent and its config when the profile names one; then, last, tell the boot
# server this machine is done, so its next boot is from disk
d-i preseed/late_command string in-target sh -c '{{agent_install}}'; wget -q -O /dev/null {{done_url}}
d-i finish-install/reboot_in_progress note
)";

const char* kUbuntuConfig = R"(#cloud-config
# Ubuntu autoinstall: https://canonical-subiquity.readthedocs-hosted.com/en/latest/reference/autoinstall-reference.html
autoinstall:
  version: 1
  identity:
    hostname: {{hostname}}
    username: lab
    # replace with: mkpasswd -m sha-512
    password: "!"
  ssh:
    install-server: true
    allow-pw: false
    authorized-keys: []
  storage:
    layout:
      name: lvm
  packages:
    - curl
  late-commands:
    # the hypervisor's guest tools ({{guest_tools}} may be empty) and the Updraft agent, when the profile names them
    - curtin in-target -- sh -c 'apt-get install -y {{guest_tools}}'
    - curtin in-target -- sh -c '{{agent_install}}'
    # last: tell the boot server this machine is done, so its next boot is from disk
    - curl -fsS {{done_url}} || wget -q -O /dev/null {{done_url}}
)";

const char* kRhelConfig = R"(# Kickstart (Rocky, Alma, Fedora, RHEL): https://pykickstart.readthedocs.io/
text
url --url=https://dl.rockylinux.org/pub/rocky/9/BaseOS/x86_64/os/
lang en_US.UTF-8
keyboard us
timezone UTC --utc
network --bootproto=dhcp --hostname={{hostname}}
rootpw --lock
user --name=lab --groups=wheel --lock
# sshkey --username=lab "ssh-ed25519 AAAA... you@example"
zerombr
# the largest disk only, not a small boot disk next to it (a VM's iPXE disk) or install media
%include /tmp/updraft-disk.ks
autopart
bootloader
reboot
%pre
d=$(lsblk -dbno NAME,SIZE,TYPE | awk '$3 == "disk" {print $2, $1}' | sort -n | tail -n 1 | cut -d " " -f 2)
printf 'ignoredisk --only-use=%s\nclearpart --all --initlabel --drives=%s\n' "$d" "$d" > /tmp/updraft-disk.ks
%end
%packages
@^minimal-environment
curl
%end
# the hypervisor's guest tools ({{guest_tools}} may be empty) and the Updraft agent, when the profile names them
%post
dnf -y install {{guest_tools}} || true
sh -c '{{agent_install}}'
%end
# last: tell the boot server this machine is done, so its next boot is from disk
%post --nochroot
curl -fsS {{done_url}}
%end
)";

// Windows Setup's answer file. {{disk}} is filled in by WinPE (the largest disk); the drivers WinPE loaded are in
// X:\updraft\drivers. FirstLogonCommands run as lab, once, after Setup: guest tools, the agent, then done.
const char* kWindowsConfig = R"(<?xml version="1.0" encoding="utf-8"?>
<!-- Windows Setup answer file: https://learn.microsoft.com/windows-hardware/customize/desktop/unattend/ -->
<unattend xmlns="urn:schemas-microsoft-com:unattend" xmlns:wcm="http://schemas.microsoft.com/WMIConfig/2002/State">
  <settings pass="windowsPE">
    <component name="Microsoft-Windows-International-Core-WinPE" processorArchitecture="arm64" publicKeyToken="31bf3856ad364e35" language="neutral" versionScope="nonSxS">
      <SetupUILanguage><UILanguage>en-US</UILanguage></SetupUILanguage>
      <InputLocale>en-US</InputLocale><SystemLocale>en-US</SystemLocale><UILanguage>en-US</UILanguage><UserLocale>en-US</UserLocale>
    </component>
    <component name="Microsoft-Windows-Setup" processorArchitecture="arm64" publicKeyToken="31bf3856ad364e35" language="neutral" versionScope="nonSxS">
      <DiskConfiguration>
        <Disk wcm:action="add">
          <DiskID>{{disk}}</DiskID>
          <WillWipeDisk>true</WillWipeDisk>
          <CreatePartitions>
            <CreatePartition wcm:action="add"><Order>1</Order><Type>EFI</Type><Size>300</Size></CreatePartition>
            <CreatePartition wcm:action="add"><Order>2</Order><Type>MSR</Type><Size>16</Size></CreatePartition>
            <CreatePartition wcm:action="add"><Order>3</Order><Type>Primary</Type><Extend>true</Extend></CreatePartition>
          </CreatePartitions>
          <ModifyPartitions>
            <ModifyPartition wcm:action="add"><Order>1</Order><PartitionID>1</PartitionID><Format>FAT32</Format><Label>System</Label></ModifyPartition>
            <ModifyPartition wcm:action="add"><Order>2</Order><PartitionID>2</PartitionID></ModifyPartition>
            <ModifyPartition wcm:action="add"><Order>3</Order><PartitionID>3</PartitionID><Format>NTFS</Format><Label>Windows</Label><Letter>C</Letter></ModifyPartition>
          </ModifyPartitions>
        </Disk>
      </DiskConfiguration>
      <ImageInstall>
        <OSImage>
          <InstallFrom><MetaData wcm:action="add"><Key>/IMAGE/NAME</Key><Value>Windows 11 Pro</Value></MetaData></InstallFrom>
          <InstallTo><DiskID>{{disk}}</DiskID><PartitionID>3</PartitionID></InstallTo>
        </OSImage>
      </ImageInstall>
      <UserData>
        <AcceptEula>true</AcceptEula>
        <!-- Microsoft's generic key for Pro: it installs, it does not activate -->
        <ProductKey><Key>VK7JG-NPHTM-C97JM-9MPGT-3V66T</Key><WillShowUI>OnError</WillShowUI></ProductKey>
      </UserData>
    </component>
  </settings>
  <settings pass="offlineServicing">
    <component name="Microsoft-Windows-PnpCustomizationsNonWinPE" processorArchitecture="arm64" publicKeyToken="31bf3856ad364e35" language="neutral" versionScope="nonSxS">
      <DriverPaths><PathAndCredentials wcm:action="add" wcm:keyValue="1"><Path>X:\updraft\drivers</Path></PathAndCredentials></DriverPaths>
    </component>
  </settings>
  <settings pass="specialize">
    <component name="Microsoft-Windows-Shell-Setup" processorArchitecture="arm64" publicKeyToken="31bf3856ad364e35" language="neutral" versionScope="nonSxS">
      <ComputerName>{{hostname}}</ComputerName>
      <TimeZone>UTC</TimeZone>
    </component>
  </settings>
  <settings pass="oobeSystem">
    <component name="Microsoft-Windows-International-Core" processorArchitecture="arm64" publicKeyToken="31bf3856ad364e35" language="neutral" versionScope="nonSxS">
      <InputLocale>en-US</InputLocale><SystemLocale>en-US</SystemLocale><UILanguage>en-US</UILanguage><UserLocale>en-US</UserLocale>
    </component>
    <component name="Microsoft-Windows-Shell-Setup" processorArchitecture="arm64" publicKeyToken="31bf3856ad364e35" language="neutral" versionScope="nonSxS">
      <OOBE>
        <HideEULAPage>true</HideEULAPage><HideOEMRegistrationScreen>true</HideOEMRegistrationScreen>
        <HideOnlineAccountScreens>true</HideOnlineAccountScreens><HideWirelessSetupInOOBE>true</HideWirelessSetupInOOBE>
        <ProtectYourPC>3</ProtectYourPC>
      </OOBE>
      <!-- replace REPLACE-ME (both places) with the lab account's password -->
      <UserAccounts><LocalAccounts><LocalAccount wcm:action="add">
        <Name>lab</Name><Group>Administrators</Group>
        <Password><Value>REPLACE-ME</Value><PlainText>true</PlainText></Password>
      </LocalAccount></LocalAccounts></UserAccounts>
      <AutoLogon><Enabled>true</Enabled><LogonCount>1</LogonCount><Username>lab</Username>
        <Password><Value>REPLACE-ME</Value><PlainText>true</PlainText></Password></AutoLogon>
      <FirstLogonCommands>
        <!-- the hypervisor's guest tools and the Updraft agent, when the profile names them; then, last, tell the
             boot server this machine is done -->
        <SynchronousCommand wcm:action="add"><Order>1</Order><CommandLine>cmd /c {{guest_tools}}</CommandLine></SynchronousCommand>
        <SynchronousCommand wcm:action="add"><Order>2</Order><CommandLine>cmd /c {{agent_install}}</CommandLine></SynchronousCommand>
        <SynchronousCommand wcm:action="add"><Order>3</Order><CommandLine>cmd /c curl.exe -fsS -X POST {{done_url}}</CommandLine></SynchronousCommand>
      </FirstLogonCommands>
    </component>
  </settings>
</unattend>
)";

const char* kProxmoxConfig = R"(# Proxmox VE answer file: https://pve.proxmox.com/wiki/Automated_Installation
# THE DISK NAMED BELOW IS ERASED.
[global]
keyboard = "en-us"
country = "us"
fqdn = "{{hostname}}.lab"
mailto = "root@{{hostname}}.lab"
timezone = "UTC"
# replace with: mkpasswd -m sha-512
root-password-hashed = "!"
# root-ssh-keys = ["ssh-ed25519 AAAA... you"]

[network]
source = "from-dhcp"

[disk-setup]
filesystem = "ext4"
disk-list = ["sda"]

# At the first start: installs the Updraft agent when the profile names one, lets it make VMs, then tells the boot
# server this machine is done
[first-boot]
source = "from-url"
ordering = "fully-up"
url = "{{first_boot_url}}"
)";

struct ExampleKind
{
    const char *kind, *configName, *config, *kernel, *initrd, *iso, *cmdline;
};

const ExampleKind kExamples[] =
{
    {
        "debian",
        "lab01.preseed",
        kDebianConfig,
        "debian-13-linux",
        "debian-13-initrd.gz",
        nullptr,
        ""
    },
    {
        "ubuntu",
        "lab01.user-data",
        kUbuntuConfig,
        "ubuntu-24.04-vmlinuz",
        "ubuntu-24.04-initrd",
        "ubuntu-24.04.1-live-server-amd64.iso",
        ""
    },
    {
        "rhel",
        "lab01.ks",
        kRhelConfig,
        "rocky-9-vmlinuz",
        "rocky-9-initrd.img",
        nullptr,
        "inst.repo=https://dl.rockylinux.org/pub/rocky/9/BaseOS/x86_64/os/"
    },
    {
        "proxmox",
        "lab01.toml",
        kProxmoxConfig,
        "proxmox-9-amd64-vmlinuz",
        "proxmox-9-amd64-initrd.img",
        "proxmox-9-amd64-pxe.iso",
        ""
    },
};

class ExampleNames
{
public:
    static std::string forArch(const std::string& text, bool arm, bool fileName);
    static Json windowsProfile(bool arm, BootProfile::Hypervisor hv);
};

} // namespace

// arm64 starters name arm64 files and mirrors: "debian-13-linux" becomes "debian-13-arm64-linux", x86_64 aarch64.
std::string ExampleNames::forArch(const std::string& text, bool arm, bool fileName)
{
    if (!arm)
    {
        return text;
    }

    if (!fileName)
    {
        return base::Text::replaceAll(text, "x86_64", "aarch64");
    }

    if (text.find("amd64") != std::string::npos)
    {
        return base::Text::replaceAll(text, "amd64", "arm64");
    }

    const std::size_t dash = text.find_last_of('-');
    return dash == std::string::npos ? text + "-arm64" : text.substr(0, dash) + "-arm64" + text.substr(dash);
}

// WinPE's files from the ISO, the network driver for the hypervisor's card (virtio-win's NetKVM, VMware's vmxnet3) and
// a .zip of its guest tools.
Json ExampleNames::windowsProfile(bool arm, BootProfile::Hypervisor hv)
{
    const std::string fill(64, '0');
    const auto file = [&](const std::string& name)
    {
        return Json().set("name", forArch(name, arm, true)).set("sha256", fill);
    };

    Json p;
    p.set("kind", "windows")
        .set("bcd", file("win11-24h2-amd64-bcd"))
        .set("boot_sdi", file("win11-24h2-amd64-boot.sdi"))
        .set("boot_wim", file("win11-24h2-amd64-boot.wim"));
    std::vector<std::string> drivers;

    if (hv == BootProfile::Hypervisor::Qemu)
    {
        drivers = { "netkvm.inf", "netkvm.sys", "netkvm.cat", "netkvmco.exe", "netkvmp.exe" };
    }

    if (hv == BootProfile::Hypervisor::Vmware)
    {
        drivers = { "vmxnet3.inf", "vmxnet3.sys", "vmxnet3.cat" };
    }

    Json list = Json::Array{};

    for (const std::string& d : drivers)
    {
        list.push(Json().set("name", d).set("sha256", fill));
    }

    if (!drivers.empty())
    {
        p.set("drivers", std::move(list));
    }

    if (hv != BootProfile::Hypervisor::None)
    {
        p.set("tools", file("updraft-tools-" + GuestTools::hypervisorName(hv) + ".zip"));
    }

    return p;
}

ProfilesFile::Example ProfilesFile::example(std::string_view kind, std::string_view arch, std::string_view hypervisor)
{
    if (kind == "windows")
    {
        return windowsExample(arch, hypervisor);
    }

    const auto* e = std::find_if(std::begin(kExamples), std::end(kExamples),
                                 [&](const ExampleKind& k)
                                 {
                                     return kind == k.kind;
                                 });
    const auto hv = GuestTools::hypervisorFromName(hypervisor);

    if (e == std::end(kExamples) || !Netboot::archFromName(arch) || !hv)
    {
        return {};
    }

    const bool arm = arch == "arm64";
    const std::string fill(64, '0');
    const auto file = [&](const char* name)
    {
        return Json().set("name", ExampleNames::forArch(name, arm, true)).set("sha256", fill);
    };

    Json p;
    // VMware takes static MACs only in 00:50:56:00:00:00-3f:ff:ff
    p.set("mac", *hv == BootProfile::Hypervisor::Vmware ? "00:50:56:00:12:34" : "52:54:00:12:34:56")
        .set("hostname", "lab01");
    p.set("kind", e->kind).set("kernel", file(e->kernel)).set("initrd", file(e->initrd));

    if (e->iso)
    {
        p.set("iso", file(e->iso));
    }

    if (*e->cmdline)
    {
        p.set("cmdline", ExampleNames::forArch(e->cmdline, arm, false));
    }

    if (arm)
    {
        p.set("arch", "arm64");
    }

    if (*hv != BootProfile::Hypervisor::None)
    {
        p.set("hypervisor", std::string(hypervisor));
    }

    p.set("config", std::string("@") + e->configName);
    Json doc;
    doc.set("profiles", Json::Array{ std::move(p) });
    return { doc.dump(2) + "\n", e->configName, ExampleNames::forArch(e->config, arm, false) };
}

} // namespace updraft::fleet

namespace updraft::fleet
{

ProfilesFile::Example ProfilesFile::windowsExample(std::string_view arch, std::string_view hypervisor)
{
    const auto hv = GuestTools::hypervisorFromName(hypervisor);

    if (!Netboot::archFromName(arch) || !hv)
    {
        return {};
    }

    const bool arm = arch == "arm64";
    Json p = ExampleNames::windowsProfile(arm, *hv);
    p.set("mac", *hv == BootProfile::Hypervisor::Vmware ? "00:50:56:00:12:34" : "52:54:00:12:34:56")
        .set("hostname", "lab01");

    if (arm)
    {
        p.set("arch", "arm64");
    }

    if (*hv != BootProfile::Hypervisor::None)
    {
        p.set("hypervisor", std::string(hypervisor));
    }

    p.set("config", "@lab01.autounattend.xml");
    Json doc;
    doc.set("profiles", Json::Array{ std::move(p) });
    const std::string config =
        arm ? std::string(kWindowsConfig) : base::Text::replaceAll(kWindowsConfig, "\"arm64\"", "\"amd64\"");
    return { doc.dump(2) + "\n", "lab01.autounattend.xml", config };
}

} // namespace updraft::fleet
