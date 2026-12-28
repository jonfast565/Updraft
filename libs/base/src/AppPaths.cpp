#include "updraft/base/AppPaths.h"

#include "updraft/base/Text.h"

#include <cstdlib>
#include <filesystem>

#ifndef _WIN32
#include <pwd.h>
#include <unistd.h>
#endif

namespace updraft::base
{

namespace
{

constexpr const char* kApp = "Updraft";

std::string env(const char* name, const std::string& fallback = {})
{
    const char* v = std::getenv(name);

    return v && *v ? std::string(v) : fallback;
}

#ifndef _WIN32
// macOS: the account's home directory, whatever $HOME says (as the Foundation search paths behave); elsewhere $HOME
// first, as QDir::homePath did.
std::string home()
{
    const passwd* pw = ::getpwuid(::getuid());
    const std::string account = pw && pw->pw_dir ? pw->pw_dir : "";

#if defined(__APPLE__)
    if (!account.empty())
    {
        return account;
    }
#endif

    if (const char* h = std::getenv("HOME"); h && *h)
    {
        return h;
    }

    return account.empty() ? "/" : account;
}

// An XDG variable is used only when it holds an absolute path.
std::string xdg(const char* name, const std::string& fallback)
{
    const std::string text = env(name);

    return !text.empty() && text.front() == '/' ? text : fallback;
}
#endif

} // namespace

std::string AppPaths::slashes(std::string p)
{
    return Text::replaceAll(p, "\\", "/");
}

std::string AppPaths::systemBase()
{
#if defined(_WIN32)
    return slashes(env("ProgramData", "C:/ProgramData")) + "/" + kApp;
#elif defined(__APPLE__)
    return std::string("/Library/Application Support/") + kApp;
#elif defined(__HAIKU__)
    return "/boot/system/var/updraft";
#else
    return "/var/lib/updraft";
#endif
}

std::string AppPaths::userBase()
{
    return AppPaths::userDataHome() + "/" + kApp;
}

std::string AppPaths::userDataHome()
{
#if defined(_WIN32)
    return slashes(env("LOCALAPPDATA"));
#elif defined(__APPLE__)
    return home() + "/Library/Application Support";
#elif defined(__HAIKU__)
    return home() + "/config/settings";
#else
    return xdg("XDG_DATA_HOME", home() + "/.local/share");
#endif
}

std::string AppPaths::userCacheHome()
{
#if defined(_WIN32)
    return slashes(env("LOCALAPPDATA")) + "/cache";
#elif defined(__APPLE__)
    return home() + "/Library/Caches";
#elif defined(__HAIKU__)
    return home() + "/config/cache";
#else
    return xdg("XDG_CACHE_HOME", home() + "/.cache");
#endif
}

std::string AppPaths::stateDir(Scope scope)
{
    return scope == Scope::System ? systemBase() : userBase();
}

std::string AppPaths::cacheDir(Scope scope)
{
#if defined(__linux__)
    if (scope == Scope::System)
    {
        return "/var/cache/updraft";
    }
#elif defined(__HAIKU__)
    if (scope == Scope::System)
    {
        return "/boot/system/cache/updraft";
    }
#endif

    if (scope == Scope::User)
    {
        return userCacheHome() + "/" + kApp;
    }

    return stateDir(scope) + "/cache";
}

std::string AppPaths::logDir(Scope scope)
{
#if defined(__linux__)
    if (scope == Scope::System)
    {
        return "/var/log/updraft";
    }
#elif defined(__APPLE__)
    if (scope == Scope::System)
    {
        return std::string("/Library/Logs/") + kApp;
    }
#elif defined(__HAIKU__)
    if (scope == Scope::System)
    {
        return "/boot/system/var/log/updraft";
    }
#endif

    return stateDir(scope) + "/logs";
}

std::string AppPaths::configFile(Scope scope)
{
#if defined(__linux__)
    if (scope == Scope::System)
    {
        return "/etc/updraft/agent.json";
    }

    return xdg("XDG_CONFIG_HOME", home() + "/.config") + "/" + kApp + "/agent.json";
#elif defined(__HAIKU__)
    if (scope == Scope::System)
    {
        return "/boot/system/settings/updraft/agent.json";
    }
#endif

    return stateDir(scope) + "/agent.json";
}

std::string AppPaths::databaseFile(Scope scope)
{
    return stateDir(scope) + "/state.db";
}

std::string AppPaths::ipcSocketName(Scope scope)
{
#if defined(_WIN32)
    return scope == Scope::System ? "updraft-system" : "updraft-user-" + env("USERNAME");
#elif defined(__APPLE__)
    return scope == Scope::System ? "/var/run/updraft.sock" : userBase() + "/updraft.sock";
#elif defined(__HAIKU__)
    return (scope == Scope::System ? systemBase() : userBase()) + "/updraft.sock"; // there is no /run
#else
    if (scope == Scope::System)
    {
        return "/run/updraft.sock";
    }

    std::string rt = xdg("XDG_RUNTIME_DIR", {});

    if (rt.empty())
    {
        const std::string run = "/run/user/" + std::to_string(::getuid());
        std::error_code ec;

        rt = std::filesystem::is_directory(run, ec) ? run : userBase();
    }

    return rt + "/updraft.sock";
#endif
}

} // namespace updraft::base
