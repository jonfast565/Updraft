#include "updraft/fleet_forms/VmListForm.h"

#include "updraft/base/Text.h"
#include "updraft/fleet_forms/VmFacts.h"

#include <QHash>

#include <algorithm>

namespace updraft::fleet_ui
{

using fleet::VmEntry;
using fleet::Vms;

QString VmListForm::q(const std::string& s)
{
    return QString::fromStdString(s);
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
            tr("Power off")
        },
        {
            "shutdown",
            tr("Shut down")
        },
        {
            "reset",
            tr("Reset")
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
        },
        {
            "adopt",
            tr("Take over")
        },
        {
            "keep",
            tr("Make permanent")
        },
        {
            "release",
            tr("Release")
        }
    };

    return names.value(q(Vms::opName(op)), q(Vms::opName(op)));
}

VmListForm::Draft VmListForm::draftOf(const VmEntry& e)
{
    Draft draft;
    draft.e = e;
    draft.from = !e.image.empty()    ? "image"
                 : e.spec            ? "spec"
                 : !e.fromVm.empty() ? "from_vm"
                 : e.copyOf.empty()  ? "template"
                                     : "copy_of";

    if (!e.spec)
    {
        return draft;
    }

    draft.arch = e.spec->arch;
    draft.guest = e.spec->guest;
    draft.cpus = QString::number(e.spec->cpus);
    draft.memory = QString::number(e.spec->memoryMib);
    draft.disk = QString::number(e.spec->diskGib);
    return draft;
}

