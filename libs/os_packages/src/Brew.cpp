#include "updraft/os_packages/Brew.h"

#include "updraft/base/Text.h"

namespace updraft::os_packages
{

using base::Text;
using Argv = PackageManager::Argv;

std::vector<std::string> Brew::ownFolders() const
{
#ifdef _WIN32
    return {};
#else
    return { "/opt/homebrew/bin", "/usr/local/bin", "/home/linuxbrew/.linuxbrew/bin", "/usr/bin", "/bin" };
#endif
}

base::Environment Brew::environment() const
{
    base::Environment env = PackageManager::environment();

    env.insert("HOMEBREW_NO_AUTO_UPDATE", "1");
    return env;
}

Argv Brew::install(const Refs& refs, bool) const
{
    return with({ "brew", "install" }, refs);
}

Argv Brew::remove(const Refs& refs) const
{
    return withNames({ "brew", "uninstall" }, refs);
}

Argv Brew::refresh() const
{
    return { "brew", "update" };
}

Argv Brew::upgrade(const Refs& refs) const
{
    return with({ "brew", "upgrade", "--formula" }, refs);
}

Argv Brew::query(const std::string& name) const
{
    return { "brew", "list", "--versions", name };
}

// "cowsay 3.04_1", the newest last
std::optional<std::string> Brew::versionFrom(const std::string& output, int exitCode, const std::string&) const
{
    const std::string out = Text::trimmed(output);
    const std::size_t space = out.find_last_of(' ');

    return exitCode != 0 || space == std::string::npos ? std::string() : out.substr(space + 1);
}

} // namespace updraft::os_packages
