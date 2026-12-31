#include "ReportStart.h"

#include "updraft/agent_run/CommandReports.h"
#include "updraft/base/Json.h"

#include <utility>

namespace updraft::agent
{

std::unique_ptr<CommandReports> ReportStart::make(const PartContext& c)
{
    CommandReports::Host host;

    host.machine = [&c]
    {
        return c.link.machine();
    };

    host.queue = [&c](const base::Json& report)
    {
        c.link.queue(report);
    };

    host.record = [&c](const std::string& level, const std::string& text)
    {
        c.voice.record(level, {}, text);
    };

    host.log = [&c](const std::string& level, const std::string& text)
    {
        c.voice.log(level, {}, text);
    };

    return std::make_unique<CommandReports>(c.link.identity(), std::move(host));
}

} // namespace updraft::agent
