#include "updraft/fleet_ui/BootProfilesForm.h"
#include "updraft/base/Text.h"

#include <QHash>

#include <algorithm>
#include <map>

namespace updraft::fleet_ui
{

using fleet::BootProfile;
using fleet::FileRef;
using fleet::GuestTools;
using fleet::Netboot;

namespace
{

QString q(const std::string& s)
{
    return QString::fromStdString(s);
}

// The fields that are plain text.
const std::map<QString, std::string BootProfile::*>& textFields()
{
    static const std::map<QString, std::string BootProfile::*> all
    {
        {
            "mac",
            &BootProfile::mac
        },
        {
            "hostname",
            &BootProfile::hostname
        },
        {
            "cmdline",
            &BootProfile::cmdline
        },
        {
            "config",
            &BootProfile::config
        }
    };

    return all;
}

} // namespace

BootProfilesForm::BootProfilesForm(QObject* parent)
    : RecordForm(tr("Boot profiles"), parent),
      m_files({ "label", "needed", "driver", "name", "sha", "nameProblem", "shaProblem", "known" })
{
    connect(&m_copy, &LocalCopy::changed, this, &BootProfilesForm::changed);
    connect(&m_copy, &LocalCopy::progressed, this, &BootProfilesForm::progressChanged);
    connect(this, &SendForm::changed, this, &BootProfilesForm::putFiles);
    begin();
}

void BootProfilesForm::begin()
{
    m_copy.stop();
    m_clearing = false;
    m_all.put({ Profile{} });
    touched();
    refresh();
}

void BootProfilesForm::setCommands(const QJsonArray& commands)
{
    m_known.clear();

    for (const QJsonValue& c : commands)
    {
        if (const QString name = c[u"file"].toString();
            fleet::Fetch::validName(name.toStdString()) && !m_known.contains(name))
        {
            m_known << name;
        }
    }

    m_known.sort();
    emit changed();
}

void BootProfilesForm::setClearing(bool on)
{
    if (on == m_clearing)
    {
        return;
    }

    m_clearing = on;
    emit changed();
}

QString BootProfilesForm::systemName(Profile::Kind k)
{
    static const QHash<QString, QString> names
    {
        {
            "ubuntu",
            "Ubuntu"
        },
        {
            "debian",
            "Debian"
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
            "proxmox",
            "Proxmox VE"
        }
    };

    const QString name = q(Netboot::kindName(k));
    return names.value(name, name);
}

QVariantMap BootProfilesForm::labels() const
{
    return
    {
        { "mac", tr("MAC address") },
        { "hostname", tr("Host name") },
        { "kind", tr("System") },
        { "arch", tr("Architecture") },
        { "hypervisor", tr("It runs in") },
        { "guest_tools", tr("Install the guest tools") },
        { "kernel", tr("Kernel") },
        { "initrd", tr("Initrd") },
        { "iso", tr("ISO") },
        { "bcd", tr("BCD") },
        { "boot_sdi", tr("boot.sdi") },
        { "boot_wim", tr("boot.wim") },
        { "tools", tr("Guest tools") },
        { "agent", tr("Updraft agent") },
        { "drivers", tr("Driver") },
        { "cmdline", tr("Kernel arguments") },
        { "config", tr("Answer file") }
    };
}

QVariantMap BootProfilesForm::choices() const
{
    static const QHash<QString, QString> hypervisors
    {
        {
            "none",
            tr("No virtual machine")
        },
        {
            "vmware",
            tr("VMware")
        },
        {
            "qemu",
            tr("QEMU, libvirt, UTM, Proxmox")
        }
    };

    QVariantList systems, archs, hosts;

    for (const auto k : Netboot::kinds())
    {
        systems << choice(q(Netboot::kindName(k)), systemName(k));
    }

    for (const auto a : Netboot::archs())
    {
        archs << choice(q(Netboot::archName(a)), q(Netboot::archName(a)));
    }

    for (const auto h : GuestTools::hypervisors())
    {
        hosts << choice(q(GuestTools::hypervisorName(h)),
                        hypervisors.value(q(GuestTools::hypervisorName(h)), q(GuestTools::hypervisorName(h))));
    }

    return { { "kind", systems }, { "arch", archs }, { "hypervisor", hosts } };
}

// ---- the chosen machine ----

QVariantMap BootProfilesForm::values() const
{
    const Profile* p = m_all.current();

    if (!p)
    {
        return {};
    }

    QVariantMap out
    {
        {
            "kind",
            q(Netboot::kindName(p->kind))
        },
        {
            "arch",
            q(Netboot::archName(p->arch))
        },
        {
            "hypervisor",
            q(GuestTools::hypervisorName(p->hypervisor))
        }
    };

    for (const auto& [field, member] : textFields())
    {
        out.insert(field, q(p->*member));
    }

    if (p->windows())
    {
        out.remove(QStringLiteral("cmdline"));
    }

    if (p->hypervisor != Profile::Hypervisor::None)
    {
        out.insert(QStringLiteral("guest_tools"), p->guestTools);
    }

    return out;
}

FileRef* BootProfilesForm::fileOf(Profile& p, const QString& key)
{
    if (key.startsWith(u"drivers."))
    {
        const int n = key.section(u'.', 1, 1).toInt();
        return n >= 0 && n < int(p.drivers.size()) ? &p.drivers[std::size_t(n)] : nullptr;
    }

    for (const auto k : Netboot::kinds())
    {
        for (const auto& slot : Netboot::files(k))
        {
            if (key == QLatin1String(slot.key))
            {
                return &(p.*slot.file);
            }
        }
    }

    return nullptr;
}

QString BootProfilesForm::valueOf(int index, const QString& field) const
{
    Profile p = m_all.items()[index].entry;

    const auto text = textFields().find(field);
    if (text != textFields().end())
    {
        return q(p.*text->second);
    }

    const FileRef* f = fileOf(p, field.section(u'.', 0, -2));
    return !f ? QStringLiteral("?") : q(field.endsWith(u".name") ? f->name : f->sha256);
}

void BootProfilesForm::put(const QString& field, const QVariant& value)
{
    Profile& p = *m_all.current();

    const QString text = value.toString();
    const std::string tidy = text.trimmed().toStdString();
    if (field == u"config")
    {
        p.config = text.toStdString();
    }
    else if (field == u"cmdline")
    {
        p.cmdline = text.toStdString();
    }
    else if (field == u"kind")
    {
        p.kind = Netboot::kindFromName(tidy).value_or(p.kind);
    }
    else if (field == u"arch")
    {
        p.arch = Netboot::archFromName(tidy).value_or(p.arch);
    }
    else if (field == u"guest_tools")
    {
        p.guestTools = value.toBool();
    }
    else if (field == u"hypervisor")
    {
        p.hypervisor = GuestTools::hypervisorFromName(tidy).value_or(p.hypervisor);
        p.guestTools = p.hypervisor != Profile::Hypervisor::None;
    }
    else if (const auto member = textFields().find(field); member != textFields().end())
    {
        p.*member->second = tidy;
    }
    else if (FileRef* f = fileOf(p, field.section(u'.', 0, -2)))
    {
        (field.endsWith(u".name") ? f->name : f->sha256) = tidy;
    }

    Netboot::tidy(&p);
}

QString BootProfilesForm::problemText(const QString& field, const QString& value, const QString& text) const
{
    const QString hash =
        field.endsWith(u".sha256") ? LocalCopy::shaProblem(value) : QString(); // it says how many digits there are
    return hash.isEmpty() ? RecordForm::problemText(field, value, text) : hash;
}

// ---- the list ----

Netboot BootProfilesForm::netboot() const
{
    Netboot n;

    for (const auto& i : m_all.items())
    {
        n.profiles.push_back(Netboot::onlyUsed(i.entry));
    }

    return n;
}

QList<RecordForm::Row> BootProfilesForm::list() const
{
    QList<Row> out;

    for (const auto& i : m_all.items())
    {
        out << Row
        {
            QString::number(i.id),
            i.entry.hostname.empty() ? tr("New machine") : q(i.entry.hostname),
            QStringLiteral("%1, %2").arg(systemName(i.entry.kind), q(i.entry.mac))
        };
    }

    return out;
}

QString BootProfilesForm::whyNotAdd() const
{
    return m_all.count() < int(Netboot::kMaxProfiles) ? QString()
                                                      : tr("At most %1 machines at a time.").arg(Netboot::kMaxProfiles);
}

// What the last one was is a good start for the next: only its own identity and its files are asked for again.
void BootProfilesForm::addNew()
{
    Profile next;

    if (const Profile* p = m_all.current())
    {
        next.kind = p->kind;
        next.arch = p->arch;
        next.hypervisor = p->hypervisor;
        next.guestTools = p->guestTools;
    }

    m_all.add(next);
}

void BootProfilesForm::addCopy()
{
    Profile p = *m_all.current();
    QStringList taken;

    for (const auto& i : m_all.items())
    {
        taken << q(i.entry.hostname);
    }

    p.hostname = nextName(q(p.hostname), taken).toStdString();
    p.mac.clear();
    m_all.add(p);
}

void BootProfilesForm::drop()
{
    m_copy.stop();
    m_all.keep();
    m_all.remove();
}

QString BootProfilesForm::read(const QString& path)
{
    Netboot n;

    std::string why;
    if (!fleet::ProfilesFile::read(path.toStdString(), &n, &why))
    {
        return q(why);
    }

    if (n.profiles.empty())
    {
        return tr("it lists no machines. To clear the boot server, choose “Clear all profiles”");
    }

    const std::string unset(64, '0'); // the starters' hashes are only placeholders
    QList<Profile> all;

    for (Profile p : n.profiles)
    {
        for (const auto& slot : Netboot::files(p.kind))
        {
            if ((p.*slot.file).sha256 == unset)
            {
                (p.*slot.file).sha256.clear();
            }
        }

        for (FileRef& d : p.drivers)
        {
            if (d.sha256 == unset)
            {
                d.sha256.clear();
            }
        }

        all << p;
    }

    m_copy.stop();
    m_all.keep();
    m_all.put(all);
    return {};
}

// ---- files ----

bool BootProfilesForm::takesDrivers() const
{
    return m_all.current() && m_all.current()->windows();
}

QString BootProfilesForm::fileLabel(const QString& file) const
{
    return labels().value(file.section(u'.', 0, 0)).toString();
}

QStringList BootProfilesForm::knownFor(const QString& file, Profile::Kind kind) const
{
    QStringList all = m_known, out;

    for (const auto& i : m_all.items())
    {
        Profile p = i.entry;
        if (const FileRef* f = fileOf(p, file);
            f && i.id != m_all.chosen() && !f->name.empty() && !file.startsWith(u"drivers"))
        {
            all << q(f->name);
        }
    }

    all.removeDuplicates();

    for (const QString& name : std::as_const(all))
    {
        const std::string n = name.toStdString();
        const bool fits = file == u"agent"              ? Netboot::agentPackage(n, kind)
                          : file == u"tools"            ? name.endsWith(u".zip")
                          : file == u"iso"              ? name.endsWith(u".iso")
                          : file.startsWith(u"drivers") ? Netboot::driverFile(n)
                                                        : true;
        if (fits)
        {
            out << name;
        }
    }

    return out;
}

void BootProfilesForm::putFiles()
{
    QList<QVariantMap> rows;

    if (const Profile* chosen = m_all.current())
    {
        Profile p = *chosen;
        const QVariantMap wrong = problems();
        const auto row = [&](const QString& key, bool needed, bool driver)
        {
            const FileRef* f = fileOf(p, key);
            rows << QVariantMap
            {
                {
                    "key",
                    key
                },
                {
                    "label",
                    fileLabel(key)
                },
                {
                    "needed",
                    needed
                },
                {
                    "driver",
                    driver
                },
                {
                    "name",
                    q(f->name)
                },
                {
                    "sha",
                    q(f->sha256)
                },
                {
                    "nameProblem",
                    wrong.value(key + QStringLiteral(".name")).toString()
                },
                {
                    "shaProblem",
                    wrong.value(key + QStringLiteral(".sha256")).toString()
                },
                {
                    "known",
                    knownFor(key, p.kind)
                }
            };
        };

        for (const auto& slot : Netboot::files(p.kind))
        {
            row(QString::fromLatin1(slot.key), slot.needed, false);
        }

        for (int i = 0; p.windows() && i < int(p.drivers.size()); ++i)
        {
            row(QStringLiteral("drivers.%1").arg(i), true, true);
        }
    }

    m_files.put(rows);
}

void BootProfilesForm::take(const QString& file, const QString& name)
{
    set(file + QStringLiteral(".name"), name);

    for (const auto& i : m_all.items())
    {
        Profile p = i.entry;
        for (const auto& slot : Netboot::files(p.kind))
        {
            if (const FileRef& f = p.*slot.file; q(f.name) == name && !f.sha256.empty())
            {
                return set(file + QStringLiteral(".sha256"), q(f.sha256));
            }
        }
    }

    set(file + QStringLiteral(".sha256"), QString()); // it was another file's
}

void BootProfilesForm::addDriver()
{
    if (!takesDrivers() || m_all.current()->drivers.size() >= Netboot::kMaxDrivers)
    {
        return;
    }

    touched();
    m_all.current()->drivers.emplace_back();
    refresh();
}

void BootProfilesForm::removeDriver(const QString& file)
{
    if (!m_all.current() || !fileOf(*m_all.current(), file))
    {
        return;
    }

    m_copy.stop();
    touched();
    auto& all = m_all.current()->drivers;
    all.erase(all.begin() + file.section(u'.', 1, 1).toInt());
    refresh();
}

void BootProfilesForm::chooseCopy(const QString& file)
{
    if (const QString path = m_copy.pick(); !path.isEmpty())
    {
        readCopy(file, path);
    }
}

// For the machine it was asked for, whichever is chosen by the time it is read.
void BootProfilesForm::readCopy(const QString& file, const QString& path)
{
    if (m_copy.reading() || !m_all.current())
    {
        return;
    }

    touched();
    m_readingFor = fileLabel(file);
    m_copy.read(path,
                [this, file, id = m_all.chosen()](const LocalCopy::Identity& i)
                {
                    Profile* p = m_all.find(id);
                    FileRef* f = p ? fileOf(*p, file) : nullptr;

                    if (!f)
                    {
                        return;
                    }

                    if (!i.ok)
                    {
                        say(LocalCopy::unreadable(), true);
                    }
                    else
                    {
                        f->sha256 = i.sha.toStdString();
                    }

                    if (i.ok && f->name.empty() && fleet::Fetch::validName(i.name.toStdString()))
                    {
                        f->name = i.name.toStdString();
                    }

                    refresh();
                });
}

// ---- the answer file ----

QVariantList BootProfilesForm::placeholders() const
{
    QVariantList out;

    if (const Profile* p = m_all.current())
    {
        for (const auto& w : fleet::BootPlaceholders::of(p->kind))
        {
            out << QVariantMap
            {
                {
                    "word",
                    QStringLiteral("{{%1}}").arg(q(w.name))
                },
                {
                    "about",
                    q(w.about)
                }
            };
        }
    }

    return out;
}

QStringList BootProfilesForm::unknownWords() const
{
    QStringList out;

    if (const Profile* p = m_all.current())
    {
        for (const std::string& w : fleet::BootPlaceholders::unknown(p->kind, p->config))
        {
            out << QStringLiteral("{{%1}}").arg(q(w));
        }
    }

    return out;
}

QString BootProfilesForm::answerNote() const
{
    const Profile* p = m_all.current();

    if (!p || p->config.empty())
    {
        return {};
    }

    if (const QStringList unknown = unknownWords(); !unknown.isEmpty())
    {
        return tr("Nothing fills in %1.").arg(unknown.join(QStringLiteral(", ")));
    }

    return fleet::BootPlaceholders::callsBack(p->kind, p->config)
               ? QString()
               : tr("Without {{done_url}} the install is never reported, and may run again.");
}

const QStringList& BootProfilesForm::examples()
{
    static const QStringList all = []
    {
        QStringList out;

        for (const auto k : Netboot::kinds())
        {
            for (const auto a : Netboot::archs())
            {
                out << q(fleet::ProfilesFile::example(Netboot::kindName(k), Netboot::archName(a)).config);
            }
        }

        return out;
    }();
    return all;
}

QString BootProfilesForm::whyNoExample() const
{
    const Profile* p = m_all.current();
    return !p || p->config.empty() || examples().contains(q(p->config)) ? QString()
                                                                        : tr("The answer file is not empty.");
}

void BootProfilesForm::example()
{
    if (!m_all.current() || !whyNoExample().isEmpty())
    {
        return;
    }

    Profile& p = *m_all.current();
    const auto e = fleet::ProfilesFile::example(Netboot::kindName(p.kind), Netboot::archName(p.arch),
                                                GuestTools::hypervisorName(p.hypervisor));
    Netboot n;

    if (!fleet::ProfilesFile::parse(base::Text::replaceAll(e.profiles, "@" + e.configName, "x"), ".", &n, nullptr) ||
        n.profiles.empty())
    {
        return;
    }

    const Profile& from = n.profiles[0];

    for (const auto& slot : Netboot::files(p.kind))
    {
        if ((p.*slot.file).empty())
        {
            (p.*slot.file).name = (from.*slot.file).name;
        }
    }

    if (p.drivers.empty())
    {
        for (const FileRef& d : from.drivers)
        {
            p.drivers.push_back({ d.name, {} });
        }
    }

    if (p.cmdline.empty())
    {
        p.cmdline = from.cmdline;
    }

    p.config = e.config;
    touched();
    say(tr("Filled in an example: check the disks, users and keys in the answer file."));
    refresh();
}

// ---- the command ----

QString BootProfilesForm::sentence() const
{
    if (m_clearing)
    {
        return tr("Clear the boot server's profiles");
    }

    QStringList names;

    for (const auto& i : m_all.items())
    {
        names << (m_all.count() > 3 ? q(i.entry.hostname)
                                    : QStringLiteral("%1 (%2)").arg(q(i.entry.hostname), systemName(i.entry.kind)));
    }

    if (names.size() <= 3)
    {
        return tr("Install %1 over the network").arg(names.join(QStringLiteral(", ")));
    }

    return tr("Install %1 machines over the network: %2 and %3 more")
        .arg(names.size())
        .arg(names.mid(0, 3).join(QStringLiteral(", ")))
        .arg(names.size() - 3);
}

QString BootProfilesForm::takenBy() const
{
    return tr(
        "Only a boot server whose owner turned netboot on takes it. Each machine installs once, then boots its local disk; the command is applied when every installer has called back.");
}

QStringList BootProfilesForm::cautions() const
{
    if (m_clearing)
    {
        return {};
    }

    QStringList out
    {
        tr("Takes the place of all profiles the boot server has now."),
        tr("An installer erases the disk its answer file names.")
    },
        each;

    for (const auto& i : m_all.items())
    {
        const auto unknown = fleet::BootPlaceholders::unknown(i.entry.kind, i.entry.config);
        if (!unknown.empty())
        {
            each << tr("%1: nothing fills in {{%2}}.").arg(q(i.entry.hostname), q(unknown[0]));
        }

        if (!fleet::BootPlaceholders::callsBack(i.entry.kind, i.entry.config))
        {
            each << tr("%1: its answer file doesn't report completion.").arg(q(i.entry.hostname));
        }
    }

    if (each.size() > 4)
    {
        each = each.mid(0, 3) << tr("and %1 more like these.").arg(each.size() - 3);
    }

    return out + each;
}

QStringList BootProfilesForm::losses() const
{
    return m_clearing ? QStringList
    {
        tr(
        "Clears all boot server profiles. Machines waiting to be installed boot their own disk.")
    }
                      : QStringList();
}

BuiltCommand BootProfilesForm::build(const Order& o) const
{
    return PushPlanner::buildNetboot(m_clearing ? Netboot{} : netboot(), o.target, o.now, o.lastSerial, o.minutes);
}

} // namespace updraft::fleet_ui
