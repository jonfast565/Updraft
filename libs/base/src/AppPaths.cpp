#include "updraft/base/AppPaths.h"

#include "updraft/base/AppFolders.h"

namespace updraft::base
{

std::string AppPaths::stateDir(Scope scope)
{
    const auto folders = AppFolders::here();

    return scope == Scope::System ? folders->systemState() : folders->userState();
}

std::string AppPaths::cacheDir(Scope scope)
{
    const auto folders = AppFolders::here();

    return scope == Scope::System ? folders->systemCache() : folders->userCache() + "/Updraft";
}

std::string AppPaths::logDir(Scope scope)
{
    const auto folders = AppFolders::here();

    return scope == Scope::System ? folders->systemLogs() : folders->userState() + "/logs";
}

std::string AppPaths::configFile(Scope scope)
{
    const auto folders = AppFolders::here();

    return scope == Scope::System ? folders->systemConfig() : folders->userConfig();
}

std::string AppPaths::databaseFile(Scope scope)
{
    return stateDir(scope) + "/state.db";
}

std::string AppPaths::ipcSocketName(Scope scope)
{
    const auto folders = AppFolders::here();

    return scope == Scope::System ? folders->systemSocket() : folders->userSocket();
}

std::string AppPaths::userDataHome()
{
    return AppFolders::here()->userData();
}

std::string AppPaths::userCacheHome()
{
    return AppFolders::here()->userCache();
}

} // namespace updraft::base
