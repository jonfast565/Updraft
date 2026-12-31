#include "updraft/agent/SettingChoices.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/machine_care/AccountSystem.h"
#include "updraft/machine_care/ManagedSystem.h"
#include "updraft/machine_facts/NetworkCard.h"
#include "updraft/os_packages/PackageManagers.h"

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

    const auto name = []
    {
        return false;
    };

    for (const auto& s : make(name)->services().items)
    {
        all.push(s.name);
    }

    return all;
}

Json SettingChoices::accounts()
{
    Json all = Json::Array{};

    const auto cancelled = []
    {
        return false;
    };

    for (const auto& a : AccountSystem::collect(cancelled).accounts)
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

    for (const os_packages::PackageManager* manager : os_packages::PackageManagers::all())
    {
        if (os_packages::PackageManagers::detect(manager->name()))
        {
            all.push(manager->name());
        }
    }

    return all;
}

} // namespace updraft::agent
