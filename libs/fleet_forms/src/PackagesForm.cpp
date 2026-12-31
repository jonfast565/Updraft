#include "updraft/fleet_forms/PackagesForm.h"

#include "updraft/base/Version.h"
#include "updraft/base/VersionRange.h"

#include <QDate>
#include <QLocale>

namespace updraft::fleet_ui
{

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
    const auto tidy = [this](const QString& n)
    {
        return takesKbs() ? n.toUpper() : n;
    };

    m_names.setTidy(tidy);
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

    const QDate day = QDate::fromString(m_day, Qt::ISODate);
    const QDate today = QDate::currentDate();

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
    fleet::Packages packages;
    packages.op = chosen();

    if (takesNames())
    {
        packages.packages = PushPlanner::packageRefs(m_names.chosen().join(u' '));
    }

    if (takesDay())
    {
        packages.until = m_day.toStdString();
    }

    return packages;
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

    fleet::Packages currentPackages;
    std::string why;

    return fleet::Packages::read(fleet::Packages::toJson(packages()), &currentPackages, &why)
               ? QString()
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

} // namespace updraft::fleet_ui
