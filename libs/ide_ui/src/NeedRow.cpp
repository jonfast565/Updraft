#include "updraft/ide_ui/NeedRow.h"

namespace updraft::ide_ui
{

void NeedRow::fill(int index, bool on, const QString& name, const QString& least, bool editable)
{
    m_index = index;
    m_on = on;
    m_editable = editable;
    m_wasName = name;
    m_wasLeast = least;

    if (m_nameProblem.isEmpty())
    {
        m_name = name;
    }

    if (m_leastProblem.isEmpty())
    {
        m_least = least;
    }

    emit changed();
}

void NeedRow::revert()
{
    m_name = m_wasName;
    m_least = m_wasLeast;
    judge({}, {});
}

void NeedRow::judge(const QString& name, const QString& least)
{
    m_nameProblem = name;
    m_leastProblem = least;
    emit changed();
}

void NeedRow::setOn(bool on)
{
    if (on == m_on)
    {
        return;
    }

    m_on = on;

    if (!on)
    {
        judge(m_nameProblem, {});
    }

    emit typed();
    leave();
    emit changed();
}

void NeedRow::setName(const QString& t)
{
    if (t == m_name || !m_editable)
    {
        return;
    }

    m_name = t;
    emit typed();
}

void NeedRow::setLeast(const QString& t)
{
    if (t == m_least || !m_editable)
    {
        return;
    }

    m_least = t;
    emit typed();
}

} // namespace updraft::ide_ui
