#include "FilesVerb.h"

#include "BundleCommand.h"
#include "fleet/FleetApi.h"
#include "fleet/ParcelFiles.h"

#include <string>

int FilesVerb::run() const
{
    const auto fetch = [this](const std::string& path, std::string* why)
    {
        return FleetApi::call(m_p.value("server"), FleetApi::tokenFor(m_p.value("server")), "GET", path, {}, why);
    };

    if (!m_p.isSet("command"))
    {
        return BundleCommand::save(m_p, fetch); // it says what is missing
    }

    std::string why;
    const auto parcels = m_admin.call("GET", "/admin/files/" + m_p.value("command"), {}, &why);

    return parcels && (*parcels)["parcels"].size() > 0 ? ParcelFiles(m_p, m_admin).save((*parcels)["parcels"])
                                                       : BundleCommand::save(m_p, fetch);
}
