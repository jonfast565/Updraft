#include "updraft/agent/OwnFile.h"

#include "updraft/agent/CentralSettings.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/ipc/Client.h"
#include "updraft/model/SettingsKeeper.h"
#include "updraft/settings/OwnSettings.h"

#include <iostream>

#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace updraft::agent
{

using base::Fs;
using base::Json;
using settings::OwnSettings;

std::string OwnFile::write(const std::string& file, std::string_view text)
{
    std::string why;
#ifndef _WIN32
    struct stat before{};
    const bool there = ::stat(file.c_str(), &before) == 0;
#endif

    if (!Fs::writeFileAtomic(file, text, Fs::Access::KeepOrPrivate, &why))
    {
        return why;
    }

#ifndef _WIN32
    // A new file has this process's group, and an agent that isn't root may have read the old one by its group.
    if (there && before.st_gid != ::getegid() && ::chown(file.c_str(), uid_t(-1), before.st_gid) != 0)
    {
        return "the settings are written, but the group of " + file + " is not as it was";
    }
#endif

    return {};
}

std::string OwnFile::without(const std::string& file, const std::string& key)
{
    std::string why;
    const auto text = Fs::readFile(file, CentralSettings::kMaxOwn, &why);
    const auto parsed = text ? Json::parse(*text, &why) : std::nullopt;

    if (!parsed || !parsed->contains(key))
    {
        return why;
    }

    Json::Object rest = parsed->object();

    rest.erase(key);
    return write(file, Json(std::move(rest)).dump(2) + "\n");
}

std::string OwnFile::change(const std::string& file, const Edit& edit, bool writes)
{
    std::string why;

    if (writes && !base::TrustedPath::isTrusted(file, &why))
    {
        return "unsafe config file: " + why;
    }

    const auto text = Fs::readFile(file, CentralSettings::kMaxOwn, &why);

    if (!text)
    {
        return "cannot read " + file + ": " + why;
    }

    const Json own = Json::parse(*text).value_or(Json());
    const std::string state =
        own["state_dir"].isString()
            ? own["state_dir"].asString()
            : base::AppPaths::stateDir(own["scope"].asString() == "user" ? Scope::User : Scope::System);
    const auto fleet =
        SettingsKeeper::parse(Fs::readFile(state + CentralSettings::kFile, CentralSettings::kMaxOwn).value_or(""));

    const auto isValidFile = [](const Json& c, std::string* w)
    {
        return AgentConfig::fromJson(c.dump(), w).has_value();
    };

    const auto next = OwnSettings::apply(*text, fleet, edit, { isValidFile }, &why);

    if (!next)
    {
        return why;
    }

    return writes ? write(file, *next) : std::string();
}

int OwnFile::run(const std::string& configFile, const std::string& changes, const std::string& sha256)
{
    const auto refuse = [](const std::string& why, int code = Refused)
    {
        std::cout << why << std::endl;
        return code;
    };

    std::string why;
    const auto text = Fs::readFile(changes, Edit::kMaxBytes, &why);

    if (!text)
    {
        return refuse("cannot read the changes: " + why);
    }

    if (base::Crypto::sha256Hex(*text) != sha256)
    {
        return refuse("the changes are not the ones that were made in the window");
    }

    const auto edit = Edit::parse(*text, &why);

    if (!edit)
    {
        return refuse(why);
    }

    const auto now = Fs::readFile(configFile, CentralSettings::kMaxOwn);
    const auto own = now ? Json::parse(*now) : std::nullopt;
    if (own && OwnSettings::version(*own) != edit->base)
    {
        return refuse("the settings were changed meanwhile: look at them again", Stale);
    }

    if (why = apply(configFile, *edit); !why.empty())
    {
        return refuse(why);
    }

    tell(configFile);
    return Done;
}

bool OwnFile::tell(const std::string& configFile)
{
    const auto text = Fs::readFile(configFile, CentralSettings::kMaxOwn);
    const Json own = Json::parse(text.value_or("")).value_or(Json());
    const Scope scope = own["scope"].asString() == "user" ? Scope::User : Scope::System;
    ipc::Client client;
    std::string why;

    return client.connect(own["ipc_name"].isString() ? own["ipc_name"].asString()
                                                     : base::AppPaths::ipcSocketName(scope),
                          3000, &why) &&
           client.call("settingsChanged").error.empty();
}

} // namespace updraft::agent
