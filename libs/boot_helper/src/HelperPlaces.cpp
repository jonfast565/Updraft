#include "updraft/boot_helper/HelperPlaces.h"

#include "updraft/base/TrustedPath.h"
#include "updraft/ipc/Client.h"

namespace updraft::boot_helper
{

HelperPlaces HelperPlaces::ofSystem()
{
    HelperPlaces places;
#ifdef __APPLE__
    places.folder = "/Library/Application Support/Updraft Boot Helper";
    places.work = "/var/db/updraft-boot-helper";
    places.serviceFile = "/Library/LaunchDaemons/com.updraft.boot-helper.plist";
    places.logFile = "/var/log/updraft-boot-helper.log";
#else
    places.folder = "/opt/updraft-boot-helper";
    places.work = "/var/lib/updraft-boot-helper";
    places.serviceFile = "/etc/systemd/system/updraft-boot-helper.service";
#endif
    places.socket = ipc::Client::bootHelperName();

    return places;
}

bool HelperPlaces::changeable(const std::string& path) const
{
    return !(safe ? safe(path) : base::TrustedPath::onlyAdministratorsChange(path));
}

} // namespace updraft::boot_helper
