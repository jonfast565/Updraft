#include "updraft/os_packages/PackageManagers.h"

#include "updraft/os_packages/Apt.h"
#include "updraft/os_packages/Brew.h"
#include "updraft/os_packages/Dnf.h"
#include "updraft/os_packages/Pkgman.h"
#include "updraft/os_packages/Winget.h"
#include "updraft/os_packages/Yum.h"
#include "updraft/os_packages/Zypper.h"

namespace updraft::os_packages
{

const std::vector<const PackageManager*>& PackageManagers::all()
{
    static const Apt apt;
    static const Dnf dnf;
    static const Zypper zypper;
    static const Yum yum;
    static const Brew brew;
    static const Winget winget;
    static const Pkgman pkgman;
    static const std::vector<const PackageManager*> list = { &apt, &dnf, &zypper, &yum, &brew, &winget, &pkgman };

    return list;
}

const PackageManager* PackageManagers::named(std::string_view name)
{
    for (const PackageManager* manager : all())
    {
        if (manager->name() == name)
        {
            return manager;
        }
    }

    return nullptr;
}

bool PackageManagers::here(const PackageManager& manager, const std::vector<std::string>& dirs)
{
    return !PackageManager::find(manager.tool(), manager.folders(dirs)).empty();
}

const PackageManager* PackageManagers::detect(const std::string& choice, const std::vector<std::string>& dirs)
{
    if (choice != "auto")
    {
        const PackageManager* manager = named(choice);

        return manager && here(*manager, dirs) ? manager : nullptr;
    }

    for (const PackageManager* manager : all())
    {
        if (here(*manager, dirs))
        {
            return manager;
        }
    }

    return nullptr;
}

} // namespace updraft::os_packages
