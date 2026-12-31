#include "updraft/agent_install/OwnParts.h"

#include "updraft/agent_config/AgentConfig.h"

#include "updraft/agent_install/OwnUpdate.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/mac_apps/AppBundle.h"
#include "updraft/uds/Registry.h"
#include "updraft/uds/RegValue.h"

#include <algorithm>

namespace updraft::agent
{

using base::Fs;

bool OwnParts::on(const AgentConfig& c, std::string_view system)
{
    return c.platform.starts_with(system);
}

std::span<const OwnParts::Part> OwnParts::all()
{
    static constexpr Part table[] =
    {
        {
            kWindow,
            true,
            false
        },
        {
            kConsole,
            true,
            false
        },
        {
            kServer,
            false,
            true
        }
    };

    return table;
}

const OwnParts::Part* OwnParts::find(std::string_view id)
{
    const auto matches = [&](const Part& p)
    {
        return id == p.id;
    };

    const auto it = std::ranges::find_if(all(), matches);

    return it == all().end() ? nullptr : &*it;
}

std::optional<OwnParts::Place> OwnParts::place(const Part& part, const AgentConfig& c)
{
    const std::string_view id = part.id;

    return id == kWindow ? window(c) : id == kConsole ? console(c) : server(c);
}

// Beside the agent, where SessionApp looks for it.
std::optional<OwnParts::Place> OwnParts::window(const AgentConfig& c)
{
    const std::string agent = OwnUpdate::installDir(c);

    if (agent.empty())
    {
        return std::nullopt;
    }

    if (on(c, "macos"))
    {
        return onMac({ agent, c.system.appDirAdmin, c.system.appDirUser }, "Updraft.app", "com.updraft.app");
    }

    return on(c, "linux") ? folder(agent + "/window") : std::nullopt;
}

std::optional<OwnParts::Place> OwnParts::console(const AgentConfig& c)
{
    const bool system = c.scope == Scope::System;

    if (on(c, "macos"))
    {
        const std::string own = system ? c.system.appDirAdmin : c.system.appDirUser;

        return onMac({ own, system ? c.system.appDirUser : c.system.appDirAdmin }, "Updraft Fleet.app",
                     "com.updraft.fleet");
    }

    if (!system)
    {
        return std::nullopt; // its setup needs an administrator there
    }

    return on(c, "windows") ? registered(c, "Updraft Fleet")
           : on(c, "linux") ? folder(c.system.appDirAdmin + "/updraft-fleet")
                            : std::nullopt;
}

// On a Mac a server is one person's own, made by the console, which also keeps it up to date (fleet_setup::OwnServer).
std::optional<OwnParts::Place> OwnParts::server(const AgentConfig& c)
{
    if (c.scope != Scope::System)
    {
        return std::nullopt;
    }

    return on(c, "windows") ? registered(c, "Updraft Fleet Server")
           : on(c, "linux") ? folder(c.system.appDirAdmin + "/updraft-fleet-server")
                            : std::nullopt;
}

// Where it is: whoever put it into the other Applications folder finds it there after an update, too. Else where it
// would go.
std::optional<OwnParts::Place> OwnParts::onMac(const std::vector<std::string>& folders, const std::string& name,
                                               const std::string& identifier)
{
    for (const std::string& folder : folders)
    {
        if (const auto place = application(folder, name, identifier); place && place->here())
        {
            return place;
        }
    }

    return application(folders.front(), name, identifier);
}

std::optional<OwnParts::Place> OwnParts::application(const std::string& folder, const std::string& name,
                                                     const std::string& identifier)
{
    Place place
    {
        folder,
        folder + "/" + name,
        {}
    };

    const auto about = mac_apps::AppBundle::read(place.program);

    if (about && about->identifier != identifier)
    {
        return std::nullopt; // something else has the name
    }

    if (about)
    {
        place.version = valid(about->version);
    }

    return place;
}

std::optional<OwnParts::Place> OwnParts::folder(const std::string& dir)
{
    return Place
    {
        dir,
        dir,
        valid(Fs::readFile(dir + "/version", 64).value_or(std::string()))
    };
}

std::optional<OwnParts::Place> OwnParts::registered(const AgentConfig& c, const std::string& name)
{
    std::string err;
    const auto registry = uds::Registry::open(c.system.sysRoot, &err);

    if (!registry)
    {
        return std::nullopt;
    }

    const auto value = [&](const char* key)
    {
        uds::RegValue regValue;

        return registry->get("HKLM\\Software\\" + name, key, &regValue) ? regValue.data : std::string();
    };

    const std::string dir = value("InstallDir");

    if (dir.empty())
    {
        return Place{};
    }

    return Place
    {
        dir,
        dir,
        valid(value("Version")),
        value("InstalledBy") == "msi"
    };
}

std::string OwnParts::valid(const std::string& version)
{
    const auto parsedVersion = base::Version::parse(base::Text::trimmed(version));

    return parsedVersion ? parsedVersion->toString() : std::string();
}

} // namespace updraft::agent