VmEntry VmListForm::entryOf(const Draft& d)
{
    VmEntry entry;
    entry.op = d.e.op;
    entry.name = d.e.name;

    if (Vms::usesSnapshot(entry.op))
    {
        entry.snapshot = d.e.snapshot;
    }

    if (entry.op == Op::Adopt)
    {
        entry.hypervisor = d.e.hypervisor;
        entry.fromVm = d.e.fromVm;
    }

    if (entry.op != Op::Create)
    {
        return entry;
    }

    const auto number = [](const QString& text)
    {
        bool ok = false;
        const int n = text.toInt(&ok);

        return ok ? n : -1;
    };

    entry = d.e;
    entry.snapshot.clear();
    entry.spec.reset();

    if (d.from != "template")
    {
        entry.templateName.clear();
    }

    if (d.from != "copy_of")
    {
        entry.copyOf.clear();
    }

    if (d.from != "image")
    {
        entry.image.clear();
    }

    if (d.from != "from_vm")
    {
        entry.fromVm.clear();
    }

    if (!hasSpec(d))
    {
        return entry;
    }

    entry.spec = fleet::VmSpec{ d.arch, number(d.cpus), number(d.memory), number(d.disk), d.guest };
    return entry;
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

    if (d.e.op == Op::Adopt)
    {
        out.insert({ { "hypervisor", q(d.e.hypervisor) }, { "from_vm", q(d.e.fromVm) } });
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
    if (std::ranges::find(boots, d.e.boot) == boots.end())
    {
        d.e.boot = boots.front();
    }
}

void VmListForm::put(const QString& field, const QVariant& value)
{
    Draft& draft = *m_all.current();

    const QString text = value.toString().trimmed();
    const std::string otherText = text.toStdString();
    if (field == u"op")
    {
        draft.e.op = Vms::opFromName(otherText).value_or(draft.e.op);
    }
    else if (field == u"name")
    {
        draft.e.name = base::Text::lower(otherText);
    }
    else if (field == u"snapshot")
    {
        draft.e.snapshot = base::Text::lower(otherText);
    }
    else if (field == u"hypervisor")
    {
        draft.e.hypervisor = otherText;
    }
    else if (field == u"from")
    {
        draft.from = otherText;
    }
    else if (field == u"copy_of")
    {
        draft.e.copyOf = base::Text::lower(otherText);
    }
    else if (field == u"image")
    {
        draft.e.image = otherText;
    }
    else if (field == u"from_vm")
    {
        draft.e.fromVm = otherText;
    }
    else if (field == u"template")
    {
        draft.e.templateName = otherText;
    }
    else if (field == u"mac")
    {
        draft.e.mac = base::Text::replaceAll(base::Text::lower(otherText), "-", ":");
    }
    else if (field == u"network")
    {
        draft.e.network = otherText;
    }
    else if (field == u"boot")
    {
        draft.e.boot = otherText;
    }
    else if (field == u"start")
    {
        draft.e.start = value.toBool();
    }
    else
    {
        putSpec(draft, field, text);
    }

    settle(draft);
}

void VmListForm::putSpec(Draft& draft, const QString& field, const QString& text)
{
    const std::string otherText = text.toStdString();
    if (field == u"spec.arch")
    {
        draft.arch = otherText;
    }
    else if (field == u"spec.cpus")
    {
        draft.cpus = text;
    }
    else if (field == u"spec.memory_mib")
    {
        draft.memory = text;
    }
    else if (field == u"spec.disk_gib")
    {
        draft.disk = text;
    }
    else if (field == u"spec.guest")
    {
        draft.guest = otherText;
        raise(&draft.memory, Vms::memoryFor(otherText).least);
        raise(&draft.disk, Vms::diskFor(otherText).least);
    }
}

// An image that is not named yet would read as an empty disk.
fleet::FieldProblems VmListForm::check(int index) const
{
    fleet::FieldProblems out = Vms::check(vms(), std::size_t(index));
    const Draft& draft = m_all.items().at(index).entry;

    if (draft.e.op == Op::Create && draft.from == "image" && draft.e.image.empty())
    {
        out.push_back({ "image", "must be an image name the owner listed" });
    }

    if (draft.e.op == Op::Create && draft.from == "from_vm" && draft.e.fromVm.empty())
    {
        const auto hasField = [](const fleet::FieldProblem& p)
        {
            return p.field == "template";
        };

        std::erase_if(out,
                      hasField); // read as a template without a name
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
    QVariantList ops;
    QVariantList hosts;

    for (const Op op : Vms::ops())
    {
        if (!Vms::isForPool(op)) // those are beside the pool
        {
            ops << choice(q(Vms::opName(op)), opName(op));
        }
    }

    for (const std::string& h : Vms::hypervisors())
    {
        hosts << choice(q(h), hypervisorName(h));
    }

    const Draft* draft = m_all.current();
    const std::string hv = draft ? draft->e.hypervisor : std::string();
    return
    {
        { "op", ops },
        { "hypervisor", hosts },
        { "from", sources(hv) },
        { "boot", listed(draft ? bootsOf(*draft) : Vms::bootsFor(hv, false)) },
        { "spec.arch", listed(Vms::archs()) },
        { "spec.guest", listed(Vms::guests()) }
    };
}

QVariantList VmListForm::listed(const std::vector<std::string>& all)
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

    QVariantList out;

    for (const std::string& v : all)
    {
        out << choice(q(v), words.value(q(v), q(v)));
    }

    return out;
}

QVariantList VmListForm::sources(const std::string& hv)
{
    QVariantList from;

    if (Vms::installsEmpty(hv))
    {
        from << choice(QStringLiteral("spec"), tr("An empty disk"))
             << choice(QStringLiteral("image"), tr("A disk image"));
    }

    from << choice(QStringLiteral("template"), tr("A template"))
         << choice(QStringLiteral("copy_of"), tr("A virtual machine the agent made"))
         << choice(QStringLiteral("from_vm"), tr("Any virtual machine there"));

    return from;
}

// Of hosts whose owner lets any VM be copied; for the chosen hypervisor, or for all while none is chosen.
QStringList VmListForm::othersOn(const std::string& hypervisor) const
{
    QStringList out;

    for (const QJsonValue& machine : m_machines)
    {
        out += VmFacts::othersIn(machine[u"facts"].toObject(), hypervisor);
    }

    out.removeDuplicates();
    out.sort(Qt::CaseInsensitive);
    return out;
}

// The VMs, templates and networks machines say they have, and the snapshots of the one that is named.
QVariantMap VmListForm::offers() const
{
    const Draft* draft = m_all.current();

    if (!draft)
    {
        return {};
    }

    const QStringList known = PushPlanner::factKeys(m_machines, QStringLiteral("vm."), { QString() });

    if (draft->e.op == Op::Create)
    {
        return
        {
            { "copy_of", known },
            { "template", PushPlanner::factWords(m_machines, QStringLiteral("vms.templates")) },
            { "image", PushPlanner::factWords(m_machines, QStringLiteral("vms.images")) },
            { "from_vm", othersOn(draft->e.hypervisor) },
            { "network", PushPlanner::factWords(m_machines, QStringLiteral("vms.networks")) }
        };
    }

    if (draft->e.op == Op::Adopt)
    {
        return { { "from_vm", othersOn(draft->e.hypervisor) } };
    }

    QVariantMap out
    {
        {
            "name",
            known
        }
    };

    if (draft->e.op != Op::Revert && draft->e.op != Op::DeleteSnapshot)
    {
        return out;
    }

    QStringList snapshots;

    for (const QJsonValue& m : m_machines)
    {
        for (const auto& s : VmFacts::snapshotsOf(m[u"facts"].toObject(), q(draft->e.name)))
        {
            snapshots << s.name;
        }
    }

    snapshots.removeDuplicates();
    out.insert(QStringLiteral("snapshot"), snapshots);
    return out;
}

Vms VmListForm::vms() const
{
    Vms vms;

    for (const auto& i : m_all.items())
    {
        vms.vms.push_back(entryOf(i.entry));
    }

    return vms;
}

QList<RecordForm::Row> VmListForm::list() const
{
    QList<Row> out;

    for (const auto& i : m_all.items())
    {
        const VmEntry entry = entryOf(i.entry);
        const QString more = entry.op == Op::Create ? hypervisorName(entry.hypervisor) : q(entry.snapshot);
        out << Row
        {
            QString::number(i.id),
            entry.name.empty() ? tr("New entry") : q(entry.name),
            more.isEmpty() ? opName(entry.op) : QStringLiteral("%1: %2").arg(opName(entry.op), more)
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

    if (const Draft* draft = m_all.current())
    {
        next.e.op = draft->e.op;
        next.e.hypervisor = draft->e.hypervisor;
        next.e.network = draft->e.network;
        next.e.boot = draft->e.boot;
        next.from = draft->from;
        next.arch = draft->arch;
    }

    settle(next);
    m_all.add(next);
}

void VmListForm::addCopy()
{
    Draft draft = *m_all.current();
    QStringList taken;

    for (const auto& i : m_all.items())
    {
        taken << q(i.entry.e.name);
    }

    draft.e.name = draft.e.op == Op::Create ? nextName(q(draft.e.name), taken).toStdString()
                                            : std::string(); // another that is there has to be named
    draft.e.mac.clear();
    m_all.add(draft);
}

void VmListForm::drop()
{
    m_all.keep();
    m_all.remove();
}

QString VmListForm::read(const QString& path)
{
    Vms vms;

    std::string why;
    if (!fleet::VmsFile::read(path.toStdString(), &vms, &why))
    {
        return q(why);
    }

    QList<Draft> all;

    for (const VmEntry& e : vms.vms)
    {
        all << draftOf(e);
    }

    m_all.keep();
    m_all.put(all);
    return {};
}

QString VmListForm::sentence() const
{
    const Vms currentVms = vms();
    QStringList each;
    QMap<int, int> counts;

    for (const VmEntry& e : currentVms.vms)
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
        const QString name = q(e.name);
        const QString snapshots = facts.value(QStringLiteral("vmsnaps.") + name).toString();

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
