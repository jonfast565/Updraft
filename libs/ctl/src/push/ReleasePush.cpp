#include "ReleasePush.h"

#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/CommandBuilder.h"

updraft::fleet::BuiltCommand ReleasePush::build(const Frame& frame) const
{
    return updraft::fleet::CommandBuilder::build(m_action, m_p.value("product"), m_p.value("version"), frame.target,
                                                 m_p.isSet("override-window"), frame.now, frame.last, frame.minutes,
                                                 m_p.value("accept-license"));
}

bool ReleasePush::hasOutput() const
{
    using updraft::fleet::CommandAction;

    return m_action != CommandAction::CheckNow && m_action != CommandAction::Pause && m_action != CommandAction::Resume;
}
