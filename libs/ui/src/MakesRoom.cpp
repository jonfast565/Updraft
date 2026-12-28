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

bool MakesRoom::isMine(const QString& product)
{
    return product == QLatin1String(kProduct) || product == QLatin1String(kAll);
}

bool MakesRoom::waitsFor(const QJsonArray& products, const QString& program)
{
    const QString mine = QFileInfo(program).canonicalFilePath();

    const auto matches = [&](const QJsonValue& v)
    {
        const QJsonObject object = v.toObject();
        const QJsonObject waiting = object.value(u"pending").toObject();
        const QString folder = QFileInfo(waiting.value(u"app").toString()).canonicalFilePath();

        return isMine(object.value(u"name").toString()) && waiting.value(u"reason").toString() == u"in-use" &&
               !folder.isEmpty() && (mine == folder || mine.startsWith(folder + u'/'));
    };

    return !mine.isEmpty() && std::ranges::any_of(products, matches);
}

// Twice in a row, so that it doesn't go between two windows. Once the agent is back, the whole of a new version is
// there.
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
