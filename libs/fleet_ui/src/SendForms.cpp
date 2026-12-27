#include "updraft/fleet_ui/SendForms.h"
#include "updraft/fleet_ui/MachineAccounts.h"
#include "updraft/base/Url.h"
#include "updraft/base/Version.h"
#include "updraft/qt_convert/QtText.h"
#include "updraft/qt_convert/QtTime.h"
#include "updraft/qt_convert/QtVersion.h"

#include <QLocale>

#include <utility>

namespace updraft::fleet_ui
{

using fleet::CommandAction;

// ---- a product, a version ----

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

        const auto want = QtVersion::parse(m_version), have = QtVersion::parse(installed);
        return takesVersion() && want && have && *want == *have ? tr("Already on %1").arg(m_version) : QString();
    }

    return tr("Doesn't run %1").arg(m_product);
}

BuiltCommand ActionForm::build(const Order& o) const
{
    return PushPlanner::build(action(), m_product, m_version, o.target, m_anyTime, o.now, o.lastSerial, o.minutes,
                              m_license);
}

// ---- packages ----

const QList<PackagesForm::Choice>& PackagesForm::choices()
{
    using Op = fleet::Packages::Op;

    static const QList<Choice> all
    {
        {
            Op::Install,
            QT_TR_NOOP("Install software"),
            QT_TR_NOOP("Type name=version for one version. Only packages with a grant in the catalogue.")
        },
        {
            Op::Remove,
            QT_TR_NOOP("Remove software"),
            QT_TR_NOOP("Only packages with a grant in the catalogue.")
        },
        {
            Op::Upgrade,
            QT_TR_NOOP("Update software"),
            QT_TR_NOOP(
                "Updates these packages where they are installed. With none chosen, installs every waiting update, which needs os_packages.upgrade.")
        },
        {
            Op::SystemUpdate,
            QT_TR_NOOP("Update the operating system"),
            QT_TR_NOOP(
                "Uses Windows Update, macOS' softwareupdate or the Linux package manager. Needs os_updates on the machine, and never restarts it. "
                "Updates of macOS itself need somebody at the Mac. Chosen KB numbers are installed now even while they are held back.")
        },
        {
            Op::HoldUpdates,
            QT_TR_NOOP("Hold back Windows updates"),
            QT_TR_NOOP(
                "With none chosen, everything is held for up to 35 days. Needs os_updates.hold on the machine. A hold ends by itself on its day.")
        },
        {
            Op::ReleaseUpdates,
            QT_TR_NOOP("Release Windows updates"),
            QT_TR_NOOP(
                "With none chosen, everything this agent holds back is released. A pause somebody else set stays.")
        },
        {
            Op::Refresh,
            QT_TR_NOOP("Refresh the package lists"),
            QT_TR_NOOP("Installs nothing.")
        },
    };

    return all;
}

PackagesForm::PackagesForm(QObject* parent)
    : SendForm(parent),
      m_names(
          [this](const QString& n)
          {
              return nameProblem(n);
          })
{
    m_names.setTidy(
        [this](const QString& n)
        {
            return takesKbs() ? n.toUpper() : n;
        });
    connect(&m_names, &PickModel::changed, this, &PackagesForm::changed);
    begin();
}

void PackagesForm::setMachines(const QJsonArray& machines)
{
    m_machines = machines;
    m_names.offer(PushPlanner::packageChoices(m_machines, chosen()));
}

void PackagesForm::begin()
{
    m_day = QDate::currentDate().addDays(14).toString(Qt::ISODate);
    m_names.choose({});
    setOp(0);
}

void PackagesForm::use(const fleet::Packages& p)
{
    for (int i = 0; i < choices().size(); ++i)
    {
        if (choices()[i].op == p.op)
        {
            setOp(i);
        }
    }

    m_names.choose(PushPlanner::packageNames(p).split(u' ', Qt::SkipEmptyParts));

    if (!p.until.empty())
    {
        setDay(QString::fromStdString(p.until));
    }
}

