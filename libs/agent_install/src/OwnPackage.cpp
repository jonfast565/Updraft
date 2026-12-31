#include "updraft/agent_install/OwnPackage.h"

#include "updraft/agent_config/AgentConfig.h"

#include "updraft/agent_install/OwnUpdate.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/os_packages/Apt.h"
#include "updraft/os_packages/PackageHolds.h"
#include "updraft/uds/PackagedFiles.h"
#include "updraft/uds/Registry.h"
#include "updraft/uds/RegValue.h"
#include "updraft/uds/SystemProbe.h"

#ifdef _WIN32
#include <windows.h>
#include <msi.h>
#endif

namespace updraft::agent
{

namespace
{

constexpr const char* kAgent = "HKLM\\Software\\Updraft";
constexpr const char* kFleet = "HKLM\\Software\\Updraft Fleet";
constexpr int kInstallMs = 30 * 60 * 1000;
constexpr int kBusy = 1618;
constexpr int kRestart = 3010;

} // namespace

std::string OwnPackage::value(const AgentConfig& c, const std::string& key, const char* name)
{
    const auto registry = uds::Registry::open(c.system.sysRoot, nullptr);
    uds::RegValue found;

    return registry && registry->get(key, name, &found) ? found.data : std::string();
}

bool OwnPackage::isIt(const AgentConfig& c)
{
    return value(c, kAgent, "InstalledBy") == "msi";
}

std::string OwnPackage::toolsDir(const AgentConfig& c)
{
    return c.system.sysRoot + "/usr/bin";
}

bool OwnPackage::dpkgHasIt(const AgentConfig& c)
{
    uds::PackagedFiles::Where where;

    if (!c.system.sysRoot.empty())
    {
        where.tools = { toolsDir(c) };
        where.dpkg = c.system.sysRoot + "/var/lib/dpkg/status";
        where.rpm.clear();
    }

    uds::PackagedFiles files("linux", where);

    return files.keeper(OwnUpdate::installDir(c) + "/bin/updraftd", uds::PackagedFiles::Change::Remove) == kDeb;
}

// It is asked for often, and what brought the program that runs doesn't change while it does.
bool OwnPackage::isDeb(const AgentConfig& c)
{
    if (!c.platform.starts_with("linux-"))
    {
        return false;
    }

    if (!c.system.sysRoot.empty())
    {
        return dpkgHasIt(c);
    }

    static const bool has = dpkgHasIt(c);

    return has;
}

bool OwnPackage::debIsHeld(const AgentConfig& c)
{
    const std::vector<std::string> dirs =
        c.system.sysRoot.empty() ? std::vector<std::string>() : std::vector{ toolsDir(c) };

    return os_packages::PackageHolds(os_packages::Apt(), dirs).now().value_or(std::set<std::string>()).contains(kDeb);
}

std::string OwnPackage::installer(const AgentConfig& c)
{
    if (!c.ownUpdate.installer.empty())
    {
        return c.ownUpdate.installer;
    }

    if (isDeb(c))
    {
        return toolsDir(c) + "/apt-get";
    }

#ifdef _WIN32
    wchar_t folder[MAX_PATH] = {};
    const UINT n = GetSystemDirectoryW(folder, MAX_PATH);

    return n > 0 && n < MAX_PATH ? base::Fs::utf8(std::filesystem::path(folder) / L"msiexec.exe") : std::string();
#else
    return {};
#endif
}

std::string OwnPackage::about(const AgentConfig& c, const char* what)
{
    if (!c.system.sysRoot.empty())
    {
        return value(c, kAgent, what); // a sandbox has no Windows Installer
    }

#ifdef _WIN32
    const std::wstring product = base::Fs::path(value(c, kAgent, "ProductCode")).wstring();
    const std::wstring name = base::Fs::path(what).wstring();
    wchar_t text[1024] = {};
    DWORD size = 1024;
    const bool known =
        !product.empty() && MsiGetProductInfoW(product.c_str(), name.c_str(), text, &size) == ERROR_SUCCESS;

    return known ? base::Fs::utf8(std::filesystem::path(text)) : std::string();
#else
    return {};
#endif
}

std::string OwnPackage::installed(const AgentConfig& c)
{
    return about(c, "LocalPackage");
}

// Windows Installer takes files for another part only from a package with the name it was installed under, and its own
// copy has another one.
std::string OwnPackage::addFleet(const AgentConfig& c)
{
    const std::string kept = installed(c);
    const std::string name = about(c, "PackageName");

    const bool plain = name.ends_with(".msi") && name.find_first_of("/\\:") == std::string::npos;
    if (kept.empty() || !plain)
    {
        return "Windows Installer has no copy of the installed .msi. Run the .msi again and tick Updraft Fleet";
    }

    const base::ScratchDir folder;
    const std::string package = folder.path() + "/" + name;
    std::error_code ec;

    std::filesystem::copy_file(base::Fs::path(kept), base::Fs::path(package), ec);

    if (folder.path().empty() || ec)
    {
        return "cannot copy the installed .msi: " + ec.message();
    }

    base::Process::Options options;
    options.timeoutMs = kInstallMs;
    const auto done = base::Process::run(installer(c),
                                         {
                                             "/i", uds::SystemProbe::nativeSeparators(package), "/qn", "/norestart",
                                             "ADDLOCAL=Fleet", "MSIRESTARTMANAGERCONTROL=Disable"
                                         },
                                         options);

    if (!done.started || done.timedOut)
    {
        return done.timedOut ? "Windows Installer took too long" : "cannot start Windows Installer: " + done.error;
    }

    return done.exitCode == 0 || done.exitCode == kRestart ? std::string()
           : done.exitCode == kBusy ? "another installation is going on: try again when it is done"
                                    : "Windows Installer ended with " + std::to_string(done.exitCode);
}

std::vector<std::string> OwnPackage::folders(const AgentConfig& c)
{
    std::vector<std::string> out{ OwnUpdate::installDir(c) };

    if (value(c, kFleet, "InstalledBy") == "msi")
    {
        out.push_back(value(c, kFleet, "InstallDir"));
    }

    return out;
}

std::string OwnPackage::window(const AgentConfig& c)
{
    return OwnUpdate::installDir(c) + "/bin/updraft.exe";
}

std::string OwnPackage::platform(const AgentConfig& c)
{
    return c.platform + (isIt(c) ? "-msi" : isDeb(c) ? "-deb" : "");
}

} // namespace updraft::agent
