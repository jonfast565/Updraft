#include "JobPush.h"

#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/CommandBuilder.h"

#include <ostream>
#include <string>

bool JobPush::read()
{
    const auto op = updraft::fleet::JobControl::opFromName(m_p.value("op"));

    if (!op || !m_p.isSet("job"))
    {
        return wrong("job needs --op stop|pause|resume and --job COMMAND_ID");
    }

    m_job.op = *op;
    m_job.command = m_p.value("job");
    return true;
}

updraft::fleet::BuiltCommand JobPush::build(const Frame& frame) const
{
    return updraft::fleet::CommandBuilder::buildJob(m_job, frame.target, frame.now, frame.last, frame.minutes);
}

void JobPush::sayQueued(const std::string& id, std::ostream& say) const
{
    say << "the agent answers under " << id << "; the work's own result shows under " << m_job.command << "\n";
}
