#include "updraft/fleet_ui/MachineVms.h"

#include "updraft/console_core/ConsoleCore.h"

#include "updraft/console_core/MachineOrders.h"
#include "updraft/quick_style/IconItem.h"

#include <QDateTime>

#include <algorithm>

namespace updraft::fleet_ui
{

MachineVms::MachineVms(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_rows({ "name", "line", "ticked" }),
      m_snapshots({ "name", "line", "ticked" }),
      m_pools(core)
{}

const QList<MachineVms::Act>& MachineVms::all()
{
    using A = VmFacts::Allowed;

    static const QList<Act> acts
    {
        {
            Op::Start,
            QT_TR_NOOP("Start"),
            &A::start,
            false,
            quick_style::IconItem::Play
        },
        {
            Op::Shutdown,
            QT_TR_NOOP("Shut down"),
            &A::stop,
            true,
            quick_style::IconItem::Power
        },
        {
            Op::Stop,
            QT_TR_NOOP("Power off"),
            &A::stop,
            true,
            quick_style::IconItem::Stop
        },
        {
            Op::Reset,
            QT_TR_NOOP("Reset"),
            &A::stop,
            true,
            quick_style::IconItem::Refresh
        },
        {
            Op::Suspend,
            QT_TR_NOOP("Suspend"),
            &A::suspend,
            false,
            quick_style::IconItem::Pause
        },
        {
            Op::Resume,
            QT_TR_NOOP("Resume"),
            &A::resume,
            false,
            quick_style::IconItem::Resume
        },
        {
            Op::Keep,
            QT_TR_NOOP("Make permanent"),
            &A::keep,
            true,
            quick_style::IconItem::Lock
        },
        {
            Op::Release,
            QT_TR_NOOP("Release"),
            &A::release,
            true,
            quick_style::IconItem::Back
        }
    };

    return acts;
}

void MachineVms::show(const QString& machine, const QJsonObject& facts)
{
    if (machine != m_machine)
    {
        m_ticked.clear();
        m_snapshot.clear();
    }

    m_machine = machine;
    m_facts = facts;
    m_pools.show(machine, facts);
    rebuild();
}

void MachineVms::rebuild()
{
    const auto vms = VmFacts::vmsOf(m_facts);
    QSet<QString> there;

    for (const auto& vm : vms)
    {
        there.insert(vm.name);
    }

    m_ticked.intersect(there);

    const QList<QVariantMap> rows = rowsOf(vms);
    QList<QVariantMap> snapshots;
    const auto listed = VmFacts::snapshotsOf(m_facts, one());

    const auto hasName = [this](const auto& s)
    {
        return s.name == m_snapshot;
    };

    if (std::ranges::none_of(listed, hasName))
    {
        m_snapshot.clear();
    }

    for (const auto& s : listed)
    {
        snapshots << QVariantMap
        {
            {
                "key",
                s.name
            },
            {
                "name",
                s.name
            },
            {
                "line",
                VmFacts::snapshotDetails(s)
            },
            {
                "ticked",
                s.name == m_snapshot
            }
        };
    }

    m_rows.put(rows);
    m_snapshots.put(snapshots);
    emit changed();
}

QList<QVariantMap> MachineVms::rowsOf(const QList<VmFacts::Vm>& vms) const
{
    QList<QVariantMap> rows;

    for (const auto& vm : vms)
    {
        rows << QVariantMap
        {
            {
                "key",
                vm.name
            },
            {
                "name",
                vm.name
            },
            {
                "line",
                VmFacts::lastOpText(vm.lastOp) + (vm.permanent ? tr(" · permanent") : QString())
            },
            {
                "ticked",
                m_ticked.contains(vm.name)
            }
        };
    }

    return rows;
}

QStringList MachineVms::fit(bool VmFacts::Allowed::* can) const
{
    QStringList out;

    for (const auto& vm : VmFacts::vmsOf(m_facts))
    {
        if (m_ticked.contains(vm.name) && VmFacts::allowed(vm).*can)
        {
            out << vm.name;
        }
    }

    return out;
}

// "Stop 2 of 3…" when only some of those ticked can be stopped.
QVariantList MachineVms::acts() const
{
    QVariantList out;

    for (const Act& a : all())
    {
        const auto size = fit(a.can).size();
        const auto ticked = m_ticked.size();
        const QString reach = size == 0 || ticked < 2 ? QString()
                              : size == ticked        ? QString::number(size)
                                                      : tr("%1 of %2").arg(size).arg(ticked);
        out << QVariantMap
        {
            {
                "op",
                int(a.op)
            },
            {
                "text",
                tr(a.verb) + (reach.isEmpty() ? QString() : u' ' + reach) +
                    (a.asks ? QStringLiteral("…") : QString())
            },
            {
                "reach",
                reach
            },
            {
                "glyph",
                a.glyph
            },
            {
                "on",
                size > 0
            },
            {
                "why",
                ticked == 0           ? tr("Tick a virtual machine first.")
                : a.op == Op::Keep    ? tr("It is permanent already.")
                : a.op == Op::Release ? tr("It is not permanent.")
                                      : tr("Not after what the agent last did.")
            }
        };
    }

    return out;
}

void MachineVms::choose(const QString& vm)
{
    m_ticked = { vm };
    rebuild();
}

void MachineVms::toggle(const QString& vm)
{
    if (!m_ticked.remove(vm))
    {
        m_ticked.insert(vm);
    }

    rebuild();
}

void MachineVms::chooseSnapshot(const QString& name)
{
    m_snapshot = name;
    rebuild();
}

void MachineVms::act(int op)
{
    for (const Act& a : all())
    {
        if (int(a.op) != op)
        {
            continue;
        }

        if (const QStringList vms = fit(a.can); !vms.isEmpty())
        {
            return m_core->orders()->vmOp(m_machine, a.op, vms, {});
        }
    }
}

bool MachineVms::pictures() const
{
    return !one().isEmpty() && !fit(&VmFacts::Allowed::stop).isEmpty();
} // it may be running

void MachineVms::picture()
{
    if (pictures())
    {
        m_core->orders()->requestPicture(m_machine, one());
    }
}

// Of Proxmox only: no other hypervisor lets the agent take one over.
QStringList MachineVms::offers() const
{
    return m_facts.value(u"vms.adopting").toBool() ? VmFacts::othersIn(m_facts, "proxmox") : QStringList();
}

// The VM's screen in Proxmox's pages, behind Proxmox's sign-in (the form is PVE.StateProvider's: 8 is its console).
// What the machine says of it is checked: only https, only a host and a port, and only a number go into it.
QUrl MachineVms::pageUrl() const
{
    const QUrl at(m_facts.value(u"vms.page.proxmox").toString(), QUrl::StrictMode);
    bool ok = false;
    const int number = m_facts.value(QStringLiteral("vmpage.") + one()).toString().toInt(&ok);

    if (one().isEmpty() || !ok || number <= 0 || !at.isValid() || at.scheme() != u"https" || at.host().isEmpty() ||
        !at.userInfo().isEmpty())
    {
        return {};
    }

    QUrl out;

    out.setScheme(QStringLiteral("https"));
    out.setHost(at.host());
    out.setPort(at.port());
    out.setPath(QStringLiteral("/"));
    out.setFragment(QStringLiteral("v1:0:=qemu%2F%1:4:::::8::").arg(number), QUrl::StrictMode);
    return out;
}

QString MachineVms::pageHost() const
{
    const QUrl at = pageUrl();

    return at.port() < 0 ? at.host() : QStringLiteral("%1:%2").arg(at.host()).arg(at.port());
}

void MachineVms::openPage()
{
    if (const QUrl at = pageUrl(); !at.isEmpty())
    {
        m_browser(at);
    }
}

QString MachineVms::labelFor(const QString& offer) const
{
    QString out;

    for (const QChar c : offer.toLower())
    {
        const bool plain = (c >= u'a' && c <= u'z') || (c >= u'0' && c <= u'9');
        if (plain || (!out.isEmpty() && !out.endsWith(u'-')))
        {
            out += plain ? c : QChar(u'-');
        }
    }

    while (out.endsWith(u'-'))
    {
        out.chop(1);
    }

    return out.isEmpty() || out.front().isDigit() ? QStringLiteral("vm-") + out.left(37) : out.left(40);
}

QString MachineVms::labelProblem(const QString& label) const
{
    if (!fleet::Vms::validName(label.toStdString()))
    {
        return tr("At most 40 lower-case letters, digits and dashes, starting with a letter.");
    }

    return m_rows.rowOf(label) >= 0 ? tr("There is one with this name.") : QString();
}

void MachineVms::adopt(const QString& offer, const QString& label)
{
    if (offers().contains(offer) && labelProblem(label).isEmpty())
    {
        m_core->orders()->adoptVm(m_machine, QStringLiteral("proxmox"), offer, label);
    }
}

void MachineVms::beginCopy()
{
    if (whyNotCopy().isEmpty())
    {
        m_copy.begin(m_facts, one());
    }
}

void MachineVms::makeCopy()
{
    if (m_copy.ready())
    {
        m_core->orders()->vmCopies(m_machine, m_copy.vms());
    }
}

QString MachineVms::snapshotNote() const
{
    return one().isEmpty() ? QString()
                           : VmFacts::snapshotNote(m_facts.value(QStringLiteral("vmsnaps.") + one()).toString(),
                                                   m_snapshots.count());
}

bool MachineVms::snapshotable() const
{
    const QString state = m_facts.value(QStringLiteral("vmsnaps.") + one()).toString();

    return !one().isEmpty() && state != u"unsupported" && state != u"off";
}

QString MachineVms::suggestedName() const
{
    return QDateTime::currentDateTime().toString(QStringLiteral("'snap-'yyyyMMdd'-'HHmm"));
}

QString MachineVms::nameProblem(const QString& name) const
{
    if (name.isEmpty())
    {
        return tr("Give it a name.");
    }

    if (!fleet::Vms::validSnapshotName(name.toStdString()))
    {
        return tr("At most 32 lower-case letters, digits and dashes, starting with a letter.");
    }

    return m_snapshots.rowOf(name) >= 0 ? tr("There is one with this name.") : QString();
}

void MachineVms::take(const QString& name)
{
    if (snapshotable() && nameProblem(name).isEmpty())
    {
        m_core->orders()->vmOp(m_machine, Op::Snapshot, { one() }, name);
    }
}

void MachineVms::revert()
{
    if (snapshotable() && !m_snapshot.isEmpty())
    {
        m_core->orders()->vmOp(m_machine, Op::Revert, { one() }, m_snapshot);
    }
}

void MachineVms::drop()
{
    if (snapshotable() && !m_snapshot.isEmpty())
    {
        m_core->orders()->vmOp(m_machine, Op::DeleteSnapshot, { one() }, m_snapshot);
    }
}

} // namespace updraft::fleet_ui
