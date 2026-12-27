#include "updraft/boot_helper/HelperPlaces.h"

#include "updraft/base/TrustedPath.h"
#include "updraft/ipc/Client.h"

namespace updraft::boot_helper
{

HelperPlaces HelperPlaces::ofSystem()
{
    HelperPlaces p;
#ifdef __APPLE__
    p.folder = "/Library/Application Support/Updraft Boot Helper";
    p.work = "/var/db/updraft-boot-helper";
    p.serviceFile = "/Library/LaunchDaemons/com.updraft.boot-helper.plist";
    p.logFile = "/var/log/updraft-boot-helper.log";
#else
    p.folder = "/opt/updraft-boot-helper";
    p.work = "/var/lib/updraft-boot-helper";
    p.serviceFile = "/etc/systemd/system/updraft-boot-helper.service";
#endif
    p.socket = ipc::Client::bootHelperName();
    return p;
}

bool HelperPlaces::changeable(const std::string& path) const
{
    return !(safe ? safe(path) : base::TrustedPath::onlyAdministratorsChange(path));
}

} // namespace updraft::boot_helper
