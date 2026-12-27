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

SystemContext SystemContext::host()
{
    SystemContext c;
    c.home = base::Platform::homeDir();
    c.temp = base::Platform::tempDir();
#if defined(_WIN32)
    auto env = [](const char* n, const std::string& d)
    {
        const char* v = std::getenv(n);
        return base::Text::replaceAll(v ? std::string(v) : d, "\\",
                                      "/"); // qEnvironmentVariable: set-but-empty stays empty
    };

    c.programFiles = env("ProgramFiles(x86)", std::string("C:/Program Files (x86)"));
    c.programFiles64 = env("ProgramW6432", env("ProgramFiles", std::string("C:/Program Files")));
    c.appData = env("APPDATA", c.home + std::string("/AppData/Roaming"));
    c.localAppData = env("LOCALAPPDATA", c.home + std::string("/AppData/Local"));
    c.appDirAdmin = c.programFiles64;
    c.appDirUser = c.localAppData + std::string("/Programs");
    c.startMenuPrograms = c.appData + std::string("/Microsoft/Windows/Start Menu/Programs");
    c.programData = env("ProgramData", std::string("C:/ProgramData"));
    c.commonStartMenuPrograms = c.programData + std::string("/Microsoft/Windows/Start Menu/Programs");
#elif defined(__APPLE__)
    c.programFiles = c.programFiles64 = std::string("/Applications");
    c.appData = c.localAppData = c.home + std::string("/Library/Application Support");
    c.appDirAdmin = std::string("/Applications");
    c.appDirUser = c.home + std::string("/Applications");
    c.startMenuPrograms = c.commonStartMenuPrograms = std::string("/Applications");
    c.programData = std::string("/Library/Application Support");
#elif defined(__HAIKU__)
    c.programFiles = c.programFiles64 = c.appDirAdmin = std::string("/boot/system/non-packaged/apps");
    c.appDirUser = c.home + std::string("/config/non-packaged/apps");
    c.appData = c.localAppData = c.home + std::string("/config/settings");
    c.startMenuPrograms = c.home + std::string("/config/settings/deskbar/menu/Applications");
    c.commonStartMenuPrograms = std::string("/boot/system/non-packaged/data/deskbar/menu/Applications");
    c.programData = std::string("/boot/system/var");
#else
    c.programFiles = c.programFiles64 = std::string("/opt");
    c.appData = c.home + std::string("/.config");
    c.localAppData = c.home + std::string("/.local/share");
    c.appDirAdmin = std::string("/opt");
    c.appDirUser = c.home + std::string("/.local/opt");
    c.startMenuPrograms = c.localAppData + std::string("/applications");
    c.commonStartMenuPrograms = std::string("/usr/local/share/applications");
    c.programData = std::string("/var/lib");
#endif
    c.desktop = c.home + std::string("/Desktop");
    return c;
}

SystemContext SystemContext::sandbox(const std::string& root)
{
    SystemContext c;
    c.home = root + std::string("/home");
    c.temp = root + std::string("/tmp");
    c.programFiles = root + std::string("/programfiles");
    c.programFiles64 = root + std::string("/programfiles64");
    c.appData = c.home + std::string("/appdata");
    c.localAppData = c.home + std::string("/localappdata");
    c.desktop = c.home + std::string("/Desktop");
    c.startMenuPrograms = c.home + std::string("/startmenu");
    c.appDirAdmin = root + std::string("/appdir-admin");
    c.appDirUser = root + std::string("/appdir-user");
    c.programData = root + std::string("/programdata");
    c.commonStartMenuPrograms = c.programData + std::string("/startmenu");
    c.sysRoot = root + std::string("/sys");
    return c;
}

} // namespace updraft::uds
