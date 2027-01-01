#include "JobPush.h"

#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/CommandBuilder.h"

#include <cstdlib>
#include <ostream>
#include <string>

bool JobPush::read()
{
    const auto op = updraft::fleet::JobControl::opFromName(m_p.value("op"));

    if (!op || m_p.isSet("job") == m_p.isSet("operation"))
    {
        return wrong("job needs --op stop|pause|resume and --job COMMAND_ID, or --operation NUMBER for one with files");
    }

    m_job.op = *op;
    m_job.command = m_p.value("job");

    if (m_p.isSet("operation"))
    {
        m_job.operation = std::strtoull(m_p.value("operation").c_str(), nullptr, 10);
        return m_job.operation > 0 || wrong("--operation is a number that updraftctl fleet file-queue shows");
    }

    return true;
}

updraft::fleet::BuiltCommand JobPush::build(const Frame& frame) const
{
    return updraft::fleet::CommandBuilder::buildJob(m_job, frame.target, frame.now, frame.last, frame.minutes);
}

void JobPush::sayQueued(const std::string& id, std::ostream& say) const
{
    if (m_job.operation > 0)
    {
        say << "the agent answers under " << id << "\n";
        return;
    }

    say << "the agent answers under " << id << "; the work's own result shows under " << m_job.command << "\n";
}