QStringList PackagesForm::ops() const
{
    QStringList out;

    for (const Choice& c : choices())
    {
        out << tr(c.text);
    }

    return out;
}

// Names and KB numbers are not the same thing, so what was ticked for one does not go along to the other.
void PackagesForm::setOp(int op)
{
    if (op < 0 || op >= choices().size())
    {
        return;
    }

    const bool kbs = takesKbs();
    m_op = op;

    if (kbs != takesKbs() || !takesNames())
    {
        m_names.choose({});
    }

    m_names.offer(PushPlanner::packageChoices(m_machines, chosen()));
}

QString PackagesForm::about() const
{
    return tr(choices()[m_op].about);
}

void PackagesForm::setDay(const QString& d)
{
    m_day = d.trimmed();
    emit changed();
}

QString PackagesForm::dayProblem() const
{
    if (!takesDay())
    {
        return {};
    }

    const QDate day = QDate::fromString(m_day, Qt::ISODate), today = QDate::currentDate();

    if (!day.isValid() || !fleet::Packages::validDay(m_day.toStdString()))
    {
        return tr("A day looks like %1.").arg(today.addDays(14).toString(Qt::ISODate));
    }

    return day > today && day <= today.addDays(365) ? QString() : tr("From tomorrow, for a year at most.");
}

QString PackagesForm::nameProblem(const QString& typed) const
{
    if (takesKbs())
    {
        return fleet::Packages::validKb(typed.toStdString()) ? QString()
                                                             : tr("“%1”: a KB number looks like KB5034441.").arg(typed);
    }

    const auto refs = PushPlanner::packageRefs(typed);

    if (refs.empty() || !fleet::Packages::validName(refs[0].name))
    {
        return tr("“%1” is not a package name.").arg(typed);
    }

    const bool version = typed.contains(u'=');
    return !version || fleet::Packages::validVersion(refs[0].version)
               ? QString()
               : tr("“%1”: after “=” comes a version.").arg(typed);
}

fleet::Packages PackagesForm::packages() const
{
    fleet::Packages p;
    p.op = chosen();

    if (takesNames())
    {
        p.packages = PushPlanner::packageRefs(m_names.chosen().join(u' '));
    }

    if (takesDay())
    {
        p.until = m_day.toStdString();
    }

    return p;
}

QString PackagesForm::problem() const
{
    if (fleet::Packages::needsNames(chosen()) && m_names.count() == 0)
    {
        return tr("Choose the software.");
    }

    if (const QString day = dayProblem(); !day.isEmpty())
    {
        return day;
    }

    fleet::Packages p;
    std::string why;
    return fleet::Packages::read(fleet::Packages::toJson(packages()), &p, &why) ? QString()
                                                                                : QString::fromStdString(why);
}

QString PackagesForm::sentence() const
{
    return QString::fromStdString(fleet::Packages::describe(packages()));
}

QString PackagesForm::takenBy() const
{
    return tr(
        "Machines take packages with a grant in the catalogue, and system updates where os_updates is on. The result says what is installed, or still waiting, afterwards.");
}

QStringList PackagesForm::cautions() const
{
    using Op = fleet::Packages::Op;

    if (chosen() == Op::HoldUpdates)
    {
        return { tr("Security fixes wait too.") };
    }

    return chosen() == Op::Upgrade || chosen() == Op::SystemUpdate ? QStringList{ tr("Services may restart.") }
                                                                   : QStringList();
}

QStringList PackagesForm::losses() const
{
    return chosen() == fleet::Packages::Op::Remove && m_names.count() > 0
               ? QStringList{ tr("Removes %1.").arg(m_names.chosen().join(QStringLiteral(", "))) }
               : QStringList();
}

