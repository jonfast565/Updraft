#include "updraft/os_packages/Zypper.h"

#include "updraft/base/Text.h"

namespace updraft::os_packages
{

using base::Text;
using Argv = PackageManager::Argv;

Argv Zypper::install(const Refs& refs, bool downgrade) const
{
    return with(downgrade ? Argv{ "zypper", "-n", "install", "--oldpackage" } : Argv{ "zypper", "-n", "install" },
                refs);
}

Argv Zypper::remove(const Refs& refs) const
{
    return withNames({ "zypper", "-n", "remove" }, refs);
}

Argv Zypper::refresh() const
{
    return { "zypper", "-n", "refresh" };
}

Argv Zypper::upgrade(const Refs& refs) const
{
    return with({ "zypper", "-n", "update" }, refs);
}

Argv Zypper::heldList() const
{
    return { "zypper", "-q", "locks" };
}

Argv Zypper::hold(const fleet::PackageRef& installed) const
{
    return { "zypper", "-n", "addlock", installed.name };
}

Argv Zypper::letGo(const std::string& name) const
{
    return { "zypper", "-n", "removelock", name };
}

std::string Zypper::heldName(const std::string& line) const
{
    const auto cells = Text::split(line, '|');
    std::int64_t number = 0;

    return cells.size() >= 3 && Text::toInt64(Text::trimmed(cells[0]), &number) ? Text::trimmed(cells[1])
                                                                                : std::string();
}

} // namespace updraft::os_packages
