#include "PackagesPush.h"

#include "PackagesOption.h"
#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/CommandBuilder.h"

#include <string>

bool PackagesPush::read()
{
    std::string why;

    if (PackagesOption::read(m_p, &m_packages, &why))
    {
        return true;
    }

    return wrong("packages: " + why);
}

updraft::fleet::BuiltCommand PackagesPush::build(const Frame& frame) const
{
    return updraft::fleet::CommandBuilder::buildPackages(m_packages, frame.target, frame.now, frame.last,
                                                         frame.minutes);
}