QString PackagesForm::refusal(const QJsonObject& machine) const
{
    using Op = fleet::Packages::Op;
    const QString platform = machine.value(u"platform").toString();
    const bool windowsOnly = chosen() == Op::HoldUpdates || chosen() == Op::ReleaseUpdates ||
                             (chosen() == Op::SystemUpdate && m_names.count() > 0);
    return windowsOnly && !platform.isEmpty() && !platform.startsWith(u"windows") ? tr("Not a Windows machine")
                                                                                  : QString();
}

BuiltCommand PackagesForm::build(const Order& o) const
{
    return PushPlanner::buildPackages(packages(), o.target, o.now, o.lastSerial, o.minutes);
}

// ---- a download ----

FetchForm::FetchForm(QObject* parent)
    : SendForm(parent)
{
    connect(&m_copy, &LocalCopy::progressed, this, &FetchForm::progressChanged);
    connect(&m_copy, &LocalCopy::changed, this,
            [this]
            {
                if (m_copy.stopped())
                {
                    m_note.clear();
                }

                emit changed();
            });
}

void FetchForm::begin()
{
    m_copy.stop();

    for (QString* f : { &m_address, &m_name, &m_sha, &m_size, &m_note })
    {
        f->clear();
    }

    emit changed();
}

void FetchForm::set(QString* field, const QString& value)
{
    if (*field == value)
    {
        return;
    }

    *field = value;
    m_note.clear();
    emit changed();
}

QString FetchForm::given() const
{
    const auto u = base::Url::parse(m_address.toStdString());
    const std::string path = u ? u->path() : std::string();
    return QString::fromStdString(base::Url::percentDecode(path.substr(path.find_last_of('/') + 1)));
}

fleet::Fetch FetchForm::fetch() const
{
    fleet::Fetch f;
    f.url = m_address.toStdString();
    f.name = (m_name.isEmpty() ? given() : m_name).toStdString();
    f.sha256 = m_sha.toStdString();
    f.size = m_size.toLongLong();
    return f;
}

QString FetchForm::addressProblem() const
{
    return m_address.isEmpty() || fleet::Fetch::validUrl(m_address.toStdString())
               ? QString()
               : tr("An https address, without a user name or password.");
}

QString FetchForm::nameProblem() const
{
    if (m_name.isEmpty() && (m_address.isEmpty() || !addressProblem().isEmpty()))
    {
        return {};
    }

    if (m_name.isEmpty() && given().isEmpty())
    {
        return tr("The address names no file: give it a name.");
    }

    return fleet::Fetch::validName(fetch().name)
               ? QString()
               : tr("Letters, digits, “.”, “_”, “+” or “-”, not starting with a dot.");
}

QString FetchForm::shaProblem() const
{
    return LocalCopy::shaProblem(m_sha);
}

QString FetchForm::sizeProblem() const
{
    bool number = false;
    const qint64 size = m_size.toLongLong(&number);
    return m_size.isEmpty() || (number && size > 0 && size <= fleet::Fetch::kMaxSize) ? QString()
                                                                                      : tr("In bytes, 64 GiB at most.");
}

QString FetchForm::problem() const
{
    if (reading())
    {
        return tr("Reading the local copy.");
    }

    for (const QString& why : { addressProblem(), nameProblem(), shaProblem(), sizeProblem() })
    {
        if (!why.isEmpty())
        {
            return why;
        }
    }

    if (m_address.isEmpty())
    {
        return tr("Give the address.");
    }

    return m_sha.isEmpty() || m_size.isEmpty() ? tr("Give the SHA-256 and the size.") : QString();
}

QString FetchForm::sentence() const
{
    const auto u = base::Url::parse(m_address.toStdString());
    return tr("Download %1 (%2) from %3")
        .arg(QString::fromStdString(fetch().name),
             QLocale().formattedDataSize(fetch().size, 1, QLocale::DataSizeTraditionalFormat),
             QString::fromStdString(u ? u->host() : std::string()));
}

