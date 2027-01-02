#include "updraft/vm_hosts/VirtualBoxHost.h"

#include "NetworkKind.h"
#include "OsType.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/vm_hosts/LibvirtHost.h"
#include "updraft/vm_hosts/VmFolder.h"

#include <algorithm>
#include <functional>
#include <memory>

namespace updraft::vm_hosts
{

using base::Fs;
using base::Text;

namespace
{

const char* const kController = "SATA";
const OsType kOsTypes[] =
{
    {
        "debian",
        "Debian_arm64",
        "Debian_64"
    },
    {
        "ubuntu",
        "Ubuntu_arm64",
        "Ubuntu_64"
    },
    {
        "rhel",
        "RedHat9_arm64",
        "RedHat9_64"
    },
    {
        "windows",
        "Windows11_arm64",
        "Windows11_64"
    },
    {
        "other",
        "Linux_arm64",
        "Linux_64"
    },
};

const NetworkKind kNetworks[] =
{
    {
        "natnetwork",
        "natnetwork",
        "--nat-network1"
    },
    {
        "hostonly",
        "hostonly",
        "--host-only-adapter1"
    },
    {
        "hostonlynet",
        "hostonlynet",
        "--host-only-net1"
    },
    {
        "bridged",
        "bridged",
        "--bridge-adapter1"
    },
};

const NetworkKind* kindOf(std::string_view network)
{
    const std::string_view word = network.substr(0, network.find(':'));

    const auto matches = [&](const NetworkKind& k)
    {
        return word == k.word;
    };

    const auto it = std::find_if(std::begin(kNetworks), std::end(kNetworks), matches);

    return it == std::end(kNetworks) ? nullptr : &*it;
}

}

std::string VirtualBoxHost::value(const VirtualBoxHost::Info& info, const std::string& key)
{
    const auto it = info.find(key);

    return it == info.end() ? std::string() : it->second;
}

// One name or value from `at` on, quoted or bare, up to `end`; `at` is left behind it.
std::string VirtualBoxHost::token(const std::string& line, std::size_t* at, char end)
{
    std::string out;
    const bool quoted = *at < line.size() && line[*at] == '"';

    if (quoted)
    {
        ++*at;
    }

    for (; *at < line.size(); ++*at)
    {
        const char c = line[*at];

        if (c == (quoted ? '"' : end))
        {
            break;
        }

        const bool escaped =
            quoted && c == '\\' && *at + 1 < line.size() && (line[*at + 1] == '"' || line[*at + 1] == '\\');

        out += escaped ? line[++*at] : c;
    }

    if (quoted && *at < line.size())
    {
        ++*at;
    }

    return out;
}

std::string VirtualBoxHost::defaultTool()
{
#if defined(_WIN32)
    return "C:/Program Files/Oracle/VirtualBox/VBoxManage.exe";
#elif defined(__APPLE__)
    return "/usr/local/bin/VBoxManage";
#else
    return "/usr/bin/VBoxManage";
#endif
}

VirtualBoxHost::Info VirtualBoxHost::infoFrom(const std::string& machineReadable)
{
    Info info;

    for (const std::string& raw : Text::split(machineReadable, '\n'))
    {
        const std::string line = Text::trimmed(raw);
        std::size_t at = 0;
        const std::string key = token(line, &at, '=');

        if (key.empty() || at >= line.size() || line[at] != '=')
        {
            continue;
        }

        info.emplace(key,
                     token(line, &++at, '\0')); // the first wins: later lines may hold text a guest or a person chose
    }

    return info;
}

VmPower VirtualBoxHost::powerFrom(const std::string& state)
{
    static const std::map<std::string, VmPower> known
    {
        {
            "poweroff",
            VmPower::Stopped
        },
        {
            "aborted",
            VmPower::Stopped
        },
        {
            "saved",
            VmPower::Suspended
        },
        {
            "aborted-saved",
            VmPower::Suspended
        },
        {
            "running",
            VmPower::Running
        },
        {
            "paused",
            VmPower::Running
        },
        {
            "gurumeditation",
            VmPower::Running
        }
    };

    const auto it = known.find(state);

    return it == known.end() ? VmPower::Unknown : it->second;
}

std::string VirtualBoxHost::macFrom(const std::string& twelveDigits)
{
    if (twelveDigits.size() != 12)
    {
        return {};
    }

    std::string mac;

    for (std::size_t i = 0; i < 12; i += 2)
    {
        mac += (i ? ":" : "") + Text::lower(twelveDigits.substr(i, 2));
    }

    return fleet::Vms::validMac("virtualbox", mac) ? mac : std::string();
}

bool VirtualBoxHost::validNetwork(std::string_view network)
{
    if (network == "nat")
    {
        return true;
    }

    const std::size_t colon = network.find(':');

    if (colon == std::string_view::npos || !kindOf(network))
    {
        return false;
    }

    const std::string_view name = network.substr(colon + 1); // an interface may be called "en0: Wi-Fi"

    const auto matches = [](char c)
    {
        return static_cast<unsigned char>(c) < 0x20 || c == 0x7f;
    };

    return !name.empty() && name.size() <= 128 && std::ranges::none_of(name, matches);
}

std::vector<std::string> VirtualBoxHost::networkArgs(const std::string& network, const std::string& mac)
{
    const NetworkKind* kind = kindOf(network);
    std::vector<std::string> list{ "--nic1", kind ? kind->nic : "nat" };

    if (kind)
    {
        list.insert(list.end(), { kind->option, network.substr(network.find(':') + 1) });
    }

    list.insert(list.end(), { "--mac-address1", Text::replaceAll(mac, ":", "") });
    return list;
}

std::string VirtualBoxHost::osType(const fleet::VmSpec& s)
{
    for (const OsType& t : kOsTypes)
    {
        if (s.guest == t.guest)
        {
            return s.arch == "arm64" ? t.arm64 : t.amd64;
        }
    }

    return s.arch == "arm64" ? "Linux_arm64" : "Linux_64";
}

// The tool's words go to the fleet server: without the VM's folder in them.
std::string VirtualBoxHost::call(const Exec& exec, const std::vector<std::string>& args, const std::string& folder)
{
    const auto result = exec(m_tool, args);

    if (result.ok())
    {
        return {};
    }

    const std::string said = failure("VBoxManage " + args[0], result);

    return folder.empty() ? said : Text::replaceAll(said, folder, "the VM's folder");
}

std::optional<VirtualBoxHost::Info> VirtualBoxHost::info(const std::string& vm, std::string* why)
{
    const auto result = m_exec(m_tool, { "showvminfo", vm, "--machinereadable" });

    if (result.ok())
    {
        return infoFrom(result.output);
    }

    if (why)
    {
        *why = failure("VBoxManage showvminfo", result);
    }

    return std::nullopt;
}

VmCreated VirtualBoxHost::create(const VmCreate& c)
{
    const std::string folder = VmFolder::path(c.dir, c.entry.name);

    if (Fs::existsAny(folder))
    {
        return { {}, {}, "exists", "the VM's folder is already there" };
    }

    if (info(c.entry.name))
    {
        return { {}, {}, "exists", "VirtualBox already has a VM called " + c.entry.name };
    }

    const std::string uuid = LibvirtHost::newUuid();
    const std::string why = c.entry.spec ? fromSpec(c, uuid, folder) : fromTemplate(c, uuid, folder);
    const auto made = info(uuid);

    if (!made)
    {
        // what is left in the folder is this VM's alone: it was not there before
        if (Fs::existsAny(folder))
        {
            (void)Fs::removeTree(folder);
        }

        return { {}, {}, "tool", why.empty() ? "VBoxManage made no VM" : why };
    }

    if (!VmFolder::mark(folder, uuid))
    {
        return { uuid, {}, "tool", "cannot write into the VM's folder" };
    }

    if (!why.empty())
    {
        return { uuid, {}, "tool", why };
    }

    return { uuid, macFrom(value(*made, "macaddress1")), {}, {} };
}

std::vector<std::string> VirtualBoxHost::cardArgs(const VmCreate& c)
{
    const bool arm = c.entry.spec->arch == "arm64";
    const bool windows = c.entry.spec->guest == "windows";
    std::vector<std::string> card = networkArgs(c.network.on("virtualbox"), c.entry.mac);

    card.insert(card.end(),
    {
        "--nic-type1", arm && windows              ? "usbnet"
                       : c.disk.empty() || windows ? "82540EM"
                                                   : "virtio"
    });

    return card;
}

std::vector<std::string> VirtualBoxHost::hardwareArgs(const VmCreate& c, const std::string& uuid)
{
    const fleet::VmSpec& spec = *c.entry.spec;
    const bool arm = spec.arch == "arm64";
    const bool windows = spec.guest == "windows";

    std::vector<std::string> set
    {
        "modifyvm",
        uuid,
        "--memory",
        std::to_string(spec.memoryMib),
        "--cpus",
        std::to_string(spec.cpus),
        "--firmware",
        "efi",
        "--vram",
        "128",
        "--boot1",
        "disk",
        "--boot2",
        "none",
        "--boot3",
        "none",
        "--boot4",
        "none",
        "--graphicscontroller",
        windows ? "vboxsvga"
        : arm   ? "qemuramfb"
                : "vmsvga"
    };

    // an Arm machine has no PS/2 ports, and Windows there has no driver for the usual network card
    if (arm)
    {
        set.insert(set.end(),
                   { "--chipset", "armv8virtual", "--usb-xhci", "on", "--keyboard", "usb", "--mouse", "usbtablet" });
    }
    else
    {
        set.insert(set.end(), { "--ioapic", "on" }); // for more than one CPU
    }

    if (arm || !windows)
    {
        set.insert(set.end(), { "--rtc-use-utc", "on" });
    }

    const std::vector<std::string> card = cardArgs(c);

    set.insert(set.end(), card.begin(), card.end());
    return set;
}

// VirtualBox before 7.1 knows no --platform-architecture and runs amd64 only.
std::string VirtualBoxHost::fromSpec(const VmCreate& c, const std::string& uuid, const std::string& folder)
{
    const fleet::VmSpec& spec = *c.entry.spec;

    std::vector<std::string> make
    {
        "createvm", "--name", c.entry.name, "--basefolder", c.dir, "--uuid", uuid, "--ostype", osType(spec),
        "--register"
    };

    if (spec.arch == "arm64")
    {
        make.insert(make.end(), { "--platform-architecture", "arm" });
    }

    if (const std::string why = call(m_exec, make, folder); !why.empty())
    {
        return why;
    }

    if (const std::string why = call(m_exec, hardwareArgs(c, uuid), folder); !why.empty())
    {
        return why;
    }

    return addDisks(c, uuid, folder);
}

std::string VirtualBoxHost::addDisks(const VmCreate& c, const std::string& uuid, const std::string& folder)
{
    const std::string disk = VmFolder::file(folder, "disk.vdi");

    if (!c.disk.empty())
    {
        if (const std::string why = takeDisk(c.disk, disk); !why.empty())
        {
            return why;
        }
    }

    std::vector<std::vector<std::string>> steps
    {
        {
            "storagectl", uuid, "--name", kController, "--add", "sata", "--controller", "IntelAhci", "--portcount", "2"
        },
        {
            "storageattach", uuid, "--storagectl", kController, "--port", "0", "--device", "0", "--type", "hdd",
            "--medium", disk
        }
    };

    if (c.disk.empty())
    {
        steps.insert(steps.begin(),
        {
            "createmedium", "disk", "--filename", disk, "--size", std::to_string(c.entry.spec->diskGib * 1024),
            "--format", "VDI"
        });
    }

    for (const auto& step : steps)
    {
        if (const std::string why = call(m_exec, step, folder); !why.empty())
        {
            return why;
        }
    }

    return c.bootDisk.empty() ? std::string() : attachBootDisk(c.bootDisk, uuid, folder);
}

// A copy of its disks, with a hardware id of its own. Its other network cards are taken out: a command names one
// network.
std::string VirtualBoxHost::fromTemplate(const VmCreate& c, const std::string& uuid, const std::string& folder)
{
    std::string why;
    const std::string& original = c.sourceId.empty() ? c.templateRef : c.sourceId;
    const auto source = info(original, &why);

    if (!source)
    {
        return why;
    }

    if (powerFrom(value(*source, "VMState")) != VmPower::Stopped)
    {
        return "the original must be off";
    }

    if (why = call(m_slow,
                   {
                       "clonevm", original, "--name", c.entry.name, "--basefolder", c.dir, "--uuid", uuid, "--mode",
                       "machine", "--register"
                   },
                   folder);
        !why.empty())
    {
        return why;
    }

    std::vector<std::string> set{ "modifyvm", uuid };
    const std::vector<std::string> net = networkArgs(c.network.on("virtualbox"), c.entry.mac);

    set.insert(set.end(), net.begin(), net.end());

    for (int nic = 2; nic <= 8; ++nic)
    {
        set.insert(set.end(), { "--nic" + std::to_string(nic), "none" });
    }

    if (why = call(m_exec, set, folder); !why.empty())
    {
        return why;
    }

    if (!c.entry.fromVm.empty())
    {
        return dropSharedFolders(uuid, folder);
    }

    if (c.sourceId.empty())
    {
        return {};
    }

    why = detachBootDisk(uuid, folder);
    return why.empty() && !c.bootDisk.empty() ? attachBootDisk(c.bootDisk, uuid, folder) : why;
}

std::string VirtualBoxHost::attachBootDisk(const std::string& image, const std::string& uuid, const std::string& folder)
{
    const std::string boot = VmFolder::file(folder, "boot.vdi");
    const std::string why = call(m_exec, { "convertfromraw", image, boot, "--format", "VDI" }, folder);

    return why.empty() ? call(m_exec,
                              {
                                  "storageattach", uuid, "--storagectl", kController, "--port", "1", "--device", "0",
                                  "--type", "hdd", "--medium", boot
                              },
                              folder)
                       : why;
}

// The original's iPXE boot disk, which was copied with the others.
std::string VirtualBoxHost::detachBootDisk(const std::string& uuid, const std::string& folder)
{
    const auto now = info(uuid);
    const std::string file = now ? value(*now, std::string(kController) + "-1-0") : std::string();

    if (!Fs::isAbsolute(file) || !Fs::cleanPath(file).starts_with(Fs::cleanPath(folder) + "/"))
    {
        return {};
    }

    const std::string why = call(m_exec,
                                 {
                                     "storageattach", uuid, "--storagectl", kController, "--port", "1", "--device", "0",
                                     "--type", "hdd", "--medium", "none"
                                 },
                                 folder);

    return why.empty() ? call(m_exec, { "closemedium", "disk", file, "--delete" }, folder) : why;
}

std::string VirtualBoxHost::start(const std::string& uuid)
{
    return onceUnlocked({ "startvm", uuid, "--type", "headless" });
}

std::string VirtualBoxHost::stop(const std::string& uuid)
{
    return call(m_exec, { "controlvm", uuid, "poweroff" });
}

std::string VirtualBoxHost::shutDown(const std::string& uuid)
{
    return call(m_exec, { "controlvm", uuid, "acpipowerbutton" });
}

std::string VirtualBoxHost::reset(const std::string& uuid)
{
    return call(m_exec, { "controlvm", uuid, "reset" });
}

std::string VirtualBoxHost::suspend(const std::string& uuid)
{
    return call(m_exec, { "controlvm", uuid, "savestate" });
}

std::string VirtualBoxHost::picture(const std::string& uuid, const std::string& file)
{
    return call(m_exec, { "controlvm", uuid, "screenshotpng", file });
}

std::int64_t VirtualBoxHost::mebibytes(const std::string& mediumInfo, std::string_view key)
{
    for (const std::string& line : Text::split(mediumInfo, '\n'))
    {
        if (!line.starts_with(key))
        {
            continue;
        }

        const std::string rest = Text::trimmed(line.substr(key.size()));
        std::int64_t n = 0;
        if (rest.ends_with(" MBytes") && Text::toInt64(rest.substr(0, rest.size() - 7), &n) && n >= 0 && n < (1 << 28))
        {
            return n;
        }
    }

    return -1;
}

// "<name>" {<uuid>}
std::optional<std::vector<VmOther>> VirtualBoxHost::others(std::string* why)
{
    const auto result = m_exec(m_tool, { "list", "vms" });

    if (!result.ok())
    {
        *why = failure("VBoxManage list vms", result);

        return std::nullopt;
    }

    std::vector<VmOther> all;

    for (const std::string& raw : Text::split(result.output, '\n'))
    {
        const std::string line = Text::trimmed(raw);
        const std::size_t at = line.rfind("\" {");

        if (!line.starts_with('"') || !line.ends_with('}') || at == std::string::npos || at == 0)
        {
            continue;
        }

        const std::string uuid = line.substr(at + 3, line.size() - at - 4);

        all.push_back({ line.substr(1, at - 1), uuid, {}, VmPower::Unknown });
    }

    return all;
}

// The host's folders the original's owner shares with it are not the copy's.
std::string VirtualBoxHost::dropSharedFolders(const std::string& uuid, const std::string& folder)
{
    const auto made = info(uuid);

    for (const auto& [key, name] : made.value_or(Info{}))
    {
        if (!key.starts_with("SharedFolderNameMachineMapping"))
        {
            continue;
        }

        if (const std::string why = call(m_exec, { "sharedfolder", "remove", uuid, "--name", name }, folder);
            !why.empty())
        {
            return why;
        }
    }

    return made ? "" : "VirtualBox did not say what the copy shares";
}

VmSource VirtualBoxHost::source(const std::string& uuid)
{
    const auto now = info(uuid);
    const std::string settings = now ? Fs::cleanPath(value(*now, "CfgFile")) : std::string();
    VmSource source{ -1, 0, Fs::freeBytes(settings.substr(0, settings.find_last_of('/'))) };

    for (const auto& [key, file] : now ? *now : Info{})
    {
        if (Text::contains(key, "ImageUUID") || !Fs::isAbsolute(file) || Text::lower(file).ends_with(".iso") ||
            std::ranges::count(key, '-') < 2)
        {
            continue;
        }

        const auto result = m_exec(m_tool, { "showmediuminfo", "disk", file });
        const std::int64_t disk = result.ok() ? mebibytes(result.output, "Capacity:") : -1;
        const std::int64_t takes = result.ok() ? mebibytes(result.output, "Size on disk:") : -1;

        if (disk > 0)
        {
            source.diskBytes = std::max(source.diskBytes, disk << 20);
        }

        source.copyBytes = takes < 0 || source.copyBytes < 0 ? -1 : source.copyBytes + (takes << 20);
    }

    return source;
}

VmPower VirtualBoxHost::power(const std::string& uuid)
{
    const auto now = info(uuid);

    return now ? powerFrom(value(*now, "VMState")) : VmPower::Unknown;
}

// Attached media are listed as "<controller>-<port>-<device>"="<file>".
std::string VirtualBoxHost::foreignDisk(const Info& info, const std::string& folder)
{
    const auto number = [](const std::string& s)
    {
        const auto matches = [](char c)
        {
            return c >= '0' && c <= '9';
        };

        return !s.empty() && std::ranges::all_of(s, matches);
    };

    const std::string inside = Fs::cleanPath(folder) + "/";
    for (const auto& [key, file] : info)
    {
        const std::vector<std::string> parts = Text::split(key, '-');
        if (parts.size() < 3 || !number(parts.back()) || !number(parts[parts.size() - 2]) ||
            Text::contains(key, "ImageUUID") || !Fs::isAbsolute(file))
        {
            continue;
        }

        if (Text::lower(file).ends_with(".iso") || Fs::cleanPath(file).starts_with(inside))
        {
            continue; // a CD's image is never deleted
        }

        return file;
    }

    return {};
}

std::string VirtualBoxHost::remove(const std::string& uuid)
{
    std::string why;
    const auto now = info(uuid, &why);

    if (!now)
    {
        return why;
    }

    const std::string settings = Fs::cleanPath(value(*now, "CfgFile"));
    const std::string folder =
        settings.substr(0, settings.find_last_of('/') == std::string::npos ? 0 : settings.find_last_of('/'));

    if (!VmFolder::owns(folder, uuid))
    {
        return "not deleted: its folder is not marked as this VM's";
    }

    if (!foreignDisk(*now, folder).empty())
    {
        return "not deleted: it uses a disk outside its own folder, which would be deleted too; detach that first";
    }

    const VmPower power = powerFrom(value(*now, "VMState"));

    if (power == VmPower::Unknown)
    {
        return "VirtualBox did not say clearly what the VM is doing, so it was not deleted";
    }

    if (power == VmPower::Running)
    {
        if (why = stop(uuid); !why.empty())
        {
            return why;
        }
    }

    if (why = onceUnlocked({ "unregistervm", uuid, "--delete" }, folder); !why.empty())
    {
        return why;
    }

    return Fs::existsAny(folder) ? VmFolder::remove(folder, uuid) : std::string();
}

// A VM that was just powered off or suspended stays locked for a moment, until its process is gone.
std::string VirtualBoxHost::onceUnlocked(const std::vector<std::string>& args, const std::string& folder)
{
    std::string why;

    for (int i = 0; i < 20; ++i)
    {
        why = call(m_exec, args, folder);

        if (!Text::contains(why, "locked"))
        {
            return why;
        }

        m_pause(500);
    }

    return why;
}

std::shared_ptr<VmHost> VirtualBoxHost::real(const VmSettings& settings, const std::function<bool()>&)
{
    return std::make_shared<VirtualBoxHost>(settings.vboxmanage.empty() ? defaultTool() : settings.vboxmanage,
                                            processExec(5 * 60 * 1000, {}, true),
                                            processExec(kSnapshotTimeoutMs, {}, true));
}

} // namespace updraft::vm_hosts
