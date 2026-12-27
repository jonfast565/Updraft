#include "updraft/fleet_ui/VmListForm.h"
#include "updraft/fleet_ui/VmFacts.h"
#include "updraft/base/Text.h"

#include <QHash>

#include <algorithm>

namespace updraft::fleet_ui
{

using fleet::VmEntry;
using fleet::Vms;

namespace
{

QString q(const std::string& s)
{
    return QString::fromStdString(s);
}

}

VmListForm::VmListForm(QObject* parent)
    : RecordForm(tr("Virtual machines"), parent)
{
    begin();
}

void VmListForm::begin()
{
    m_all.put({ Draft{} });
    touched();
    refresh();
}

void VmListForm::setMachines(const QJsonArray& machines)
{
    m_machines = machines;
    emit changed();
}

// A hypervisor or an operation without a name of its own here is shown as it is written.
QString VmListForm::hypervisorName(const std::string& hypervisor)
{
    static const QHash<QString, QString> names
    {
        {
            "fusion",
            "VMware Fusion"
        },
        {
            "utm",
            "UTM"
        },
        {
            "libvirt",
            "libvirt"
        },
        {
            "hyperv",
            "Hyper-V"
        },
        {
            "tart",
            "Tart"
        },
        {
            "virtualbox",
            "VirtualBox"
        },
        {
            "proxmox",
            "Proxmox VE"
        },
        {
            "qemu",
            "QEMU"
        }
    };

    return names.value(q(hypervisor), q(hypervisor));
}

QString VmListForm::opName(Op op)
{
    static const QHash<QString, QString> names
    {
        {
            "create",
            tr("Create")
        },
        {
            "start",
            tr("Start")
        },
        {
            "stop",
            tr("Stop")
        },
        {
            "suspend",
            tr("Suspend")
        },
        {
            "resume",
            tr("Resume")
        },
        {
            "delete",
            tr("Delete")
        },
        {
            "snapshot",
            tr("Take a snapshot")
        },
        {
            "revert",
            tr("Go back to a snapshot")
        },
        {
            "delete-snapshot",
            tr("Delete a snapshot")
        }
    };

    return names.value(q(Vms::opName(op)), q(Vms::opName(op)));
}

// ---- one entry ----

VmListForm::Draft VmListForm::draftOf(const VmEntry& e)
{
    Draft d;
    d.e = e;
    d.from = !e.image.empty()    ? "image"
             : e.spec            ? "spec"
             : !e.fromVm.empty() ? "from_vm"
             : e.copyOf.empty()  ? "template"
                                 : "copy_of";

    if (!e.spec)
    {
        return d;
    }

    d.arch = e.spec->arch;
    d.guest = e.spec->guest;
    d.cpus = QString::number(e.spec->cpus);
    d.memory = QString::number(e.spec->memoryMib);
    d.disk = QString::number(e.spec->diskGib);
    return d;
}

VmEntry VmListForm::entryOf(const Draft& d)
{
    VmEntry e;
    e.op = d.e.op;
    e.name = d.e.name;

    if (Vms::usesSnapshot(e.op))
    {
        e.snapshot = d.e.snapshot;
    }

    if (e.op != Op::Create)
    {
        return e;
    }

    const auto number = [](const QString& text)
    {
        bool ok = false;
        const int n = text.toInt(&ok);
        return ok ? n : -1;
    };

    e = d.e;
    e.snapshot.clear();
    e.spec.reset();

    if (d.from != "template")
    {
        e.templateName.clear();
    }

    if (d.from != "copy_of")
    {
        e.copyOf.clear();
    }

    if (d.from != "image")
    {
        e.image.clear();
    }

    if (d.from != "from_vm")
    {
        e.fromVm.clear();
    }

    if (!hasSpec(d))
    {
        return e;
    }

    e.spec = fleet::VmSpec{ d.arch, number(d.cpus), number(d.memory), number(d.disk), d.guest };
    return e;
}

QVariantMap VmListForm::valuesOf(const Draft& d)
{
    QVariantMap out
    {
        {
            "op",
            q(Vms::opName(d.e.op))
        },
        {
            "name",
            q(d.e.name)
        }
    };

    if (Vms::usesSnapshot(d.e.op))
    {
        out.insert(QStringLiteral("snapshot"), q(d.e.snapshot));
    }

    if (d.e.op != Op::Create)
    {
        return out;
    }

    out.insert(
    {
        { "hypervisor", q(d.e.hypervisor) },
        { "from", q(d.from) },
        { "mac", q(d.e.mac) },
        { "network", q(d.e.network) },
        { "boot", q(d.e.boot) },
        { "start", d.e.start }
    });

    if (d.from == "template")
    {
        out.insert(QStringLiteral("template"), q(d.e.templateName));
    }
    else if (d.from == "copy_of")
    {
        out.insert(QStringLiteral("copy_of"), q(d.e.copyOf));
    }

    if (d.from == "from_vm")
    {
        out.insert(QStringLiteral("from_vm"), q(d.e.fromVm));
    }

    if (d.from == "image")
    {
        out.insert(QStringLiteral("image"), q(d.e.image));
    }

    if (hasSpec(d))
    {
        out.insert(
        {
            { "spec.arch", q(d.arch) },
            { "spec.guest", q(d.guest) },
            { "spec.cpus", d.cpus },
            { "spec.memory_mib", d.memory },
            { "spec.disk_gib", d.disk }
        });
    }

    return out;
}

void VmListForm::raise(QString* number, int least)
{
    bool ok = false;
    const int n = number->toInt(&ok);
    if (ok && n < least)
    {
        *number = QString::number(least);
    }
}

std::vector<std::string> VmListForm::bootsOf(const Draft& d)
{
    return d.from == "copy_of" || d.from == "from_vm" || d.from == "image"
               ? std::vector<std::string>{ "disk" }
               : Vms::bootsFor(d.e.hypervisor, d.from == "template");
}

void VmListForm::settle(Draft& d)
{
    if (!d.e.hypervisor.empty() && !Vms::installsEmpty(d.e.hypervisor) && hasSpec(d))
    {
        d.from = "template";
    }

    const auto boots = bootsOf(d);
    if (std::find(boots.begin(), boots.end(), d.e.boot) == boots.end())
    {
        d.e.boot = boots.front();
    }
}

void VmListForm::put(const QString& field, const QVariant& value)
{
    Draft& d = *m_all.current();

    const QString text = value.toString().trimmed();
    const std::string s = text.toStdString();
    if (field == u"op")
    {
        d.e.op = Vms::opFromName(s).value_or(d.e.op);
    }
    else if (field == u"name")
    {
        d.e.name = base::Text::lower(s);
    }
    else if (field == u"snapshot")
    {
        d.e.snapshot = base::Text::lower(s);
    }
    else if (field == u"hypervisor")
    {
        d.e.hypervisor = s;
    }
    else if (field == u"from")
    {
        d.from = s;
    }
    else if (field == u"copy_of")
    {
        d.e.copyOf = base::Text::lower(s);
    }
    else if (field == u"image")
    {
        d.e.image = s;
    }
    else if (field == u"from_vm")
    {
        d.e.fromVm = s;
    }
    else if (field == u"template")
    {
        d.e.templateName = s;
    }
    else if (field == u"mac")
    {
        d.e.mac = base::Text::replaceAll(base::Text::lower(s), "-", ":");
    }
    else if (field == u"network")
    {
        d.e.network = s;
    }
    else if (field == u"boot")
    {
        d.e.boot = s;
    }
    else if (field == u"start")
    {
        d.e.start = value.toBool();
    }
    else if (field == u"spec.arch")
    {
        d.arch = s;
    }
    else if (field == u"spec.cpus")
    {
        d.cpus = text;
    }
    else if (field == u"spec.memory_mib")
    {
        d.memory = text;
    }
    else if (field == u"spec.disk_gib")
    {
        d.disk = text;
    }
    else if (field == u"spec.guest")
    {
        d.guest = s;
        raise(&d.memory, Vms::memoryFor(s).least);
        raise(&d.disk, Vms::diskFor(s).least);
    }

    settle(d);
}

// An image that is not named yet would read as an empty disk.
fleet::FieldProblems VmListForm::check(int index) const
{
    fleet::FieldProblems out = Vms::check(vms(), std::size_t(index));
    const Draft& d = m_all.items().at(index).entry;

    if (d.e.op == Op::Create && d.from == "image" && d.e.image.empty())
    {
        out.push_back({ "image", "must be an image name the owner listed" });
    }

    if (d.e.op == Op::Create && d.from == "from_vm" && d.e.fromVm.empty())
    {
        std::erase_if(out,
                      [](const fleet::FieldProblem& p)
                      {
                          return p.field == "template";
                      }); // read as a template without a name
        out.push_back({ "from_vm", "must be the name of a VM on the host" });
    }

    return out;
}

QVariantMap VmListForm::values() const
{
    return m_all.current() ? valuesOf(*m_all.current()) : QVariantMap();
}

QVariantMap VmListForm::labels() const
{
    return
    {
        { "op", tr("Operation") },
        { "name", tr("Name") },
        { "snapshot", tr("Snapshot") },
        { "hypervisor", tr("Hypervisor") },
        { "from", tr("Made from") },
        { "template", tr("Template") },
        { "copy_of", tr("Virtual machine") },
        { "image", tr("Disk image") },
        { "from_vm", tr("Virtual machine") },
        { "mac", tr("MAC address") },
        { "network", tr("Network") },
        { "boot", tr("Starts from") },
        { "start", tr("Start it") },
        { "spec.arch", tr("Architecture") },
        { "spec.guest", tr("System") },
        { "spec.cpus", tr("CPUs") },
        { "spec.memory_mib", tr("Memory in MiB") },
        { "spec.disk_gib", tr("Disk in GiB") }
    };
}

QVariantMap VmListForm::choices() const
{
    static const QHash<QString, QString> words
    {
        {
            "debian",
            "Debian"
        },
        {
            "ubuntu",
            "Ubuntu"
        },
        {
            "rhel",
            "RHEL, Rocky, Alma, Fedora"
        },
        {
            "windows",
            "Windows"
        },
        {
            "other",
            tr("Other")
        },
        {
            "ipxe-disk",
            tr("The network, by an iPXE disk")
        },
        {
            "disk",
            tr("Its own disk")
        }
    };

    const auto listed = [](const std::vector<std::string>& all)
    {
        QVariantList out;

        for (const std::string& v : all)
        {
            out << choice(q(v), words.value(q(v), q(v)));
        }

        return out;
    };

    QVariantList ops, hosts, from;

    for (const Op op : Vms::ops())
    {
        ops << choice(q(Vms::opName(op)), opName(op));
    }

    for (const std::string& h : Vms::hypervisors())
    {
        hosts << choice(q(h), hypervisorName(h));
    }

    const Draft* d = m_all.current();
    const std::string hv = d ? d->e.hypervisor : std::string();

    if (Vms::installsEmpty(hv))
    {
        from << choice(QStringLiteral("spec"), tr("An empty disk"))
             << choice(QStringLiteral("image"), tr("A disk image"));
    }

    from << choice(QStringLiteral("template"), tr("A template"))
         << choice(QStringLiteral("copy_of"), tr("A virtual machine the agent made"))
         << choice(QStringLiteral("from_vm"), tr("Any virtual machine there"));

    return
    {
        { "op", ops },
        { "hypervisor", hosts },
        { "from", from },
        { "boot", listed(d ? bootsOf(*d) : Vms::bootsFor(hv, false)) },
        { "spec.arch", listed(Vms::archs()) },
        { "spec.guest", listed(Vms::guests()) }
    };
}

// Of hosts whose owner lets any VM be copied; for the chosen hypervisor, or for all while none is chosen.
QStringList VmListForm::othersOn(const std::string& hypervisor) const
{
    const QString key = QStringLiteral("vms.others.") + q(hypervisor);
    QStringList out;

    for (const QJsonValue& m : m_machines)
    {
        const QJsonObject facts = m[u"facts"].toObject();
        for (auto it = facts.begin(); it != facts.end(); ++it)
        {
            if (it.key() == key || it.key().startsWith(hypervisor.empty() ? key : key + QLatin1Char('.')))
            {
                out += it.value().toString().split(QLatin1Char('/'), Qt::SkipEmptyParts);
            }
        }
    }

    out.removeDuplicates();
    out.sort(Qt::CaseInsensitive);
    return out;
}

// The VMs, templates and networks machines say they have, and the snapshots of the one that is named.
QVariantMap VmListForm::offers() const
{
    const Draft* d = m_all.current();

    if (!d)
    {
        return {};
    }

    const QStringList known = PushPlanner::factKeys(m_machines, QStringLiteral("vm."), { QString() });

    if (d->e.op == Op::Create)
    {
        return
        {
            { "copy_of", known },
            { "template", PushPlanner::factWords(m_machines, QStringLiteral("vms.templates")) },
            { "image", PushPlanner::factWords(m_machines, QStringLiteral("vms.images")) },
            { "from_vm", othersOn(d->e.hypervisor) },
            { "network", PushPlanner::factWords(m_machines, QStringLiteral("vms.networks")) }
        };
    }

    QVariantMap out
    {
        {
            "name",
            known
        }
    };

    if (d->e.op != Op::Revert && d->e.op != Op::DeleteSnapshot)
    {
        return out;
    }

    QStringList snapshots;

    for (const QJsonValue& m : m_machines)
    {
        for (const auto& s : VmFacts::snapshotsOf(m[u"facts"].toObject(), q(d->e.name)))
        {
            snapshots << s.name;
        }
    }

    snapshots.removeDuplicates();
    out.insert(QStringLiteral("snapshot"), snapshots);
    return out;
}

// ---- the list ----

Vms VmListForm::vms() const
{
    Vms v;

    for (const auto& i : m_all.items())
    {
        v.vms.push_back(entryOf(i.entry));
    }

    return v;
}

QList<RecordForm::Row> VmListForm::list() const
{
    QList<Row> out;

    for (const auto& i : m_all.items())
    {
        const VmEntry e = entryOf(i.entry);
        const QString more = e.op == Op::Create ? hypervisorName(e.hypervisor) : q(e.snapshot);
        out << Row
        {
            QString::number(i.id),
            e.name.empty() ? tr("New entry") : q(e.name),
            more.isEmpty() ? opName(e.op) : QStringLiteral("%1: %2").arg(opName(e.op), more)
        };
    }

    return out;
}

QString VmListForm::whyNotAdd() const
{
    return m_all.count() < int(Vms::kMaxVms) ? QString() : tr("At most %1 at a time.").arg(Vms::kMaxVms);
}

// The same operation in the same place, on another VM.
void VmListForm::addNew()
{
    Draft next;

    if (const Draft* d = m_all.current())
    {
        next.e.op = d->e.op;
        next.e.hypervisor = d->e.hypervisor;
        next.e.network = d->e.network;
        next.e.boot = d->e.boot;
        next.from = d->from;
        next.arch = d->arch;
    }

    settle(next);
    m_all.add(next);
}

void VmListForm::addCopy()
{
    Draft d = *m_all.current();
    QStringList taken;

    for (const auto& i : m_all.items())
    {
        taken << q(i.entry.e.name);
    }

    d.e.name = d.e.op == Op::Create ? nextName(q(d.e.name), taken).toStdString()
                                    : std::string(); // another that is there has to be named
    d.e.mac.clear();
    m_all.add(d);
}

void VmListForm::drop()
{
    m_all.keep();
    m_all.remove();
}

QString VmListForm::read(const QString& path)
{
    Vms v;

    std::string why;
    if (!fleet::VmsFile::read(path.toStdString(), &v, &why))
    {
        return q(why);
    }

    QList<Draft> all;

    for (const VmEntry& e : v.vms)
    {
        all << draftOf(e);
    }

    m_all.keep();
    m_all.put(all);
    return {};
}

// ---- the command ----

QString VmListForm::sentence() const
{
    const Vms v = vms();
    QStringList each;
    QMap<int, int> counts;

    for (const VmEntry& e : v.vms)
    {
        ++counts[int(e.op)];
        const QString what = e.snapshot.empty() ? QString() : QStringLiteral(" (%1)").arg(q(e.snapshot));
        each << QStringLiteral("%1: %2").arg(opName(e.op), q(e.name) + what) +
                    (e.op == Op::Create ? tr(" on %1").arg(hypervisorName(e.hypervisor)) : QString());
    }

    if (each.size() <= 3)
    {
        return each.join(QStringLiteral("; "));
    }

    QStringList sums;

    for (auto it = counts.constBegin(); it != counts.constEnd(); ++it)
    {
        sums << QStringLiteral("%1: %2").arg(opName(Op(it.key()))).arg(it.value());
    }

    return tr("%1 virtual machines. %2").arg(each.size()).arg(sums.join(QStringLiteral("; ")));
}

QString VmListForm::takenBy() const
{
    return tr(
        "Only a VM host whose owner turned vms on takes it. It touches only the VMs it created itself. The first entry that fails stops the rest.");
}

QString VmListForm::lossOf(const VmEntry& e)
{
    if (e.op == Op::Delete)
    {
        return tr("Deletes %1 with its disk and its snapshots.").arg(q(e.name));
    }

    return q(Vms::warning(e));
}

QString VmListForm::loss() const
{
    const bool named = m_all.current() && check(m_all.at()).empty();
    return named ? lossOf(entryOf(*m_all.current())) : QString();
}

// Many of a kind are one line, but every one is named: what is agreed to is exactly this list.
QStringList VmListForm::losses() const
{
    QStringList out;
    QMap<int, QStringList> named;

    for (const VmEntry& e : vms().vms)
    {
        const QString loss = lossOf(e);

        if (loss.isEmpty())
        {
            continue;
        }

        out << loss;
        named[int(e.op)] << (e.snapshot.empty() ? q(e.name) : QStringLiteral("%1 (%2)").arg(q(e.name), q(e.snapshot)));
    }

    if (out.size() <= 3)
    {
        return out;
    }

    out.clear();
    const auto sum = [&](Op op, const QString& text)
    {
        if (const QStringList all = named.value(int(op)); !all.isEmpty())
        {
            out << text.arg(all.join(QStringLiteral(", ")));
        }
    };

    sum(Op::Delete, tr("Deletes these with their disks and snapshots: %1."));
    sum(Op::Revert,
        tr("Everything since the snapshot is lost for good in: %1. Those that run are powered off first, and may run commands again that are still valid."));
    sum(Op::DeleteSnapshot, tr("These can no longer go back to the snapshot: %1."));
    return out;
}

// Only of a machine that says which VMs it has, and lists them all.
QString VmListForm::refusal(const QJsonObject& machine) const
{
    const QJsonObject facts = machine.value(u"facts").toObject();
    const QJsonValue total = facts.value(u"vms.count");

    if (!total.isDouble())
    {
        return {};
    }

    QStringList has;

    for (const auto& vm : VmFacts::vmsOf(facts))
    {
        has << vm.name;
    }

    const bool all = has.size() >= total.toInt();
    for (const VmEntry& e : vms().vms)
    {
        const QString name = q(e.name), snapshots = facts.value(QStringLiteral("vmsnaps.") + name).toString();

        if (name.isEmpty())
        {
            continue;
        }

        if (e.op == Op::Create && has.contains(name))
        {
            return tr("Already has a VM “%1”").arg(name);
        }

        if (const QString original = q(e.copyOf); !original.isEmpty() && all && !has.contains(original))
        {
            return tr("Has no VM “%1”").arg(original);
        }

        if (e.op != Op::Create && all && !has.contains(name))
        {
            return tr("Has no VM “%1”").arg(name);
        }

        if (Vms::usesSnapshot(e.op) && snapshots == u"unsupported")
        {
            return tr("Takes no snapshots of “%1”").arg(name);
        }

        if (Vms::usesSnapshot(e.op) && snapshots == u"off")
        {
            return tr("Its owner turned snapshots off");
        }
    }

    return {};
}

BuiltCommand VmListForm::build(const Order& o) const
{
    return PushPlanner::buildVms(vms(), o.target, o.now, o.lastSerial, o.minutes);
}

} // namespace updraft::fleet_ui
