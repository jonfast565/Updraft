#include "SessionStart.h"

#include "updraft/agent/ReportOutbox.h"

#include "updraft/agent/TrustKeeper.h"
#include "updraft/agent_sessions/LiveSessions.h"
#include "updraft/base/Json.h"
#include "updraft/fleet/ApprovedBy.h"
#include "updraft/manage/Machine.h"

#include <utility>

namespace updraft::agent
{

void SessionStart::start(const PartContext& c, std::unique_ptr<LiveSessions>& part, TrustKeeper& trust,
                         const RelayConnector& relay, const manage::Machine::Make& machine, MachineFiles* files)
{
    LiveSessions::Host host;

    host.machine = [&c]
    {
        return c.link.machine();
    };

    host.trust = [&trust](const fleet::ApprovedBy& by)
    {
        return trust.trustFor(by);
    };

    host.twoPeople = [&trust]
    {
        return trust.trust().file() && !trust.trust().file()->twoPersonActions.empty();
    };

    host.able = [&c]
    {
        c.link.outbox().flushFresh();
    };

    host.event = [&c](const std::string& name, const base::Json& params)
    {
        c.voice.event(name, params);
    };

    host.record = [&c](const std::string& level, const std::string& text)
    {
        c.voice.record(level, {}, text);
    };

    host.log = [&c](const std::string& level, const std::string& text)
    {
        c.voice.log(level, {}, text);
    };

    part = std::make_unique<LiveSessions>(c.config, c.link.identity(), c.scheduler, *c.told, relay, machine, files,
                                          std::move(host));

    part->begin();
}

} // namespace updraft::agent
