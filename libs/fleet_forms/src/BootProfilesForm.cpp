#include "updraft/fleet_forms/BootProfilesForm.h"

#include "updraft/base/Text.h"
#include "updraft/fleet/BootPlaceholders.h"
#include "updraft/fleet/GuestTools.h"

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

QString BootProfilesForm::q(const std::string& s)
{
    return QString::fromStdString(s);
}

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

    QVariantList systems;
    QVariantList archs;
    QVariantList hosts;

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

QVariantMap BootProfilesForm::values() const
{
    const Profile* profile = m_all.current();

    if (!profile)
    {
        return {};
    }

    QVariantMap out
    {
        {
            "kind",
            q(Netboot::kindName(profile->kind))
        },
        {
            "arch",
            q(Netboot::archName(profile->arch))
        },
        {
            "hypervisor",
            q(GuestTools::hypervisorName(profile->hypervisor))
        }
    };

    for (const auto& [field, member] : textFields())
    {
        out.insert(field, q(profile->*member));
    }

    if (profile->windows())
    {
        out.remove(QStringLiteral("cmdline"));
    }

    if (profile->hypervisor != Profile::Hypervisor::None)
    {
        out.insert(QStringLiteral("guest_tools"), profile->guestTools);
    }

    return out;
}

FileRef* BootProfilesForm::fileOf(Profile& profile, const QString& key)
{
    if (key.startsWith(u"drivers."))
    {
        const int index = key.section(u'.', 1, 1).toInt();

        return index >= 0 && index < int(profile.drivers.size()) ? &profile.drivers[std::size_t(index)] : nullptr;
    }

    for (const auto kind : Netboot::kinds())
    {
        if (FileRef* file = fileOfKind(profile, kind, key))
        {
            return file;
        }
    }

    return nullptr;
}

FileRef* BootProfilesForm::fileOfKind(Profile& profile, Profile::Kind kind, const QString& key)
{
    for (const auto& slot : Netboot::files(kind))
    {
        if (key == QLatin1String(slot.key))
        {
            return &(profile.*slot.file);
        }
    }

    return nullptr;
}

QString BootProfilesForm::valueOf(int index, const QString& field) const
{
    Profile profile = m_all.items()[index].entry;

    const auto text = textFields().find(field);
    if (text != textFields().end())
    {
        return q(profile.*text->second);
    }

    const FileRef* file = fileOf(profile, field.section(u'.', 0, -2));

    return !file ? QStringLiteral("?") : q(field.endsWith(u".name") ? file->name : file->sha256);
}

void BootProfilesForm::put(const QString& field, const QVariant& value)
{
    Profile& profile = *m_all.current();

    const QString text = value.toString();
    const std::string tidy = text.trimmed().toStdString();
    if (field == u"config")
    {
        profile.config = text.toStdString();
    }
    else if (field == u"cmdline")
    {
        profile.cmdline = text.toStdString();
    }
    else if (field == u"kind")
    {
        profile.kind = Netboot::kindFromName(tidy).value_or(profile.kind);
    }
    else if (field == u"arch")
    {
        profile.arch = Netboot::archFromName(tidy).value_or(profile.arch);
    }
    else if (field == u"guest_tools")
    {
        profile.guestTools = value.toBool();
    }
    else if (field == u"hypervisor")
    {
        profile.hypervisor = GuestTools::hypervisorFromName(tidy).value_or(profile.hypervisor);
        profile.guestTools = profile.hypervisor != Profile::Hypervisor::None;
    }
    else if (const auto member = textFields().find(field); member != textFields().end())
    {
        profile.*member->second = tidy;
    }
    else if (FileRef* file = fileOf(profile, field.section(u'.', 0, -2)))
    {
        (field.endsWith(u".name") ? file->name : file->sha256) = tidy;
    }

    Netboot::tidy(&profile);
}

QString BootProfilesForm::problemText(const QString& field, const QString& value, const QString& text) const
{
    const QString hash =
        field.endsWith(u".sha256") ? LocalCopy::shaProblem(value) : QString(); // it says how many digits there are

    return hash.isEmpty() ? RecordForm::problemText(field, value, text) : hash;
}

Netboot BootProfilesForm::netboot() const
{
    Netboot netboot;

    for (const auto& i : m_all.items())
    {
        netboot.profiles.push_back(Netboot::onlyUsed(i.entry));
    }

    return netboot;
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

    if (const Profile* profile = m_all.current())
    {
        next.kind = profile->kind;
        next.arch = profile->arch;
        next.hypervisor = profile->hypervisor;
        next.guestTools = profile->guestTools;
    }

    m_all.add(next);
}

void BootProfilesForm::addCopy()
{
    Profile profile = *m_all.current();
    QStringList taken;

    for (const auto& i : m_all.items())
    {
        taken << q(i.entry.hostname);
    }

    profile.hostname = nextName(q(profile.hostname), taken).toStdString();
    profile.mac.clear();
    m_all.add(profile);
}

void BootProfilesForm::drop()
{
    m_copy.stop();
    m_all.keep();
    m_all.remove();
}

void BootProfilesForm::clearPlaceholders(Profile* profile)
{
    const std::string unset(64, '0'); // the starters' hashes are only placeholders

    for (const auto& slot : Netboot::files(profile->kind))
    {
        if ((profile->*slot.file).sha256 == unset)
        {
            (profile->*slot.file).sha256.clear();
        }
    }

    for (FileRef& driver : profile->drivers)
    {
        if (driver.sha256 == unset)
        {
            driver.sha256.clear();
        }
    }
}

