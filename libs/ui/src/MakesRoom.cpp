#include "updraft/ui/MakesRoom.h"

#include "updraft/ui/AppLife.h"

#include <QFileInfo>

#include <algorithm>

namespace updraft::ui
{

MakesRoom::MakesRoom(QtAgentClient* agent, Facts facts, int everyMs, QObject* parent)
    : QObject(parent),
      m_agent(agent),
      m_facts(std::move(facts))
{
    connect(&m_every, &QTimer::timeout, this, &MakesRoom::look);
    m_every.start(everyMs);
}

bool MakesRoom::waitsFor(const QJsonArray& products, const QString& program)
{
    const QString mine = QFileInfo(program).canonicalFilePath();
    return !mine.isEmpty() &&
           std::any_of(products.begin(), products.end(),
                       [&](const QJsonValue& v)
                       {
                           const QJsonObject p = v.toObject(), waiting = p.value(u"pending").toObject();
                           const QString folder = QFileInfo(waiting.value(u"app").toString()).canonicalFilePath();
                           return p.value(u"name").toString() == QLatin1String(kProduct) &&
                                  waiting.value(u"reason").toString() == u"in-use" && !folder.isEmpty() &&
                                  mine.startsWith(folder + u'/');
                       });
}

// Twice in a row, so that it doesn't go between two windows. Once the agent is back, the whole of a new version is there.
void MakesRoom::look()
{
    constexpr int kQuiet = 2;
    const bool again = m_facts.replaced && m_facts.replaced();
    const bool wanted = m_agent->connected() && (again || waitsFor(m_agent->products(), m_facts.program));
    m_quiet = wanted && !AppLife::windowOpen() && !m_facts.needed() ? m_quiet + 1 : 0;

    if (m_quiet < kQuiet)
    {
        return;
    }

    m_every.stop();

    if (again)
    {
        emit startAgain();
    }
    else
    {
        emit quit();
    }
}

} // namespace updraft::ui
