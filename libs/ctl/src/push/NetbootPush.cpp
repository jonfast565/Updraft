#include "NetbootPush.h"

#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/ProfilesFile.h"

#include <string>

bool NetbootPush::read()
{
    std::string why;

    if (!m_p.isSet("profiles"))
    {
        return wrong("netboot needs --profiles FILE (updraftctl fleet netboot example --kind debian --dir D)");
    }

    if (updraft::fleet::ProfilesFile::read(m_p.value("profiles"), &m_netboot, &why))
    {
        return true;
    }

    return wrong("--profiles: " + why);
}

updraft::fleet::BuiltCommand NetbootPush::build(const Frame& frame) const
{
    return updraft::fleet::CommandBuilder::buildNetboot(m_netboot, frame.target, frame.now, frame.last, frame.minutes);
}
