#include "updraft/os_packages/DnfFamily.h"

namespace updraft::os_packages
{

using Argv = PackageManager::Argv;

std::string DnfFamily::spec(const fleet::PackageRef& ref) const
{
    return ref.version.empty() ? ref.name : ref.name + "-" + ref.version;
}

Argv DnfFamily::install(const Refs& refs, bool downgrade) const
{
    return with({ tool(), "-y", downgrade ? "downgrade" : "install" }, refs);
}

// As apt does: what nobody needs any more stays, because nobody saw that it would go.
Argv DnfFamily::remove(const Refs& refs) const
{
    return withNames({ tool(), "-y", "--setopt=clean_requirements_on_remove=False", "remove" }, refs);
}

Argv DnfFamily::refresh() const
{
    return { tool(), "-y", "makecache" };
}

Argv DnfFamily::upgrade(const Refs& refs) const
{
    return with({ tool(), "-y", "upgrade" }, refs);
}

} // namespace updraft::os_packages