QString FetchForm::takenBy() const
{
    return tr(
        "Goes into each machine's downloads folder. Only machines whose owner turned downloads on and listed that host take it. The file is checked against its SHA-256; progress comes back here.");
}

BuiltCommand FetchForm::build(const Order& o) const
{
    return PushPlanner::buildFetch(fetch(), o.target, o.now, o.lastSerial, o.minutes);
}

void FetchForm::chooseCopy()
{
    if (const QString path = m_copy.pick(); !path.isEmpty())
    {
        readCopy(path);
    }
}

void FetchForm::took(const LocalCopy::Identity& i)
{
    m_note = i.ok ? tr("Taken from the local copy.") : LocalCopy::unreadable();

    if (!i.ok)
    {
        return;
    }

    m_sha = i.sha;
    m_size = QString::number(i.size);
}

void FetchForm::readCopy(const QString& path)
{
    m_copy.read(path,
                [this](const LocalCopy::Identity& i)
                {
                    took(i);
                });
}

// ---- files and pictures ----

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
    fleet::Collect c;
    c.names = QtText::toStd(m_lists.chosen());
    c.vms = QtText::toStd(m_vms.chosen());
    return c;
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

// ---- a message ----

void MessageForm::begin()
{
    m_title.clear();
    m_text.clear();
    m_urgent = false;
    emit changed();
}

void MessageForm::setTitle(const QString& t)
{
    if (std::exchange(m_title, t) != t)
    {
        emit changed();
    }
}

void MessageForm::setText(const QString& t)
{
    if (std::exchange(m_text, t) != t)
    {
        emit changed();
    }
}

void MessageForm::setUrgent(bool on)
{
    if (std::exchange(m_urgent, on) != on)
    {
        emit changed();
    }
}

QString MessageForm::titleProblem() const
{
    return m_title.isEmpty() ? QString()
                             : QString::fromStdString(fleet::UserMessage::titleProblem(m_title.toStdString()));
}

QString MessageForm::textProblem() const
{
    return m_text.isEmpty() ? QString() : QString::fromStdString(fleet::UserMessage::textProblem(m_text.toStdString()));
}

QString MessageForm::room() const
{
    const qsizetype left = qsizetype(fleet::UserMessage::kMaxText) - m_text.size();
    return left == 1 ? tr("1 character left") : tr("%1 characters left").arg(left);
}

QString MessageForm::problem() const
{
    const std::string title = fleet::UserMessage::titleProblem(m_title.toStdString());
    return QString::fromStdString(title.empty() ? fleet::UserMessage::textProblem(m_text.toStdString()) : title);
}

QString MessageForm::sentence() const
{
    return (m_urgent ? tr("Urgent message: %1") : tr("Message: %1")).arg(m_title);
}

QString MessageForm::takenBy() const
{
    return tr(
        "Updraft shows it on each machine with your name, as soon as somebody uses that machine. You see on which machines it was shown, but not who read it. A machine nobody uses until the command runs out never shows it.\n\nThe fleet server can read the message.");
}

BuiltCommand MessageForm::build(const Order& o) const
{
    return fleet::CommandBuilder::buildMessage({ m_title.toStdString(), m_text.toStdString(), m_urgent }, o.target,
                                               QtTime::toStd(o.now), o.lastSerial, o.minutes);
}

LocalAccountForm::LocalAccountForm(QObject* parent)
    : SendForm(parent)
{
    connect(&m_howLong, &HowLong::changed, this, &LocalAccountForm::changed);
}

void LocalAccountForm::use(const fleet::AccountChange& change)
{
    m_change = change;
    m_other = m_untold && !m_known.contains(name());

    if (change.minutes)
    {
        m_howLong.set(*change.minutes);
    }

    emit changed();
}

fleet::AccountChange LocalAccountForm::change() const
{
    fleet::AccountChange c = m_change;
    c.minutes = timed() ? m_howLong.value() : std::nullopt;
    return c;
}

