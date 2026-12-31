#include "FleetProfile.h"

#include "updraft/base/AppPaths.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Url.h"

#include <cstdlib>
#include <filesystem>
#include <iostream>

using updraft::base::Fs;
using updraft::base::Json;

std::string FleetProfile::env(const char* name)
{
    const char* v = std::getenv(name);

    return v ? v : "";
}

bool FleetProfile::usable(const std::string& server)
{
    const auto url = updraft::base::Url::parse(server);

    return url && (url->scheme() == "https" || url->scheme() == "http");
}

std::string FleetProfile::file()
{
    const std::string given = env("UPDRAFT_FLEET_PROFILE");

    return given.empty() ? updraft::base::AppPaths::userDataHome() + "/updraft-fleet/profile.json" : given;
}

std::string FleetProfile::server(const std::string& file)
{
    const auto bytes = Fs::readFile(file, 64 * 1024);
    const auto parsed = bytes ? Json::parse(*bytes) : std::nullopt;
    const std::string text = parsed ? (*parsed)["server"].asString() : std::string();

    return usable(text) ? text : std::string();
}

bool FleetProfile::remember(const std::string& file, const std::string& server)
{
    if (file.empty() || !usable(server))
    {
        return false;
    }

    std::string why;

    return Fs::makeDirs(std::filesystem::path(file).parent_path().string()) &&
           Fs::writeFileAtomic(file, Json().set("server", server).dump(4) + "\n", Fs::Access::Private, &why);
}

void FleetProfile::forget(const std::string& file, const std::string& server)
{
    if (!file.empty() && FleetProfile::server(file) == server)
    {
        Fs::remove(file);
    }
}

void FleetProfile::fill(updraft::base::CommandLine* p)
{
    if (p->isSet("server"))
    {
        return;
    }

    const std::string given = env("UPDRAFT_FLEET_SERVER");
    const std::string text = given.empty() ? server(file()) : given;

    if (text.empty())
    {
        return;
    }

    p->set("server", { text });
    std::cerr << "server: " << text << "\n";
}
