#include "MacVersion.h"

#include <cstddef>
#include <sys/sysctl.h>

namespace updraft::uds
{

std::string MacVersion::osVersion() const
{
    char buf[64] = {};

    std::size_t len = sizeof buf;
    if (sysctlbyname("kern.osproductversion", buf, &len, nullptr, 0) != 0)
    {
        return {};
    }

    SystemProbe::Segments currentSegments = SystemProbe::segments(buf);

    while (!currentSegments.empty() && currentSegments.size() < 3)
    {
        currentSegments.push_back(0); // major.minor.patch, as the OS reports it to apps
    }

    return SystemProbe::format(currentSegments);
}

} // namespace updraft::uds
