#include "updraft/agent/SettingChoices.h"

#include "updraft/agent/AccountSystem.h"
#include "updraft/agent/ManagedSystem.h"
#include "updraft/agent/PackageManager.h"
#include "updraft/agent/WakeSender.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"

namespace updraft::agent
{

using base::Json;

Json SettingChoices::here()
{
    return Json()
        .set("self_service.services", services())
        .set("self_service.admin", accounts())
        .set("netboot.interface", interfaces())
        .set("netboot.address", addresses())
        .set("terminal.shell", shells())
        .set("os_packages.manager", managers());
}

Json SettingChoices::services()
{
    Json all = Json::Array{};
    const auto make = ManagedSystem::here();

    if (!make)
    {
        return all;
    }

    for (const auto& s : make(
                             []
                             {
                                 return false;
                             })
                             ->services()
                             .items)
    {
        all.push(s.name);
    }

    return all;
}

Json SettingChoices::accounts()
{
    Json all = Json::Array{};

    for (const auto& a : AccountSystem::collect(
                             []
                             {
                                 return false;
                             })
                             .accounts)
    {
        all.push(a.name);
    }

    return all;
}

Json SettingChoices::interfaces()
{
    Json all = Json::Array{};

    for (const NetworkCard& c : NetworkCard::all())
    {
        all.push(c.name);
    }

    return all;
}

Json SettingChoices::addresses()
{
    Json all = Json::Array{};

    for (const NetworkCard& c : NetworkCard::all())
    {
        if (!c.address.empty())
        {
            all.push(c.address);
        }
    }

    return all;
}

Json SettingChoices::shells()
{
    Json all = Json::Array{};

#ifdef _WIN32
    for (const char* name : { "powershell.exe", "pwsh.exe", "cmd.exe" })
    {
        if (const std::string at = base::Process::findExecutable(name); !at.empty())
        {
            all.push(at);
        }
    }
#else
    for (const std::string& line : base::Text::split(base::Fs::readFile("/etc/shells", 64 * 1024).value_or(""), '\n'))
    {
        if (line.starts_with('/') && base::Fs::existsAny(line))
        {
            all.push(line);
        }
    }
#endif

    return all;
}

Json SettingChoices::managers()
{
    Json all = Json::Array{ "auto" };

    for (const char* name : { "apt", "dnf", "yum", "zypper", "brew", "winget", "pkgman" })
    {
        if (PackageManager::detect(name))
        {
            all.push(name);
        }
    }

    return all;
}

} // namespace updraft::agent
