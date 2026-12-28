#include "updraft/uds/SystemContext.h"

#include "updraft/base/Platform.h"
#include "updraft/base/Text.h"

#include <cstdlib>

namespace updraft::uds
{

std::span<const SystemContext::Field> SystemContext::fields()
{
    static constexpr Field all[] =
    {
        {
            "home",
            &SystemContext::home
        },
        {
            "temp",
            &SystemContext::temp
        },
        {
            "programFiles",
            &SystemContext::programFiles
        },
        {
            "programFiles64",
            &SystemContext::programFiles64
        },
        {
            "appData",
            &SystemContext::appData
        },
        {
            "localAppData",
            &SystemContext::localAppData
        },
        {
            "desktop",
            &SystemContext::desktop
        },
        {
            "startMenuPrograms",
            &SystemContext::startMenuPrograms
        },
        {
            "commonStartMenuPrograms",
            &SystemContext::commonStartMenuPrograms
        },
        {
            "appDirAdmin",
            &SystemContext::appDirAdmin
        },
        {
            "appDirUser",
            &SystemContext::appDirUser
        },
        {
            "programData",
            &SystemContext::programData
        },
        {
            "sysRoot",
            &SystemContext::sysRoot
        },
    };

    // a new member must be listed above too
    static_assert(sizeof(SystemContext) == std::size(all) * sizeof(std::string));
    return all;
}

void SystemContext::placeFolders(SystemContext& context)
{
#if defined(_WIN32)
    auto env = [](const char* n, const std::string& d)
    {
        const char* v = std::getenv(n);

        return base::Text::replaceAll(v ? std::string(v) : d, "\\",
                                      "/"); // qEnvironmentVariable: set-but-empty stays empty
    };

    context.programFiles = env("ProgramFiles(x86)", std::string("C:/Program Files (x86)"));
    context.programFiles64 = env("ProgramW6432", env("ProgramFiles", std::string("C:/Program Files")));
    context.appData = env("APPDATA", context.home + std::string("/AppData/Roaming"));
    context.localAppData = env("LOCALAPPDATA", context.home + std::string("/AppData/Local"));
    context.appDirAdmin = context.programFiles64;
    context.appDirUser = context.localAppData + std::string("/Programs");
    context.startMenuPrograms = context.appData + std::string("/Microsoft/Windows/Start Menu/Programs");
    context.programData = env("ProgramData", std::string("C:/ProgramData"));
    context.commonStartMenuPrograms = context.programData + std::string("/Microsoft/Windows/Start Menu/Programs");
#elif defined(__APPLE__)
    context.programFiles = context.programFiles64 = std::string("/Applications");
    context.appData = context.localAppData = context.home + std::string("/Library/Application Support");
    context.appDirAdmin = std::string("/Applications");
    context.appDirUser = context.home + std::string("/Applications");
    context.startMenuPrograms = context.commonStartMenuPrograms = std::string("/Applications");
    context.programData = std::string("/Library/Application Support");
#elif defined(__HAIKU__)
    context.programFiles = context.programFiles64 = context.appDirAdmin = std::string("/boot/system/non-packaged/apps");
    context.appDirUser = context.home + std::string("/config/non-packaged/apps");
    context.appData = context.localAppData = context.home + std::string("/config/settings");
    context.startMenuPrograms = context.home + std::string("/config/settings/deskbar/menu/Applications");
    context.commonStartMenuPrograms = std::string("/boot/system/non-packaged/data/deskbar/menu/Applications");
    context.programData = std::string("/boot/system/var");
#else
    context.programFiles = context.programFiles64 = std::string("/opt");
    context.appData = context.home + std::string("/.config");
    context.localAppData = context.home + std::string("/.local/share");
    context.appDirAdmin = std::string("/opt");
    context.appDirUser = context.home + std::string("/.local/opt");
    context.startMenuPrograms = context.localAppData + std::string("/applications");
    context.commonStartMenuPrograms = std::string("/usr/local/share/applications");
    context.programData = std::string("/var/lib");
#endif
}

SystemContext SystemContext::host()
{
    SystemContext context;
    context.home = base::Platform::homeDir();
    context.temp = base::Platform::tempDir();

    placeFolders(context);
    context.desktop = context.home + std::string("/Desktop");
    return context;
}

SystemContext SystemContext::sandbox(const std::string& root)
{
    SystemContext context;
    context.home = root + std::string("/home");
    context.temp = root + std::string("/tmp");
    context.programFiles = root + std::string("/programfiles");
    context.programFiles64 = root + std::string("/programfiles64");
    context.appData = context.home + std::string("/appdata");
    context.localAppData = context.home + std::string("/localappdata");
    context.desktop = context.home + std::string("/Desktop");
    context.startMenuPrograms = context.home + std::string("/startmenu");
    context.appDirAdmin = root + std::string("/appdir-admin");
    context.appDirUser = root + std::string("/appdir-user");
    context.programData = root + std::string("/programdata");
    context.commonStartMenuPrograms = context.programData + std::string("/startmenu");
    context.sysRoot = root + std::string("/sys");

    return context;
}

} // namespace updraft::uds
