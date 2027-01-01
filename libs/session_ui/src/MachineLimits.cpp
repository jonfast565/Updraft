#include "updraft/session_ui/MachineLimits.h"

#include "updraft/base/Version.h"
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

QString MachineLimits::older(const QJsonObject& machine, const QString& name, const QString& here)
{
    const auto there = base::Version::parse(machine.value(u"agent").toString().toStdString());
    const auto mine = base::Version::parse(here.toStdString());

    if (!there || !mine || *there == *mine)
    {
        return {};
    }

    const QString other = QString::fromStdString(there->toString());

    return *mine < *there
               ? tr("This console is too old for %1: it is %2, and the machine has %3. Update the console.")
                     .arg(name, here, other)
               : tr("Updraft on %1 is too old for this console: it is %2, and the console is %3. Update it there.")
                     .arg(name, other, here);
}

} // namespace updraft::fleet_ui
