#include "updraft/ui/ScriptsAhead.h"

#include "updraft/ui/Moments.h"

namespace updraft::ui
{

ScriptsAhead::ScriptsAhead(QtAgentClient* agent, QObject* parent)
    : QObject(parent),
      m_agent(agent),
      m_rows({ "name", "next" })
{
    connect(agent, &QtAgentClient::schedulesChanged, this, &ScriptsAhead::refresh);
    refresh();
}

// A time that was missed says nothing by itself, so opening the page asks again.
void ScriptsAhead::setShown(bool on)
{
    if (on == m_shown)
    {
        return;
    }

    m_shown = on;

    if (on)
    {
        m_agent->loadSchedules();
    }

    emit shownChanged();
}

void ScriptsAhead::refresh()
{
    QList<QVariantMap> rows;

    for (const QJsonValue& v : m_agent->schedules())
    {
        const QDateTime next = Moments::parse(v[u"next"].toString());
        rows << QVariantMap
        {
            {
                "key",
                v[u"id"].toString()
            },
            {
                "name",
                v[u"name"].toString()
            },
            {
                "next",
                next.isValid() ? tr("Next: %1").arg(Moments::ahead(next)) : tr("Paused")
            }
        };
    }

    m_rows.put(rows);
}

} // namespace updraft::ui
