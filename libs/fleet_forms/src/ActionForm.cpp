#include "updraft/fleet_forms/ActionForm.h"

#include "updraft/base/Version.h"
#include "updraft/base/VersionRange.h"
#include "updraft/qt_convert/QtVersion.h"

#include <QLocale>

namespace updraft::fleet_ui
{

using fleet::CommandAction;

void ActionForm::setMachines(const QJsonArray& machines)
{
    m_machines = machines;

    if (m_product.isEmpty() && products().size() == 1)
    {
        m_product = products().first();
    }

    emit changed();
}

void ActionForm::begin()
{
    m_product.clear();
    m_version.clear();
    m_license.clear();
    m_anyTime = false;
    setMachines(m_machines);
}

QStringList ActionForm::products() const
{
    QStringList known = PushPlanner::products(m_machines);

    if (!m_product.isEmpty() && !known.contains(m_product))
    {
        known << m_product;
    }

    return known;
}

void ActionForm::setProduct(const QString& p)
{
    if (p == m_product)
    {
        return;
    }

    m_product = p;
    m_version.clear(); // it belonged to the other one
    emit changed();
}

void ActionForm::setVersion(const QString& v)
{
    m_version = v.trimmed();
    emit changed();
}

void ActionForm::setAnyTime(bool on)
{
    m_anyTime = on;
    emit changed();
}

void ActionForm::setLicense(const QString& l)
{
    m_license = l.trimmed();
    emit changed();
}

QString ActionForm::versionProblem() const
{
    return !takesVersion() || m_version.isEmpty() || QtVersion::parse(m_version) ? QString()
                                                                                 : tr("A version looks like 2.1.0.");
}

QString ActionForm::problem() const
{
    if (takesProduct() && m_product.isEmpty())
    {
        return tr("Choose a product.");
    }

    if (takesVersion() && m_version.isEmpty())
    {
        return tr("Choose a version.");
    }

    return versionProblem();
}

QString ActionForm::sentence() const
{
    switch (action())
    {
    case CommandAction::Install:
        return tr("Install %1 %2").arg(m_product, m_version);
    case CommandAction::Rollback:
        return tr("Roll %1 back to its previous version").arg(m_product);
    case CommandAction::Uninstall:
        return tr("Remove %1").arg(m_product);
    case CommandAction::Pause:
        return tr("Pause updates");
    case CommandAction::Resume:
        return tr("Resume updates");
    case CommandAction::Restart:
        return tr("Restart");
    default:
        return tr("Check for updates");
    }
}

QString ActionForm::takenBy() const
{
    if (action() == CommandAction::Install)
    {
        return tr("An install whose health check fails is rolled back.");
    }

    if (action() == CommandAction::Uninstall)
    {
        return tr(
            "Its own uninstaller removes it. A machine refuses when it has no way to do that by itself. Software that is assigned as required comes back.");
    }

    if (action() != CommandAction::Restart)
    {
        return {};
    }

    return tr(
        "Only machines whose owner turned restart on take it. The owner's settings say when it may happen and how long the person at the machine can put it off; "
        "they are warned first. The command is applied once the machine has started again.");
}

QStringList ActionForm::cautions() const
{
    return takesVersion() && m_anyTime ? QStringList{ tr("Installs outside the maintenance window too.") }
                                       : QStringList();
}

QStringList ActionForm::losses() const
{
    if (action() == CommandAction::Restart)
    {
        return { tr("Unsaved work on these machines can be lost.") };
    }

    if (action() == CommandAction::Uninstall && !m_product.isEmpty())
    {
        return { tr("%1 is removed from these machines, with whatever its uninstaller deletes.").arg(m_product) };
    }

    return {};
}

QString ActionForm::refusal(const QJsonObject& machine) const
{
    if (!takesProduct())
    {
        return {};
    }

    for (const QJsonValue& v : machine.value(u"products").toArray())
    {
        if (v[u"product"].toString() != m_product)
        {
            continue;
        }

        const QString installed = v[u"installed"].toString();

        if (action() == CommandAction::Uninstall && installed.isEmpty())
        {
            return tr("Not installed");
        }

        const auto want = QtVersion::parse(m_version);
        const auto have = QtVersion::parse(installed);

        return takesVersion() && want && have && *want == *have ? tr("Already on %1").arg(m_version) : QString();
    }

    return tr("Doesn't run %1").arg(m_product);
}

BuiltCommand ActionForm::build(const Order& o) const
{
    return PushPlanner::build(action(), m_product, m_version, o.target, m_anyTime, o.now, o.lastSerial, o.minutes,
                              m_license);
}

} // namespace updraft::fleet_ui
