#include "updraft/machine_facts/GuestProbe.h"

#include "PciRule.h"
#include "ToolsRule.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "VendorRule.h"

#include <algorithm>
#include <filesystem>
#include <system_error>
#ifdef __APPLE__
#include <sys/sysctl.h>
#endif
#ifdef _WIN32
#include <windows.h>
#endif

namespace updraft::agent
{

namespace fs = std::filesystem;
using base::Text;

namespace
{

const VendorRule kVendors[] =
{
    {
        "VMware",
        "",
        "vmware"
    },
    {
        "QEMU",
        "",
        "qemu"
    },
    {
        "",
        "KVM",
        "qemu"
    },
    {
        "Apple Inc.",
        "Apple Virtualization",
        "apple"
    },
    {
        "Microsoft Corporation",
        "Virtual Machine",
        "hyperv"
    },
    {
        "",
        "VirtualBox",
        "virtualbox"
    },
};

const PciRule kPci[] =
{
    {
        "0x80ee",
        "virtualbox"
    }
};

const ToolsRule kTools[] =
{
    {
        "vmware",
        { "vmtoolsd" },
        "VMTools"
    },
    {
        "qemu",
        { "qemu-ga", "qemu-guest-agen" },
        "QEMU-GA"
    }, // comm is cut at 15 characters
    {
        "hyperv",
        { "hv_kvp_daemon", "hypervkvpd" },
        "vmickvpexchange"
    },
    {
        "virtualbox",
        { "VBoxService" },
        "VBoxService"
    },
};

}

std::string GuestProbe::firstLine(const std::string& path)
{
    const auto text = base::Fs::readFile(path, 4096);

    return text ? Text::trimmed(text->substr(0, text->find('\n'))) : std::string();
}

std::string GuestProbe::fromDmi(std::string_view vendor, std::string_view product)
{
    for (const VendorRule& r : kVendors)
    {
        const bool v = !*r.vendor || vendor.find(r.vendor) != std::string_view::npos;
        const bool p = !*r.product || product.find(r.product) != std::string_view::npos;
        if (v && p)
        {
            return r.hypervisor;
        }
    }

    return {};
}

// VirtualBox on Arm gives Linux no DMI, but its devices still name their maker.
std::string GuestProbe::fromPci(const std::string& root)
{
    std::error_code ec;
    fs::directory_iterator it(base::Fs::path(root + "/sys/bus/pci/devices"), ec);
    fs::directory_iterator end;
    for (; !ec && it != end; it.increment(ec))
    {
        const auto isMaker = [vendor = firstLine(it->path().string() + "/vendor")](const PciRule& rule)
        {
            return vendor == rule.vendor;
        };

        if (const auto rule = std::ranges::find_if(kPci, isMaker); rule != std::end(kPci))
        {
            return rule->hypervisor;
        }
    }

    return {};
}

std::string GuestProbe::fromMacModel(bool vmmPresent, std::string_view model)
{
    if (!vmmPresent)
    {
        return "none";
    }

    if (model.starts_with("VMware"))
    {
        return "vmware";
    }

    if (model.starts_with("VirtualMac"))
    {
        return "apple";
    }

    return "unknown";
}

std::string GuestProbe::windowsService(const std::string& hypervisor)
{
    const auto matches = [&](const ToolsRule& t)
    {
        return hypervisor == t.hypervisor;
    };

    const auto* rule = std::find_if(std::begin(kTools), std::end(kTools), matches);

    return rule == std::end(kTools) ? std::string() : rule->windowsService;
}

std::string GuestProbe::toolsFrom(const std::string& hypervisor, const std::vector<std::string>& processes, bool listed)
{
    if (hypervisor == "none")
    {
        return "absent";
    }

    const auto matches = [&](const ToolsRule& t)
    {
        return hypervisor == t.hypervisor;
    };

    const auto* rule = std::find_if(std::begin(kTools), std::end(kTools), matches);

    if (rule == std::end(kTools) || !listed)
    {
        return "unknown";
    }

    const auto files = [&](const std::string& p)
    {
        return std::ranges::find(rule->processes, p) != rule->processes.end();
    };

    const bool running = std::ranges::any_of(processes, files);

    return running ? "running" : "absent";
}

// A known DMI vendor or virtual PCI device names the hypervisor; otherwise only an x86 CPU without the hypervisor flag
// says "none".
GuestProbe::Facts GuestProbe::fromRoot(const std::string& root)
{
    Facts facts;
    const std::string dmi = root + "/sys/class/dmi/id/";
    facts.hypervisor = fromDmi(firstLine(dmi + "sys_vendor"), firstLine(dmi + "product_name"));

    if (facts.hypervisor.empty())
    {
        facts.hypervisor = fromPci(root);
    }

    if (facts.hypervisor.empty())
    {
        const auto cpu = base::Fs::readFile(root + "/proc/cpuinfo", 1 << 20);
        const bool x86 = cpu && cpu->find("\nflags") != std::string::npos;

        facts.hypervisor = !x86 ? "unknown" : cpu->find(" hypervisor") != std::string::npos ? "unknown" : "none";
    }

    std::vector<std::string> names;
    std::error_code ec;
    fs::directory_iterator it(base::Fs::path(root + "/proc"), ec);
    fs::directory_iterator end;
    const bool listed = !ec;

    for (; !ec && it != end; it.increment(ec))
    {
        const std::string pid = it->path().filename().string();

        const auto matches = [](char c)
        {
            return c >= '0' && c <= '9';
        };

        if (!pid.empty() && std::ranges::all_of(pid, matches))
        {
            names.push_back(firstLine(it->path().string() + "/comm"));
        }
    }

    facts.guestTools = toolsFrom(facts.hypervisor, names, listed);
    return facts;
}

GuestProbe::Facts GuestProbe::mac()
{
    Facts facts;
#ifdef __APPLE__
    int vmm = 0;
    std::size_t size = sizeof vmm;

    if (sysctlbyname("kern.hv_vmm_present", &vmm, &size, nullptr, 0) != 0)
    {
        return facts;
    }

    char model[128] = {};

    size = sizeof model - 1;

    if (sysctlbyname("hw.model", model, &size, nullptr, 0) != 0)
    {
        model[0] = 0;
    }

    facts.hypervisor = fromMacModel(vmm != 0, model);
    facts.guestTools = facts.hypervisor == "none" ? "absent" : "unknown"; // macOS guest tools are not looked for yet
#endif
    return facts;
}

namespace
{

#ifdef _WIN32
std::string biosString(const wchar_t* name)
{
    wchar_t buf[256] = {};

    DWORD size = sizeof buf;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, LR"(HARDWARE\DESCRIPTION\System\BIOS)", name, RRF_RT_REG_SZ, nullptr, buf,
                     &size) != ERROR_SUCCESS)
    {
        return {};
    }