QString BootProfilesForm::read(const QString& path)
{
    Netboot netboot;

    std::string why;
    if (!fleet::ProfilesFile::read(path.toStdString(), &netboot, &why))
    {
        return q(why);
    }

    if (netboot.profiles.empty())
    {
        return tr("it lists no machines. To clear the boot server, choose “Clear all profiles”");
    }

    QList<Profile> all;

    for (Profile profile : netboot.profiles)
    {
        clearPlaceholders(&profile);
        all << profile;
    }

    m_copy.stop();
    m_all.keep();
    m_all.put(all);
    return {};
}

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
    QStringList all = m_known;
    QStringList out;

    for (const auto& i : m_all.items())
    {
        Profile profile = i.entry;
        if (const FileRef* fileRef = fileOf(profile, file);
            fileRef && i.id != m_all.chosen() && !fileRef->name.empty() && !file.startsWith(u"drivers"))
        {
            all << q(fileRef->name);
        }
    }

    all.removeDuplicates();

    for (const QString& name : std::as_const(all))
    {
        const std::string text = name.toStdString();
        const bool fits = file == u"agent"              ? Netboot::agentPackage(text, kind)
                          : file == u"tools"            ? name.endsWith(u".zip")
                          : file == u"iso"              ? name.endsWith(u".iso")
                          : file.startsWith(u"drivers") ? Netboot::driverFile(text)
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
        Profile profile = *chosen;
        const QVariantMap wrong = problems();

        const auto row = [&](const QString& key, bool needed, bool driver)
        {
            const FileRef* file = fileOf(profile, key);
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
                    q(file->name)
                },
                {
                    "sha",
                    q(file->sha256)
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
                    knownFor(key, profile.kind)
                }
            };
        };

        for (const auto& slot : Netboot::files(profile.kind))
        {
            row(QString::fromLatin1(slot.key), slot.needed, false);
        }

        for (int i = 0; profile.windows() && i < int(profile.drivers.size()); ++i)
        {
            row(QStringLiteral("drivers.%1").arg(i), true, true);
        }
    }

    m_files.put(rows);
}

void BootProfilesForm::take(const QString& file, const QString& name)
{
    const QString hash = knownHash(name); // looked up first: afterwards the old file's would count as this one's

    set(file + QStringLiteral(".name"), name);
    set(file + QStringLiteral(".sha256"), hash);
}

QString BootProfilesForm::knownHash(const QString& name) const
{
    for (const auto& item : m_all.items())
    {
        const Profile& profile = item.entry;
        const auto files = Netboot::files(profile.kind);

        const auto isKnown = [&](const auto& slot)
        {
            const FileRef& file = profile.*slot.file;

            return q(file.name) == name && !file.sha256.empty();
        };

        const auto known = std::ranges::find_if(files, isKnown);
        if (known != files.end())
        {
            return q((profile.*known->file).sha256);
        }
    }

    return {};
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

    auto out = [this, file, id = m_all.chosen()](const LocalCopy::Identity& i)
    {
        Profile* profile = m_all.find(id);
        FileRef* fileRef = profile ? fileOf(*profile, file) : nullptr;

        if (!fileRef)
        {
            return;
        }

        if (!i.ok)
        {
            say(LocalCopy::unreadable(), true);
        }
        else
        {
            fileRef->sha256 = i.sha.toStdString();
        }

        if (i.ok && fileRef->name.empty() && fleet::Fetch::validName(i.name.toStdString()))
        {
            fileRef->name = i.name.toStdString();
        }

        refresh();
    };

    m_copy.read(path, std::move(out));
}

QVariantList BootProfilesForm::placeholders() const
{
    QVariantList out;

    if (const Profile* profile = m_all.current())
    {
        for (const auto& w : fleet::BootPlaceholders::of(profile->kind))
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

    if (const Profile* profile = m_all.current())
    {
        for (const std::string& w : fleet::BootPlaceholders::unknown(profile->kind, profile->config))
        {
            out << QStringLiteral("{{%1}}").arg(q(w));
        }
    }

    return out;
}

QString BootProfilesForm::answerNote() const
{
    const Profile* profile = m_all.current();

    if (!profile || profile->config.empty())
    {
        return {};
    }

    if (const QStringList unknown = unknownWords(); !unknown.isEmpty())
    {
        return tr("Nothing fills in %1.").arg(unknown.join(QStringLiteral(", ")));
    }

    return fleet::BootPlaceholders::callsBack(profile->kind, profile->config)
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
    const Profile* profile = m_all.current();

    return !profile || profile->config.empty() || examples().contains(q(profile->config))
               ? QString()
               : tr("The answer file is not empty.");
}

void BootProfilesForm::example()
{
    if (!m_all.current() || !whyNoExample().isEmpty())
    {
        return;
    }

    Profile& profile = *m_all.current();
    const auto example = fleet::ProfilesFile::example(Netboot::kindName(profile.kind), Netboot::archName(profile.arch),
                                                      GuestTools::hypervisorName(profile.hypervisor));
    Netboot netboot;

    if (!fleet::ProfilesFile::parse(base::Text::replaceAll(example.profiles, "@" + example.configName, "x"), ".",
                                    &netboot, nullptr) ||
        netboot.profiles.empty())
    {
        return;
    }

    const Profile& from = netboot.profiles[0];

    for (const auto& slot : Netboot::files(profile.kind))
    {
        if ((profile.*slot.file).empty())
        {
            (profile.*slot.file).name = (from.*slot.file).name;
        }
    }

    if (profile.drivers.empty())
    {
        for (const FileRef& d : from.drivers)
        {
            profile.drivers.push_back({ d.name, {} });
        }
    }

    if (profile.cmdline.empty())
    {
        profile.cmdline = from.cmdline;
    }

    profile.config = example.config;
    touched();
    say(tr("Filled in an example: check the disks, users and keys in the answer file."));
    refresh();
}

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
    };

    QStringList each;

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
