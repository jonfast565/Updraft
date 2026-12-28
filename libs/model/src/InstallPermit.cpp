#include "updraft/model/InstallPermit.h"

#include <algorithm>

namespace updraft
{

std::optional<InstallPermit::No> InstallPermit::refusal(const Facts& f)
{
    const bool vendor = f.artifact.external();

    if (!vendor && !f.needed)
    {
        return std::nullopt;
    }

    if (vendor && !f.vendors)
    {
        return No
        {
            "Vendors' installers are off in this computer's settings (external_installers.enabled)",
            true
        };
    }

    if (vendor && freely(f))
    {
        return f.artifact.url.empty() || !f.server.empty()
                   ? std::nullopt
                   : std::optional<No>(No
                   {
                       "The address of its download cannot be read"
                   });
    }

    if (!f.grant)
    {
        return No
        {
            "Not allowed for this computer: " + f.missing
        };
    }

    if (f.grant->kind != Grant::Kind::Release)
    {
        return No
        {
            "It is allowed as a system package, not as a release"
        };
    }

    const std::string why = vendor ? vendorRefusal(f) : std::string();

    return why.empty() ? std::nullopt : std::optional<No>(No
    {
        why
    });
}

std::vector<std::string> InstallPermit::servers(const Facts& f)
{
    std::vector<std::string> all;

    if (f.grant && f.grant->vendor)
    {
        all = f.grant->vendor->hosts;
    }

    if (freely(f) && !f.server.empty())
    {
        all.push_back(f.server);
    }

    return all;
}

std::string InstallPermit::vendorRefusal(const Facts& f)
{
    if (!f.grant->vendor)
    {
        return "Its grant does not allow a vendor's installer";
    }

    const auto has = [](const std::vector<std::string>& all, const std::string& one)
    {
        return std::find(all.begin(), all.end(), one) != all.end();
    };

    const auto& licence = f.artifact.installer->license;
    if (licence && !has(f.grant->vendor->licenses, licence->name) && f.accepted.count(licence->name) == 0)
    {
        return "Its grant does not accept the licence " + licence->name + " (" + licence->textUrl + ")";
    }

    if (f.artifact.url.empty() || has(f.grant->vendor->hosts, f.server))
    {
        return {};
    }

    return "Its grant does not name the server " + f.server;
}

} // namespace updraft
