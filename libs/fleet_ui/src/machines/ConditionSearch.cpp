#include "ConditionSearch.h"

#include "updraft/console_core/ConsoleCore.h"
#include "updraft/console_core/ServerCalls.h"
#include "updraft/fleet_forms/FleetSorting.h"
#include "updraft/fleet_ui/AsOf.h"
#include "updraft/fleet_ui/MachinesDesk.h"
#include "updraft/rule_lang/RuleLanguage.h"

#include <optional>

namespace updraft::fleet_ui
{

ConditionSearch::ConditionSearch(MachinesDesk& desk, ConsoleCore* core, MachineList* list)
    : m_desk(desk),
      m_core(core),
      m_list(list)
{
    m_typing.setSingleShot(true);
    m_typing.setInterval(400);

    const auto goOn = [this]
    {
        judge();
    };

    QObject::connect(&m_typing, &QTimer::timeout, &m_desk, goOn);
}

// Each on lines of its own: a condition may end in a comment.
QString ConditionSearch::asked() const
{
    const auto* group = m_core->sorting()->groups().find(m_smart.toStdString());
    const QString smart = group ? QString::fromStdString(group->where) : QString();

    if (smart.isEmpty() || m_typed.isEmpty())
    {
        return smart + m_typed;
    }

    return u'(' + smart + QStringLiteral("\n) and (") + m_typed + QStringLiteral("\n)");
}

void ConditionSearch::find(const QString& condition, bool now)
{
    const QString text = condition.simplified();

    if (text == m_typed)
    {
        return;
    }

    m_typed = text;
    m_where.clear();
    now ? judge() : m_typing.start();
    emit m_desk.filtered();
}

void ConditionSearch::setFound(const QString& text, bool wrong, bool stale)
{
    m_stale = stale;
    m_found = text;
    m_wrong = wrong;
    emit m_desk.filtered();
    emit m_desk.changed();
}

// The server judges a condition. Until it has answered nothing is listed, so nothing can be chosen that it does not
// hold for.
void ConditionSearch::judge()
{
    m_typing.stop();

    const bool again = !m_where.isEmpty();

    m_searching = false;

    if (m_typed.isEmpty() && m_smart.isEmpty())
    {
        m_list->setMatches(std::nullopt);
        return setFound({}, false);
    }

    if (const auto parsed = fleet::RuleLanguage::parseCondition(m_typed.toStdString());
        !m_typed.isEmpty() && !parsed.ok())
    {
        m_list->setMatches(QSet<QString>());
        return setFound(QString::fromStdString(parsed.problem()), true);
    }

    m_where = asked();

    if (!again)
    {
        m_foundAt = {};
        m_searching = true;
        m_list->setMatches(QSet<QString>());
        setFound(MachinesDesk::tr("Searching"), false);
    }

    if (m_where.isEmpty())
    {
        return; // a smart group from last time, which the server has not named yet
    }

    const auto onFound = [this, self = QPointer(&m_desk), where = m_where](const QString& problem,
                                                                           const QStringList& ids, int undetermined)
    {
        if (!self || where != m_where)
        {
            return; // another one was typed meanwhile
        }

        putFound(problem, ids, undetermined);
    };

    m_core->calls()->findMachines(m_where, onFound);
}

void ConditionSearch::putFound(const QString& problem, const QStringList& ids, int undetermined)
{
    m_searching = false;

    if (!problem.isEmpty() && m_foundAt.isValid())
    {
        return setFound(AsOf::text(m_foundAt), true, true);
    }

    m_list->setMatches(QSet<QString>(ids.begin(), ids.end()));

    if (!problem.isEmpty())
    {
        return setFound(problem, true);
    }

    m_foundAt = QDateTime::currentDateTimeUtc();

    const QString unknown = undetermined > 0 ? MachinesDesk::tr(", unknown for %1").arg(undetermined) : QString();

    setFound((ids.size() == 1 ? MachinesDesk::tr("Holds for 1 machine")
                              : MachinesDesk::tr("Holds for %1 machines").arg(ids.size())) +
                 unknown,
             false);
}

void ConditionSearch::setSmartGroup(const QString& id)
{
    if (id == m_smart)
    {
        return;
    }

    m_smart = id;
    m_where.clear();
    judge();
    emit m_desk.filtered();
}

void ConditionSearch::restore(const QString& condition, const QString& smartGroup)
{
    m_typed = condition;
    m_smart = smartGroup;

    if (!asked().isEmpty() || !m_smart.isEmpty())
    {
        judge();
    }
}

void ConditionSearch::backAgain()
{
    if (m_wrong && asks())
    {
        judge();
    }
}

void ConditionSearch::sortingChanged()
{
    if (!m_smart.isEmpty() && !m_core->sorting()->groups().find(m_smart.toStdString()))
    {
        m_smart.clear();
    }

    if (asked() != m_where && (!m_wrong || m_stale))
    {
        m_where.clear();
        judge();
    }
}

} // namespace updraft::fleet_ui
