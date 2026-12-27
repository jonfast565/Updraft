#include "updraft/setup_ui/SetupWords.h"

#include "updraft/setup_ui/Mode.h"

#include "updraft/qt_convert/QtText.h"

#include <QDir>
#include <QObject>

namespace updraft::setup_ui
{

QString SetupWords::product() const
{
    return q(m_session->program().name);
}

QString SetupWords::place() const
{
    return QDir::toNativeSeparators(q(m_session->installDir()));
}

QString SetupWords::bytes(qint64 n)
{
    return n < 0 ? QObject::tr("unknown") : QtText::bytesIec(double(n));
}

QString SetupWords::window() const
{
    return (m_mode == Mode::Uninstall ? QObject::tr("%1 Uninstall") : QObject::tr("%1 Setup")).arg(product());
}

QString SetupWords::headline() const
{
    switch (m_mode)
    {
    case Mode::Uninstall:
        return QObject::tr("Uninstall %1").arg(product());
    case Mode::Modify:
        return QObject::tr("Change %1").arg(product());
    case Mode::Repair:
        return QObject::tr("Repair %1").arg(product());
    case Mode::Install:
        break;
    }

    return QObject::tr("Install %1").arg(product());
}

QString SetupWords::intro() const
{
    const QString version = q(m_session->program().version);

    switch (m_mode)
    {
    case Mode::Uninstall:
        return QObject::tr("This removes %1 from your computer.").arg(product());
    case Mode::Modify:
        return QObject::tr("Add or remove components of %1 %2, installed in %3.").arg(product(), version, place());
    case Mode::Repair:
        return QObject::tr("This replaces missing or damaged files of %1 %2 in %3.").arg(product(), version, place());
    case Mode::Install:
        break;
    }

    return QObject::tr("Version %2 of %1 will be installed.").arg(product(), version);
}

QString SetupWords::advice() const
{
    return m_mode == Mode::Uninstall ? QObject::tr("Close %1 if it is running.").arg(product())
                                     : QObject::tr("Close other programs first.");
}

QString SetupWords::sections() const
{
    return (m_mode == Mode::Modify ? QObject::tr("Check what %1 should have; unchecked components are removed.")
                                   : QObject::tr("Choose which parts of %1 to install."))
        .arg(product());
}

QString SetupWords::verb() const
{
    switch (m_mode)
    {
    case Mode::Uninstall:
        return QObject::tr("Remove");
    case Mode::Modify:
        return QObject::tr("Change");
    case Mode::Repair:
        return QObject::tr("Repair");
    case Mode::Install:
        break;
    }

    return QObject::tr("Install");
}

QString SetupWords::running() const
{
    switch (m_mode)
    {
    case Mode::Uninstall:
        return QObject::tr("Removing");
    case Mode::Modify:
        return QObject::tr("Changing");
    case Mode::Repair:
        return QObject::tr("Repairing");
    case Mode::Install:
        break;
    }

    return QObject::tr("Installing");
}

QString SetupWords::wait() const
{
    switch (m_mode)
    {
    case Mode::Uninstall:
        return QObject::tr("Please wait while %1 is removed.").arg(product());
    case Mode::Modify:
        return QObject::tr("Please wait while %1 is changed.").arg(product());
    case Mode::Repair:
        return QObject::tr("Please wait while %1 is repaired.").arg(product());
    case Mode::Install:
        break;
    }

    return QObject::tr("Please wait while %1 is installed.").arg(product());
}

QString SetupWords::outcome(bool ok) const
{
    switch (m_mode)
    {
    case Mode::Uninstall:
        return ok ? QObject::tr("Removed") : QObject::tr("Not removed");
    case Mode::Modify:
        return ok ? QObject::tr("Changed") : QObject::tr("Not changed");
    case Mode::Repair:
        return ok ? QObject::tr("Repaired") : QObject::tr("Not repaired");
    case Mode::Install:
        break;
    }

    return ok ? QObject::tr("Installed") : QObject::tr("Not installed");
}

QString SetupWords::stopQuestion() const
{
    switch (m_mode)
    {
    case Mode::Uninstall:
        return QObject::tr("Stop removing %1?").arg(product());
    case Mode::Modify:
        return QObject::tr("Stop changing %1?").arg(product());
    case Mode::Repair:
        return QObject::tr("Stop repairing %1?").arg(product());
    case Mode::Install:
        break;
    }

    return QObject::tr("Stop installing %1?").arg(product());
}

} // namespace updraft::setup_ui
