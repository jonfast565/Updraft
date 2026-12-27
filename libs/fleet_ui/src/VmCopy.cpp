#include "updraft/fleet_ui/VmCopy.h"
#include "updraft/qt_convert/QtText.h"
#include "updraft/fleet_ui/RecordForm.h"
#include "updraft/fleet_ui/VmFacts.h"

#include <algorithm>

namespace updraft::fleet_ui
{

QString VmCopy::whyNot(const QJsonObject& facts, const QString& original)
{
    if (original.isEmpty())
    {
        return tr("Tick one virtual machine.");
    }

    // Only what a guest can't change itself: one that was "started" may have shut down since, and the agent looks.
    if (facts.value(QStringLiteral("vm.") + original).toString() == u"suspended")
    {
        return tr("It is suspended: resume it and shut it down.");
    }

    if (VmFacts::hypervisorOf(facts, original).isEmpty())
    {
        return tr("Its agent hasn't said which hypervisor it is on.");
    }

    return VmFacts::words(facts, QStringLiteral("vms.networks")).isEmpty()
               ? tr("The owner of this host named no network.")
               : QString();
}

// The only network there is needs no choosing; of several, which one the original is on is not known.
void VmCopy::begin(const QJsonObject& facts, const QString& original)
{
    m_original = original;
    m_hypervisor = VmFacts::hypervisorOf(facts, original);
    m_networks = VmFacts::words(facts, QStringLiteral("vms.networks"));
    m_network = m_networks.size() == 1 ? m_networks.first() : QString();
    m_taken.clear();

    for (const auto& vm : VmFacts::vmsOf(facts))
    {
        m_taken << vm.name;
    }

    m_name = RecordForm::nextName(original, m_taken);
    m_count = 1;
    m_start = true;
    emit changed();
}

void VmCopy::setName(const QString& name)
{
    m_name = name.trimmed().toLower();
    emit changed();
}

void VmCopy::setCount(int count)
{
    m_count = std::clamp(count, 1, kMost);
    emit changed();
}

void VmCopy::setNetwork(const QString& network)
{
    m_network = network;
    emit changed();
}

void VmCopy::setStart(bool start)
{
    m_start = start;
    emit changed();
}

QStringList VmCopy::names() const
{
    QStringList out{ m_name }, taken = m_taken;

    while (out.size() < m_count && !m_name.isEmpty())
    {
        taken << out.last();
        out << RecordForm::nextName(out.last(), taken);
    }

    return out;
}

QString VmCopy::nameProblem() const
{
    if (m_name.isEmpty())
    {
        return tr("Give it a name.");
    }

    if (m_taken.contains(m_name))
    {
        return tr("There is one with this name.");
    }

    const QStringList all = names();
    const bool good = std::all_of(all.begin(), all.end(),
                                  [](const QString& n)
                                  {
                                      return fleet::Vms::validName(n.toStdString());
                                  });
    return good ? QString() : tr("At most 40 lower-case letters, digits and dashes, starting with a letter.");
}

QString VmCopy::made() const
{
    return m_count > 1 && nameProblem().isEmpty() ? tr("Makes %1.").arg(names().join(QStringLiteral(", "))) : QString();
}

fleet::Vms VmCopy::vms() const
{
    return fleet::Vms::copies(m_original.toStdString(), m_hypervisor.toStdString(), QtText::toStd(names()),
                              m_network.toStdString(), m_start);
}

} // namespace updraft::fleet_ui
