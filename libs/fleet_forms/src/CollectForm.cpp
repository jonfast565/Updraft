#include "updraft/fleet_forms/CollectForm.h"

#include "updraft/base/Version.h"
#include "updraft/base/VersionRange.h"
#include "updraft/qt_convert/QtText.h"
#include "updraft/qt_convert/QtTime.h"

#include <QLocale>

namespace updraft::fleet_ui
{

CollectForm::CollectForm(QObject* parent)
    : SendForm(parent),
      m_lists(
          [](const QString& n)
          {
              return fleet::Collect::validName(n.toStdString()) ? QString()
                                                                : tr("“%1” is not the name of a list.").arg(n);
          }),
      m_vms(
          [](const QString& n)
          {
              return fleet::Vms::validName(n.toStdString()) ? QString() : tr("“%1” is not the name of a VM.").arg(n);
          })
{
    for (PickModel* m : { &m_lists, &m_vms })
    {
        connect(m, &PickModel::changed, this, &CollectForm::changed);
    }
}

void CollectForm::setMachines(const QJsonArray& machines)
{
    m_lists.offer(PushPlanner::factWords(machines, QStringLiteral("collect.lists")));
    m_vms.offer(PushPlanner::factKeys(machines, QStringLiteral("vm."), { QString() }));
}

void CollectForm::begin()
{
    m_lists.choose({});
    m_vms.choose({});
}

fleet::Collect CollectForm::collect() const
{
    fleet::Collect collect;
    collect.names = QtText::toStd(m_lists.chosen());
    collect.vms = QtText::toStd(m_vms.chosen());

    return collect;
}

QString CollectForm::problem() const
{
    const int n = m_lists.count() + m_vms.count();

    if (n == 0)
    {
        return tr("Choose what to collect.");
    }

    return n > int(fleet::Collect::kMaxNames) ? tr("At most %1 at a time.").arg(fleet::Collect::kMaxNames) : QString();
}

QString CollectForm::sentence() const
{
    return tr("Collect %1").arg(QString::fromStdString(collect().describe()));
}

QString CollectForm::takenBy() const
{
    return tr(
        "Only machines whose owner turned collect on and listed these names take it. The files are encrypted for the key you approve with: the fleet server cannot read them, and you need that key to save them.");
}

// Only of a machine that says which lists it has; one that doesn't say may still have them.
QString CollectForm::refusal(const QJsonObject& machine) const
{
    const QJsonValue said = machine.value(u"facts")[u"collect.lists"];

    if (!said.isString() || m_lists.count() == 0)
    {
        return {};
    }

    const QStringList has = PushPlanner::factWords(QJsonArray{ machine }, QStringLiteral("collect.lists"));

    const auto room = [&](const QString& name)
    {
        return said.toString().size() + name.size() + 1 <= 120;
    }; // a long answer was cut: then who knows

    for (const QString& name : m_lists.chosen())
    {
        if (!has.contains(name) && room(name))
        {
            return tr("Has no list “%1”").arg(name);
        }
    }

    return {};
}

BuiltCommand CollectForm::build(const Order& o) const
{
    return fleet::CommandBuilder::buildCollect(collect(), o.target, QtTime::toStd(o.now), o.lastSerial, o.minutes);
}

} // namespace updraft::fleet_ui