    return base::Text::fromWide(buf);
}

// "running" or "absent" when the service manager answers, "" when it does not.
std::string serviceState(const std::string& name)
{
    SC_HANDLE manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);

    if (!manager)
    {
        return {};
    }

    std::string state = "absent";

    if (SC_HANDLE service = OpenServiceA(manager, name.c_str(), SERVICE_QUERY_STATUS))
    {
        SERVICE_STATUS status{};
        if (!QueryServiceStatus(service, &status))
        {
            state.clear();
        }
        else if (status.dwCurrentState == SERVICE_RUNNING)
        {
            state = "running";
        }

        CloseServiceHandle(service);
    }
    else if (GetLastError() != ERROR_SERVICE_DOES_NOT_EXIST)
    {
        state.clear();
    }

    CloseServiceHandle(manager);
    return state;
}

#endif

}

// Windows: the BIOS strings the registry keeps (the same DMI fields), and the guest tools' service.
GuestProbe::Facts GuestProbe::windows()
{
    Facts facts;
#ifdef _WIN32
    const std::string vendor = biosString(L"SystemManufacturer");

    if (vendor.empty())
    {
        return facts;
    }

    facts.hypervisor = fromDmi(vendor, biosString(L"SystemProductName"));

    if (facts.hypervisor.empty())
    {
        facts.hypervisor = "unknown"; // a physical machine's vendor does not say it is one
    }

    const std::string service = windowsService(facts.hypervisor);
    const std::string state = service.empty() ? std::string() : serviceState(service);

    facts.guestTools = state.empty() ? "unknown" : state;
#endif
    return facts;
}

GuestProbe::Facts GuestProbe::probe()
{
#if defined(__APPLE__)
    return mac();
#elif defined(__linux__)
    return fromRoot("");
#elif defined(_WIN32)
    return windows();
#else
    return {};
#endif
}

} // namespace updraft::agent
