#include "updraft/session_ui/MachineLimits.h"

#include "updraft/fleet/Abilities.h"
#include "updraft/qt_convert/QtJson.h"

namespace updraft::fleet_ui
{

using fleet::Abilities;

QString MachineLimits::why(const QJsonObject& machine, fleet::CommandAction a)
{
    const auto lacks = Abilities::read(QtJson::fromQt(machine.value(u"lacks").toObject())).lacks(a);

    if (!lacks)
    {
        return {};
    }

    switch (*lacks)
    {
    case Abilities::Why::OldSystem:
        return tr("Its system is too old for this.");
    case Abilities::Why::System:
        return tr("Not possible with its system.");
    case Abilities::Why::NoScreen:
        return tr("Its screen can't be shared. On Linux, run the script template “Prepare a Linux desktop for remote "
                  "control” there.");
    case Abilities::Why::NoWindow:
        return tr("The Updraft window isn't installed there.");
    case Abilities::Why::NoManager:
        return tr("It has no package manager that Updraft knows.");
    }

    return {};
}

} // namespace updraft::fleet_ui
