#include "WakePush.h"

#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/CommandBuilder.h"

bool WakePush::read()
{
    m_wake.macs = m_p.values("mac");

    return true;
}

updraft::fleet::BuiltCommand WakePush::build(const Frame& frame) const
{
    return updraft::fleet::CommandBuilder::buildWake(m_wake, frame.target, frame.now, frame.last, frame.minutes);
}

int WakePush::minutes() const
{
    return updraft::fleet::CommandBuilder::kWakeMinutes;
}
