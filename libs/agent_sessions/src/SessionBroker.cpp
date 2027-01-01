#include "updraft/agent_sessions/SessionBroker.h"

#include "updraft/agent_sessions/SessionEnding.h"
#include "updraft/base/Url.h"

namespace updraft::agent
{

SessionBroker::SessionBroker(io::Scheduler& scheduler, SessionAccess access, Host host)
    : m_scheduler(scheduler),
      m_access(std::move(access)),
      m_host(std::move(host))
{}

SessionBroker::~SessionBroker()
{
    forget();
}

std::string SessionBroker::start(const fleet::Command& c, const fleet::ApprovedBy& by)
{
    const std::string who = by.describe();
    std::string why = refusal(c);

    if (why.empty())
    {
        forget();
        m_id = c.id;
        m_who = who;
        why = open(c);
    }

    if (!why.empty())
    {
        log(false, who + " " + asked() + ": refused (" + why + ")");
        return why;
    }

    return {};
}

bool SessionBroker::relayIsOurs(const std::string& relay, const std::string& reportUrl)
{
    const auto url = base::Url::parse(relay);
    const auto server = base::Url::parse(reportUrl);

    return url && server && !server->host().empty() && url->host() == server->host();
}

std::string SessionBroker::refusedRelay(const std::string& relay) const
{
    if (!relayIsOurs(relay, m_access.reportUrl))
    {
        return "relay-host";
    }

    if (active())
    {
        return "busy";
    }

    return m_access.connect ? "" : "unsupported";
}

void SessionBroker::log(bool well, const std::string& text) const
{
    m_host.log(well ? "info" : "warn", subject() + ": " + text);
}

void SessionBroker::ended(bool started, const std::string& reason, const std::string& detail, const std::string& closed,
                          const std::string& code)
{
    const SessionEnding& ending = SessionEnding::of(reason);
    const std::string all = ending.words + detail;

    log(ending.applied(), m_who + ": " + (started ? "ended" : "did not start") + ", " + all);

    if (started)
    {
        m_host.notice(closed);
    }

    const std::string id = std::exchange(m_id, {});

    m_host.chunk(id, { 1, "out", all + "\n" });
    m_host.result(id, ending.outcome, code);
}

} // namespace updraft::agent
