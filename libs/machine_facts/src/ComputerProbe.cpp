#include "updraft/machine_facts/ComputerProbe.h"

#include "system/FactSource.h"

#include "updraft/base/OsVersion.h"
#include "updraft/base/Platform.h"
#include "updraft/machine_facts/NetworkCard.h"

namespace updraft::agent
{

ComputerDetails ComputerProbe::read()
{
    ComputerDetails details;
    details.name = base::Platform::hostName();
    details.system = base::OsVersion::prettyName();
    details.user = FactSource::here().signedIn();

    FactSource::here().board(&details);

    for (const NetworkCard& c : NetworkCard::all())
    {
        details.macs.push_back(c.mac);

        if (!c.address.empty())
        {
            details.addresses.push_back(c.address);
        }
    }

    return details;
}

} // namespace updraft::agent
