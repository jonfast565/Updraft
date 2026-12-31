#include "FilesVerb.h"

#include "BundleCommand.h"
#include "fleet/FleetApi.h"

#include <string>

int FilesVerb::run() const
{
    const auto fetch = [this](const std::string& path, std::string* why)
    {
        return FleetApi::call(m_p.value("server"), FleetApi::tokenFor(m_p.value("server")), "GET", path, {}, why);
    };

    return BundleCommand::save(m_p, fetch);
}
