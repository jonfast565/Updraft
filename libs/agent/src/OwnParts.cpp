#include "updraft/agent/OwnParts.h"

#include "updraft/agent/OwnUpdate.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/mac_apps/AppBundle.h"
#include "updraft/uds/Registry.h"

#include <algorithm>

namespace updraft::agent
{

using base::Fs;

namespace
{

bool on(const AgentConfig& c, std::string_view system)
{
    return c.platform.starts_with(system);
}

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
    const auto it = std::ranges::find_if(all(),
                                         [&](const Part& p)
                                         {
                                             return id == p.id;
                                         });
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
        return application(agent, "Updraft.app", "com.updraft.app");
    }

    return on(c, "linux") ? folder(agent + "/window") : std::nullopt;
}

std::optional<OwnParts::Place> OwnParts::console(const AgentConfig& c)
{
    const bool system = c.scope == Scope::System;

    if (on(c, "macos"))
    {
        return application(system ? c.system.appDirAdmin : c.system.appDirUser, "Updraft Fleet.app",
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

std::optional<OwnParts::Place> OwnParts::application(const std::string& folder, const std::string& name,
                                                     const std::string& identifier)
{
    Place p
    {
        folder,
        folder + "/" + name,
        {}
    };

    const auto about = mac_apps::AppBundle::read(p.program);

    if (about && about->identifier != identifier)
    {
        return std::nullopt; // something else has the name
    }

    if (about)
    {
        p.version = valid(about->version);
    }

    return p;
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
        uds::RegValue v;
        return registry->get("HKLM\\Software\\" + name, key, &v) ? v.data : std::string();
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
    const auto v = base::Version::parse(base::Text::trimmed(version));
    return v ? v->toString() : std::string();
}

} // namespace updraft::agent
