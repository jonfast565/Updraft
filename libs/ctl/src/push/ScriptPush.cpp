#include "ScriptPush.h"

#include "ScriptOption.h"
#include "TimesOption.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/CommandBuilder.h"

#include <iostream>
#include <string>

bool ScriptPush::read()
{
    std::string why;

    return ScriptOption::read(m_p, &m_script, &why) ? readTimes() : wrong(why);
}

updraft::fleet::BuiltCommand ScriptPush::build(const Frame& frame) const
{
    using updraft::fleet::CommandBuilder;
    auto once = CommandBuilder::buildScript(m_script, frame.target, frame.now, frame.last, frame.minutes);

    return m_times ? CommandBuilder::scheduled(std::move(once), *m_times) : once;
}

bool ScriptPush::readTimes()
{
    using updraft::fleet::TaskSchedule;

    if (!TimesOption::wanted(m_p))
    {
        return true;
    }

    std::string bad;

    m_times = TimesOption::read(m_p, updraft::base::Time::now(), &bad);

    if (!m_times)
    {
        return wrong(bad);
    }

    if (m_times->kind == TaskSchedule::Kind::Rule)
    {
        std::cerr << "next runs, by each machine's own clock:\n"
                  << TimesOption::nextRuns(*m_times, updraft::base::Time::now(), 6);
    }

    return true;
}

void ScriptPush::sayNext(const std::string& id, const Frame& /*frame*/, std::ostream& say) const
{
    if (m_times)
    {
        say << "runs " << m_times->describe()
            << ", in each machine's own time; see all: updraftctl fleet schedules; how it went: updraftctl fleet runs --server "
            << shownServer() << " --command " << id << "\n";
    }
}
