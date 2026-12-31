#include "LinuxFolders.h"

#include <string>

namespace updraft::base
{

std::string LinuxFolders::userConfig() const
{
    return xdg("XDG_CONFIG_HOME", home() + "/.config") + "/" + kProgram + "/agent.json";
}

std::string LinuxFolders::userSocket() const
{
    const std::string run = "/run/user/" + std::to_string(account().user);
    const std::string own = xdg("XDG_RUNTIME_DIR", {});

    return (!own.empty() ? own : account().isFolder(run) ? run : userState()) + "/updraft.sock";
}

// An XDG variable is used only when it holds an absolute path.
std::string LinuxFolders::xdg(const std::string& name, const std::string& fallback) const
{
    const std::string text = variable(name);

    return text.starts_with('/') ? text : fallback;
}

} // namespace updraft::base
