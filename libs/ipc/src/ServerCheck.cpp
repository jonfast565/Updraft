#include "updraft/ipc/ServerCheck.h"

#include "updraft/base/AppPaths.h"
#include "updraft/ipc/Client.h"

#ifndef _WIN32
#include <sys/stat.h>
#endif

namespace updraft::ipc
{

bool ServerCheck::isSystemName(const std::string& name)
{
    const std::string system = base::AppPaths::ipcSocketName(base::AppPaths::Scope::System);

    return name == system || name == Client::deskName(system) || name == Client::restartName(system) ||
           name == Client::portalName(system) || name == Client::messagesName(system) ||
           name == Client::settingsName(system);
}

bool ServerCheck::isSystemAgent(const std::string& name, const Peer& server)
{
    if (!server.known || !server.admin || !isSystemName(name))
    {
        return false;
    }

#ifndef _WIN32
    struct stat st{};

    return ::lstat(Client::socketPath(name).c_str(), &st) == 0 && S_ISSOCK(st.st_mode) && st.st_uid == 0;
#else
    return true;
#endif
}

std::string ServerCheck::refusal(const std::string& name, const Peer& server)
{
    if (!server.known)
    {
        return "refused: the program answering on " + name + " could not be identified";
    }

    if (server.admin)
    {
        return {}; // the system can do anything here anyway
    }

    if (isSystemName(name) || name == Client::bootHelperName())
    {
        return "refused: " + name + " is not served by the system";
    }

    return server.sameUser ? std::string() : "refused: " + name + " is served by another user";
}

#ifdef _WIN32
std::string ServerCheck::nameProblem(const std::string&)
{
    return {};
} // pipes have no folder
#else
std::string ServerCheck::nameProblem(const std::string& name)
{
    if (!name.empty() && name.front() == '/')
    {
        return {};
    }

    const std::string path = Client::socketPath(name);
    const std::string dir = path.substr(0, path.find_last_of('/') + 1);

    struct stat st{};
    if (::stat(dir.c_str(), &st) != 0 || !(st.st_mode & S_IWOTH))
    {
        return {};
    }

    return "ipc_name \"" + name + "\" would be in " + dir +
           ", where every user can make files: give an absolute path in a folder of the agent's own";
}
#endif

} // namespace updraft::ipc