void LocalAccountForm::begin()
{
    m_change = {};
    m_howLong.set(60);
    m_other = false;
    emit changed();
}

void LocalAccountForm::setMachines(const QJsonArray& machines)
{
    QSet<QString> names;
    m_untold = false;

    for (const QJsonValue& m : machines)
    {
        const auto report = MachineAccounts::read(m[u"accounts"].toObject());
        m_untold = m_untold || !report || !report->whole || !report->reason.empty();

        for (const auto& a : report ? report->accounts : std::vector<AccountReport::Account>{})
        {
            if (a.fixed != AccountReport::Fixed::System)
            {
                names.insert(QString::fromStdString(a.name));
            }
        }
    }

    m_known = QStringList(names.begin(), names.end());
    m_known.sort(Qt::CaseInsensitive);

    if (!name().isEmpty())
    {
        m_other = m_untold && !m_known.contains(name()); // one that was filled in is found once the lists are there
    }

    emit changed();
}

QStringList LocalAccountForm::names() const
{
    return m_untold && !m_known.isEmpty() ? m_known + QStringList{ tr("Another name…") } : m_known;
}

int LocalAccountForm::chosen() const
{
    return m_other ? int(m_known.size()) : int(m_known.indexOf(name()));
}

void LocalAccountForm::setChosen(int at)
{
    if (at < 0 || at >= names().size() || at == chosen())
    {
        return;
    }

    m_other = at == m_known.size();
    m_change.name = m_other ? std::string() : m_known[at].toStdString();
    emit changed();
}

QString LocalAccountForm::nameHint() const
{
    return typing() ? tr("Some machines don't report their accounts, so the name can't be looked up there.")
                    : QString();
}

QString LocalAccountForm::refusal(const QJsonObject& machine) const
{
    const auto report = MachineAccounts::read(machine.value(u"accounts").toObject());
    return report && !m_change.name.empty() ? MachineAccounts::said(m_change.refusal(*report)) : QString();
}

QStringList LocalAccountForm::ops() const
{
    return { tr("Lock"), tr("Unlock"), tr("Make administrator"), tr("Take administrator rights") };
} // as AccountChange::Op

void LocalAccountForm::setOp(int op)
{
    if (op < 0 || op >= ops().size() || op == this->op())
    {
        return;
    }

    m_change.op = fleet::AccountChange::Op(op);
    emit changed();
}

void LocalAccountForm::setName(const QString& n)
{
    if (std::exchange(m_change.name, n.toStdString()) != n.toStdString())
    {
        emit changed();
    }
}

QString LocalAccountForm::nameProblem() const
{
    return m_change.name.empty() ? QString() : QString::fromStdString(fleet::AccountChange::nameProblem(m_change.name));
}

QString LocalAccountForm::problem() const
{
    const QString name = QString::fromStdString(fleet::AccountChange::nameProblem(m_change.name));
    return name.isEmpty() && timed() ? m_howLong.problem() : name;
}

QString LocalAccountForm::sentence() const
{
    return QString::fromStdString(change().describe());
}

QStringList LocalAccountForm::cautions() const
{
    QStringList out;

    if (m_change.op == fleet::AccountChange::Op::Lock)
    {
        out << MachineAccounts::lockNote();
    }

    if (timed())
    {
        out << MachineAccounts::adminNote();
    }

    return out;
}

QString LocalAccountForm::takenBy() const
{
    return tr(
        "Only machines whose settings allow it do this. Root, the agent's own account and the last administrator stay as they are.\n\nThe account is a local one of each machine, not one of a directory. No password is set or sent.");
}

BuiltCommand LocalAccountForm::build(const Order& o) const
{
    return fleet::CommandBuilder::buildAccount(change(), o.target, QtTime::toStd(o.now), o.lastSerial, o.minutes);
}

} // namespace updraft::fleet_ui
